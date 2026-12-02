// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "spotlight_window.h"
#include "translator.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <utility>

#include "base/paths.h"
#include "base/settings.h"
#include "ui/application.h"
#include "ui/clipboard.h"
#include "ui/color_id.h"
#include "ui/icon.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/path.h"
#include "ui/scroll_view.h"
#include "ui/text_field.h"
#include "ui/theme.h"

namespace spotlight {

namespace {

// The dock keeps its glass tint in shell.conf's [Dock] group, not in the
// compositor's own file, so reading the wrong one silently fell back.
double readDockGlassTintAlpha(double fallback)
{
    cutefish::base::Settings shellConf(cutefish::base::paths::cutefishConfig("shell"));
    if (shellConf.contains("Dock/GlassTint"))
        return std::clamp(shellConf.doubleValue("Dock/GlassTint", fallback), 0.05, 0.85);

    cutefish::base::Settings compositorConf(cutefish::base::paths::cutefishConfig("compositor"));
    if (compositorConf.contains("Dock/GlassTint"))
        return std::clamp(compositorConf.doubleValue("Dock/GlassTint", fallback), 0.05, 0.85);

    return fallback;
}

} // namespace

cutefish::ui::GlassMaterial dockStyleGlassMaterial(bool darkMode)
{
    cutefish::ui::GlassMaterial g;
    g.blurSigma = 4.2;
    g.bevel = 14.0;
    g.depth = 16.0;
    g.ior = 1.7;
    g.profile = 2.5;
    g.displacement = 26.0;
    g.chroma = 0.04;
    g.lightAngle = 50.0;
    g.specularIntensity = 0.08;
    g.shininess = 42.0;
    g.sheen = 0.06;
    g.ambientOcclusion = 0.0;
    g.ambientOcclusionRadius = 4.0;
    g.saturation = 1.18;
    g.rim = 1.0;
    if (darkMode) {
        g.tintRed = 0.14;
        g.tintGreen = 0.14;
        g.tintBlue = 0.16;
        g.tintAlpha = readDockGlassTintAlpha(0.34);
    } else {
        g.tintRed = 1.0;
        g.tintGreen = 1.0;
        g.tintBlue = 1.0;
        g.tintAlpha = readDockGlassTintAlpha(0.24);
    }
    return g;
}

// The scroll view sizes its content by what the content asks for at the
// viewport's width, so a plain View reports nothing and nothing scrolls: this
// reports the height the results were laid out at.
class SpotlightWindow::ResultsContainer : public cutefish::ui::View
{
public:
    void setContentHeight(double height)
    {
        if (std::abs(m_height - height) < 1e-6)
            return;
        m_height = height;
        requestLayout();
    }

    cutefish::ui::SizeF sizeHint() const override { return {0.0, m_height}; }

private:
    double m_height = 0.0;
};

class SpotlightWindow::CardView : public cutefish::ui::View
{
public:
    explicit CardView(SpotlightWindow* owner)
        : m_owner(owner)
    {
        // No usamos setClipsChildren aquí: el clip visual de las esquinas
        // lo gestiona el compositor a través del setBodyShape/setBackgroundBlur
        // con kCornerRadius. Si activamos el clip en el CardView, el sistema de
        // hit-testing también recorta las esquinas y los botones cerca de los
        // bordes redondeados dejan de recibir clicks.
    }

protected:
    void paint(cutefish::ui::Painter& painter) override
    {
        // The card paints nothing: the glass the compositor draws behind the
        // window (setBackgroundGlass) is what shows, as on the dock. Its rim
        // draws the lit top and bottom edges, so painting lines here would
        // only double them.
    }

private:
    SpotlightWindow* m_owner = nullptr;
};

class SpotlightWindow::SearchInput : public cutefish::ui::TextField
{
public:
    std::function<void(int delta)> onNavigate;
    std::function<void()> onEscape;
    std::function<bool()> onCopyShortcut;

protected:
    bool keyPress(const cutefish::ui::KeyEvent& event) override
    {
        using namespace cutefish::ui;
        if (event.key == key::Down) {
            if (onNavigate)
                onNavigate(1);
            return true;
        }
        if (event.key == key::Up) {
            if (onNavigate)
                onNavigate(-1);
            return true;
        }
        if (event.key == key::Tab) {
            if (onNavigate)
                onNavigate((event.modifiers & ShiftModifier) ? -1 : 1);
            return true;
        }
        if (event.key == key::PageDown) {
            if (onNavigate)
                onNavigate(5);
            return true;
        }
        if (event.key == key::PageUp) {
            if (onNavigate)
                onNavigate(-5);
            return true;
        }
        if (event.key == key::Escape) {
            if (onEscape)
                onEscape();
            return true;
        }
        if ((event.modifiers & ControlModifier) && event.key == key::letter('c') && !hasSelection()) {
            if (onCopyShortcut && onCopyShortcut())
                return true;
        }
        return TextField::keyPress(event);
    }
};

class SpotlightWindow::CalcBadgeView : public cutefish::ui::View
{
public:
    CalcBadgeView()
    {
        setCursorShape(cutefish::ui::CursorShape::Pointer);
        setTracksHover(true);
        m_label = addChild<cutefish::ui::Label>();
        m_label->setFontSize(17.5);
        m_label->setWeight(500);
        m_label->setFontFeatures({{"tnum", 1}});
        m_label->setSubpixelAntialiasing(false);
        m_label->setVerticallyCentered(true);
        m_label->setElide(cutefish::ui::Label::Elide::Right);
    }

    void setResult(const std::string& resultText, bool copied)
    {
        m_resultText = resultText;
        m_copied = copied;
        updateSpans();
        requestLayout();
        requestPaint();
    }

    cutefish::ui::SizeF sizeHint() const override
    {
        if (m_resultText.empty() && !m_copied)
            return {0, 34};
        cutefish::ui::SizeF ls = m_label->sizeHint();
        double w = std::clamp(ls.width + 22.0, 48.0, 230.0);
        return {w, 34};
    }

    bool acceptsPointer() const override { return isVisible(); }
    std::function<void()> onClicked;

protected:
    void layout() override
    {
        m_label->setGeometry({11.0, 0.0, std::max(0.0, localRect().width - 22.0), localRect().height});
    }

    void paint(cutefish::ui::Painter& painter) override
    {
        const auto& theme = cutefish::ui::Theme::current();
        cutefish::ui::Color pill = theme.highlight.withAlpha(
            isHovered() ? (theme.darkMode ? 0.28 : 0.20) : (theme.darkMode ? 0.20 : 0.13));
        painter.fillRoundedRect(localRect(), 10.0, pill);
    }

    void hoverChanged() override { requestPaint(); }
    void pointerPress(const cutefish::ui::PointerEvent&) override {}
    void pointerRelease(const cutefish::ui::PointerEvent& ev) override
    {
        if (localRect().contains(ev.position) && onClicked)
            onClicked();
    }

private:
    void updateSpans()
    {
        if (m_copied) {
            m_label->setSpans({
                {TR("Copied"), 500, cutefish::ui::ColorId::Highlight, false, false, {}},
            });
            return;
        }
        if (m_resultText.empty()) {
            m_label->setText({});
            return;
        }
        m_label->setSpans({
            {"= ", 500, cutefish::ui::ColorId::Highlight, false, false, {}},
            {m_resultText, 600, cutefish::ui::ColorId::Text, false, false, {}},
        });
    }

    cutefish::ui::Label* m_label = nullptr;
    std::string m_resultText;
    bool m_copied = false;
};

// The dock's lit edge: a hairline of light just inside the top of a panel
// with a soft glow fading down into it. The dock gets this from the glass
// material's rim; inside the window there is no second glass surface, so the
// same profile is painted here: one bright device pixel, then a glow that
// falls off over a few pixels.
class SpotlightWindow::EdgeGlowView : public cutefish::ui::View
{
public:
    enum class Edge { Top, Bottom };

    explicit EdgeGlowView(Edge edge)
        : m_edge(edge)
    {
    }

protected:
    void paint(cutefish::ui::Painter& painter) override
    {
        const auto& theme = cutefish::ui::Theme::current();
        const cutefish::ui::RectF r = localRect();
        if (r.height <= 0.0 || r.width <= 0.0)
            return;

        // Measured off the dock: a 146-luma hairline over a 45-luma body,
        // with the glow reaching about 15 luma a few pixels in. The top edge
        // is the bright one; the bottom is a thinner, quieter line.
        const bool top = m_edge == Edge::Top;
        const double hairlineAlpha = top ? (theme.darkMode ? 0.55 : 0.70)
                                         : (theme.darkMode ? 0.26 : 0.34);
        const double glowAlpha = top ? (theme.darkMode ? 0.16 : 0.22)
                                     : (theme.darkMode ? 0.07 : 0.10);
        const double glowHeight = top ? 7.0 : 3.5;

        const cutefish::ui::Color light = cutefish::ui::Color::rgb(0xFFFFFF);

        const cutefish::ui::LinearGradient glow = top
            ? cutefish::ui::LinearGradient{{r.x, r.y}, {r.x, r.y + glowHeight},
                                           {{0.0, light.withAlpha(glowAlpha)},
                                            {1.0, light.withAlpha(0.0)}}}
            : cutefish::ui::LinearGradient{{r.x, r.bottom() - glowHeight}, {r.x, r.bottom()},
                                           {{0.0, light.withAlpha(0.0)},
                                            {1.0, light.withAlpha(glowAlpha)}}};

        cutefish::ui::Path glowBand;
        glowBand.addRect(top ? cutefish::ui::RectF{r.x, r.y, r.width, glowHeight}
                             : cutefish::ui::RectF{r.x, r.bottom() - glowHeight, r.width, glowHeight});
        painter.fillPath(glowBand, glow);

        // The hairline itself, on the outermost device pixel of the edge.
        const double y = top ? r.y : r.bottom() - 1.0;
        painter.fillRect({r.x, y, r.width, 1.0}, light.withAlpha(hairlineAlpha));
    }

private:
    Edge m_edge;
};

class SpotlightWindow::SectionSeparatorView : public cutefish::ui::View
{
public:
    SectionSeparatorView(std::string title, bool withTopDivider)
        : m_withTopDivider(withTopDivider)
    {
        m_label = addChild<cutefish::ui::Label>(std::move(title));
        m_label->setFontSize(11.5);
        m_label->setWeight(600);
        m_label->setSubpixelAntialiasing(false);
        m_label->setColor(cutefish::ui::withAlpha(cutefish::ui::ColorId::Text, 0.50));
        m_label->setVerticallyCentered(true);
    }

protected:
    void layout() override
    {
        double topOffset = m_withTopDivider ? 9.0 : 2.0;
        double h = std::max(0.0, localRect().height - topOffset);
        m_label->setGeometry({22.0, topOffset, std::max(0.0, localRect().width - 44.0), h});
    }

    void paint(cutefish::ui::Painter& painter) override
    {
        if (!m_withTopDivider)
            return;
        const auto& theme = cutefish::ui::Theme::current();
        const cutefish::ui::RectF r = localRect();
        const double x = 18.0;
        const double w = std::max(0.0, r.width - 36.0);

        // A simple thin line, no glow.
        const cutefish::ui::Color line = cutefish::ui::Color::rgb(0xFFFFFF);
        painter.fillRect({x, 5.0, w, 1.0}, line.withAlpha(theme.darkMode ? 0.18 : 0.26));
    }

private:
    cutefish::ui::Label* m_label = nullptr;
    bool m_withTopDivider = false;
};

// Botón dibujado manualmente (sin depender de cutefish::ui::Button que no entrega clics).
class SpotlightWindow::ActionButtonView : public cutefish::ui::View
{
public:
    explicit ActionButtonView(std::string text)
        : m_text(std::move(text))
    {
        setTracksHover(true);
        setCursorShape(cutefish::ui::CursorShape::Pointer);
        m_label = addChild<cutefish::ui::Label>(m_text);
        m_label->setFontSize(11.5);
        m_label->setWeight(600);
        m_label->setSubpixelAntialiasing(false);
        m_label->setVerticallyCentered(true);
        m_label->setTextAlignment(cutefish::ui::Label::TextAlignment::Center);
    }

    std::function<void()> onClicked;

    cutefish::ui::SizeF sizeHint() const override
    {
        cutefish::ui::SizeF ls = m_label->sizeHint();
        return {ls.width + 20.0, 26.0};
    }

    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        m_label->setGeometry({0.0, 0.0, localRect().width, localRect().height});
    }

    void paint(cutefish::ui::Painter& painter) override
    {
        const auto& theme = cutefish::ui::Theme::current();
        const cutefish::ui::RectF r = localRect();
        cutefish::ui::Color bg = isHovered()
                                     ? theme.highlight.withAlpha(theme.darkMode ? 0.30 : 0.22)
                                     : theme.text.withAlpha(theme.darkMode ? 0.10 : 0.07);
        painter.fillRoundedRect(r, 8.0, bg, cutefish::ui::Corners::Continuous);
        if (isHovered())
            painter.strokeRoundedRect(r, 8.0, theme.highlight.withAlpha(0.40), 1,
                                      cutefish::ui::Corners::Continuous);
    }

    void hoverChanged() override { requestPaint(); }
    void pointerPress(const cutefish::ui::PointerEvent&) override {}
    void pointerRelease(const cutefish::ui::PointerEvent& ev) override
    {
        if (localRect().contains(ev.position) && onClicked)
            onClicked();
    }

private:
    std::string m_text;
    cutefish::ui::Label* m_label = nullptr;
};

// "Ver más" / "Show more" link-style button
class SpotlightWindow::ShowMoreView : public cutefish::ui::View
{
public:
    explicit ShowMoreView(std::string text)
    {
        setTracksHover(true);
        setCursorShape(cutefish::ui::CursorShape::Pointer);
        m_label = addChild<cutefish::ui::Label>(std::move(text));
        m_label->setFontSize(12.0);
        m_label->setWeight(500);
        m_label->setSubpixelAntialiasing(false);
        m_label->setVerticallyCentered(true);
    }

    std::function<void()> onClicked;
    bool acceptsPointer() const override { return true; }

protected:
    void layout() override
    {
        m_label->setGeometry({22.0, 0.0, std::max(0.0, localRect().width - 44.0), localRect().height});
    }

    void paint(cutefish::ui::Painter& painter) override
    {
        const auto& theme = cutefish::ui::Theme::current();
        m_label->setColor(isHovered() ? theme.highlight : cutefish::ui::withAlpha(cutefish::ui::ColorId::Text, 0.60));
    }

    void hoverChanged() override { requestPaint(); }
    void pointerPress(const cutefish::ui::PointerEvent&) override {}
    void pointerRelease(const cutefish::ui::PointerEvent& ev) override
    {
        if (localRect().contains(ev.position) && onClicked)
            onClicked();
    }

private:
    cutefish::ui::Label* m_label = nullptr;
};

class SpotlightWindow::ResultRowView : public cutefish::ui::View
{
public:
    ResultRowView(int entryIndex,
                  std::string iconName,
                  std::string title,
                  std::string subtitle,
                  std::vector<std::string> actionLabels,
                  bool isFile,
                  bool isDir = false,
                  std::function<void(int, int)> actionHandler = {})
        : m_entryIndex(entryIndex)
        , m_actionLabels(std::move(actionLabels))
        , m_actionHandler(std::move(actionHandler))
    {
        setTracksHover(true);
        setCursorShape(cutefish::ui::CursorShape::Pointer);

        std::string resolvedIcon = std::move(iconName);
        if (resolvedIcon.empty() || cutefish::ui::themeIconPath(resolvedIcon, 48).empty())
            resolvedIcon = isFile ? "text-x-generic" : "application-x-executable";

        m_icon = addChild<cutefish::ui::ThemeIcon>(std::move(resolvedIcon), isFile ? 28.0 : 30.0);
        m_icon->setThemeSize(48);

        m_title = addChild<cutefish::ui::Label>(std::move(title));
        m_title->setFontSize(14.5);
        m_title->setWeight(500);
        m_title->setSubpixelAntialiasing(false);
        m_title->setElide(cutefish::ui::Label::Elide::Right);
        m_title->setVerticallyCentered(true);

        if (!subtitle.empty()) {
            m_subtitle = addChild<cutefish::ui::Label>(std::move(subtitle));
            m_subtitle->setFontSize(12.0);
            m_subtitle->setWeight(400);
            m_subtitle->setSubpixelAntialiasing(false);
            m_subtitle->setElide(isFile ? cutefish::ui::Label::Elide::Middle
                                        : cutefish::ui::Label::Elide::Right);
            m_subtitle->setColor(cutefish::ui::withAlpha(cutefish::ui::ColorId::Text, 0.56));
            m_subtitle->setVerticallyCentered(true);
        }

        for (size_t bi = 0; bi < m_actionLabels.size(); ++bi) {
            auto* btn = addChild<ActionButtonView>(m_actionLabels[bi]);
            btn->setName("action." + std::to_string(m_entryIndex) + "." + std::to_string(bi));
            m_actions.push_back(btn);
        }
        for (size_t bi = 0; bi < m_actionLabels.size(); ++bi) {
            auto* btn = m_actions[bi];
            btn->onClicked = [this, bi] {
                std::ofstream log("/tmp/spotfish_debug.log", std::ios::app);
                log << "BTN_CLICKED button=" << bi << " entry=" << m_entryIndex << "\n";
                if (m_actionHandler)
                    m_actionHandler(static_cast<int>(bi), m_entryIndex);
            };
        }
    }

    int entryIndex() const { return m_entryIndex; }

    void setSelected(bool selected)
    {
        if (m_selected == selected)
            return;
        m_selected = selected;
        updateTextColors();
        requestPaint();
    }

    bool acceptsPointer() const override { return true; }

    std::function<void(int entryIndex)> onHovered;
    std::function<void(int entryIndex)> onActivated;

protected:
    void layout() override
    {
        const double w = localRect().width;
        const double h = localRect().height;
        const double iconSize = m_icon->sizeHint().width;
        const double iconX = 20.0;
        const double iconY = (h - iconSize) * 0.5;
        m_icon->setGeometry({iconX, iconY, iconSize, iconSize});

        double totalBtnW = 0.0;
        for (auto* btn : m_actions) {
            totalBtnW += btn->sizeHint().width;
        }
        if (!m_actions.empty())
            totalBtnW += static_cast<double>(m_actions.size() - 1) * 6.0;
        const double rightMargin = 20.0;
        double btnX = std::max(iconX + iconSize + 12.0, w - rightMargin - totalBtnW);
        for (auto* btn : m_actions) {
            auto bs = btn->sizeHint();
            btn->setGeometry({btnX, (h - bs.height) * 0.5, bs.width, bs.height});
            btnX += bs.width + 6.0;
        }

        const double textX = iconX + iconSize + 13.0;
        const double textRight = m_actions.empty() ? (w - 20.0) : (w - rightMargin - totalBtnW - 12.0);
        const double textW = std::max(0.0, textRight - textX);
        if (m_subtitle) {
            m_title->setGeometry({textX, 5.0, textW, 21.0});
            m_subtitle->setGeometry({textX, 25.0, textW, 17.0});
        } else {
            m_title->setGeometry({textX, 0.0, textW, h});
        }
    }

    void paint(cutefish::ui::Painter& painter) override
    {
        if (!m_selected && !isHovered())
            return;

        const auto& theme = cutefish::ui::Theme::current();
        cutefish::ui::RectF pill = localRect().adjusted(10.0, 2.0, -10.0, -2.0);
        cutefish::ui::Color bg = m_selected
                                     ? theme.highlight.withAlpha(theme.darkMode ? 0.34 : 0.22)
                                     : theme.text.withAlpha(theme.darkMode ? 0.07 : 0.06);
        painter.fillRoundedRect(pill, 11.0, bg, cutefish::ui::Corners::Continuous);

        if (m_selected) {
            painter.strokeRoundedRect(pill, 11.0, theme.highlight.withAlpha(0.45), 1,
                                      cutefish::ui::Corners::Continuous);
        }
    }

    void hoverChanged() override
    {
        if (isHovered() && onHovered)
            onHovered(m_entryIndex);
        requestPaint();
    }

    void pointerPress(const cutefish::ui::PointerEvent&) override {}
    void pointerRelease(const cutefish::ui::PointerEvent& ev) override
    {
        std::ofstream log("/tmp/spotfish_debug.log", std::ios::app);
        log << "ROW_RELEASED x=" << ev.position.x << " y=" << ev.position.y
            << " rowW=" << localRect().width << " rowH=" << localRect().height << "\n";

        // Si el clic cae sobre un botón, deja que el botón lo gestione.
        for (auto* btn : m_actions) {
            if (btn && btn->geometry().contains(ev.position))
                return;
        }

        if (localRect().contains(ev.position) && onActivated)
            onActivated(m_entryIndex);
    }

private:
    void updateTextColors()
    {
        m_title->setColor(cutefish::ui::ColorId::Text);
    }

    int m_entryIndex = -1;
    bool m_selected = false;
    std::vector<std::string> m_actionLabels;
    std::vector<ActionButtonView*> m_actions;
    std::function<void(int, int)> m_actionHandler;
    cutefish::ui::ThemeIcon* m_icon = nullptr;
    cutefish::ui::Label* m_title = nullptr;
    cutefish::ui::Label* m_subtitle = nullptr;
};

SpotlightWindow::SpotlightWindow(SearchEngine& searchEngine, bool autoHideOnDeactivate)
    : m_searchEngine(searchEngine)
    , m_autoHideOnDeactivate(autoHideOnDeactivate)
    , m_openAnim(this)
    , m_closeAnim(this)
    , m_heightAnim(this)
{
    // Inicializar traducciones (gettext)
    const char* home = std::getenv("HOME");
    std::string localeDir = home ? (std::string(home) + "/.local/share/locale") : "/usr/share/locale";
    Translator::init(localeDir);

    // Pre-cargar iconos comunes para que se vean inmediatamente
    cutefish::ui::preloadThemeIcons(
        {"system-search", "folder", "text-x-generic", "application-x-executable"},
        48, 1.0);

    setTitle(TR("Spotlight"));
    setTranslucentSubpixelText(false);
    setBackgroundColor(cutefish::ui::Color{0, 0, 0, 0});
    setUserResizable(false);
    setSkipTaskbar(true);
    setAlwaysOnTop(true);
    setCastsShadow(false);
    setLevel(cutefish::ui::WindowLevel::AboveDock);
    setResizeAroundCenter(false);
    setMinimumSize({kWindowWidth, kSearchBarHeight});
    setMaximumSize({kWindowWidth, kSearchBarHeight + 1.0 + kMaxResultsHeight + 60.0});
    resize({kWindowWidth, kSearchBarHeight});

    setupUi();
    applyThemeAndGlass();
    positionLikeSpotlight();

    m_themeChanged = cutefish::ui::Theme::changed().connect([this] {
        applyThemeAndGlass();
    });
    m_indexUpdated = m_searchEngine.indexUpdated.connect([this] {
        if (!query().empty())
            updateResults();
    });

    onCloseRequested = [this] {
        closeAnimated();
    };
    onActiveChanged = [this] {
        if (isActive()) {
            m_hasActivatedOnce = true;
            return;
        }
        if (m_autoHideOnDeactivate && m_hasActivatedOnce && !m_activateGraceTimer.isActive() && !m_closing) {
            closeAnimated();
        }
    };
}

SpotlightWindow::~SpotlightWindow() = default;

void SpotlightWindow::setupUi()
{
    auto card = std::make_unique<CardView>(this);
    m_card = card.get();
    setContentView(std::move(card));

    m_searchIcon = m_card->addChild<cutefish::ui::Icon>("search", 21.0);
    m_searchIcon->setColor(cutefish::ui::ColorId::Text);
    // Pre-cargar iconos del tema para apps y archivos (cuando estén disponibles)
    cutefish::ui::preloadThemeIcons(
        {"system-search", "folder", "text-x-generic", "application-x-executable"},
        48, 1.0);

    m_input = m_card->addChild<SearchInput>();
    m_input->setFrameVisible(false);
    m_input->setFontSize(17.0);
    m_input->setFontWeight(450);
    m_input->setTextMargins(0.0, 0.0);
    m_input->setContextMenuEnabled(false);
    m_input->setPlaceholder(TR("Search…"));
    m_input->setTextColor(cutefish::ui::ColorId::Text);
    m_input->setPlaceholderColor(cutefish::ui::withAlpha(cutefish::ui::ColorId::Text, 0.42));

    m_calcBadge = m_card->addChild<CalcBadgeView>();
    m_calcBadge->setVisible(false);
    m_calcBadge->onClicked = [this] {
        copyCalcResult();
    };

    // Sin divisor entre el campo y los resultados: la línea blanca que
    // quedaba justo debajo de donde se escribe no está en el dock.

    m_scrollView = m_card->addChild<cutefish::ui::ScrollView>();
    m_scrollView->setName("results");
    m_scrollView->setVisible(false);
    m_scrollView->setScrollDirections(false, true);
    // AsNeeded: la barra aparece al desplazar y desaparece sola, sin bloquear
    // el ancho de las filas ni absorber clicks sobre los botones.
    m_scrollView->setVerticalBarPolicy(cutefish::ui::ScrollView::BarPolicy::AsNeeded);
    // Los botones de cada fila pueden superponerse a la franja de la barra;
    // sin esto la barra capta sus presses antes de que lleguen a los botones.
    m_scrollView->setBarsBelowContent(true);
    // Sin rebote: el contenido no estira más allá de sus límites.
    m_scrollView->setElastic(false);
    // Recorte visual de las esquinas del área de resultados (el CardView ya no
    // usa setClipsChildren para no interferir con el hit-testing).
    m_scrollView->setCornerRadius(kCornerRadius);
    m_scrollView->setBottomCornerRadius(kCornerRadius);

    m_resultsContainer = m_scrollView->setContent<ResultsContainer>();

    m_input->onTextChanged = [this] {
        m_justCopied = false;
        m_copiedTimer.stop();
        updateResults();
    };
    m_input->onAccepted = [this] {
        activateCurrent();
    };
    m_input->onNavigate = [this](int delta) {
        moveSelection(delta);
    };
    m_input->onEscape = [this] {
        closeAnimated();
    };
    m_input->onCopyShortcut = [this]() -> bool {
        if (!m_calcResult)
            return false;
        copyCalcResult();
        return true;
    };

    setPrepareFrameHandler([this] {
        const double w = size().width;
        const double h = size().height;
        m_card->setGeometry({0.0, 0.0, w, h});

        // Mantener el body shape sincronizado con el tamaño real de cada frame,
        // para que el compositor no dibuje su propio borde/outline sobre la ventana.
        // Mantener el contorno del cuerpo y el blur sincronizados con el
        // tamaño real de cada frame.
        const cutefish::ui::RectF frameBody{0.0, 0.0, w, h};
        setBackgroundBlur(frameBody, kCornerRadius);
        applyBodyShape(frameBody, kCornerRadius);

        const double leftPad = 16.0;
        const double iconSize = 30.0;
        // The glass bead is centred on the old glyph's spot, so the search
        // field's text keeps its place.
        m_searchIcon->setGeometry({leftPad, (kSearchBarHeight - iconSize) * 0.5, iconSize, iconSize});

        double badgeW = 0.0;
        if (m_calcBadge->isVisible()) {
            auto bs = m_calcBadge->sizeHint();
            badgeW = bs.width;
            m_calcBadge->setGeometry({w - 16.0 - badgeW, (kSearchBarHeight - bs.height) * 0.5, badgeW, bs.height});
        }

        const double inputX = leftPad + iconSize + 10.0;
        const double inputRight = m_calcBadge->isVisible() ? (w - 16.0 - badgeW - 10.0) : (w - 18.0);
        const double inputH = 38.0;
        m_input->setGeometry({inputX, (kSearchBarHeight - inputH) * 0.5, std::max(40.0, inputRight - inputX), inputH});

        double scrollH = std::max(0.0, h - kSearchBarHeight);
        m_scrollView->setGeometry({0.0, kSearchBarHeight, w, scrollH});
    });
}

// The compositor outlines and shadows the rounded body setBackgroundBlur
// gives it. Naming the body explicitly with setBodyShape stops that outline
// being drawn, which is the frame seen around the glass.
void SpotlightWindow::applyBodyShape(const cutefish::ui::RectF& rect, double radius)
{
    // Naming the body stops the compositor from outlining the window itself,
    // so the single lit edge is the glass material's (as on the dock) and not
    // a second border drawn on top of it.
    cutefish::ui::Path path;
    path.addRoundedRect(rect, radius, radius);
    setBodyShape(path);
}

void SpotlightWindow::applyThemeAndGlass()
{
    const auto& theme = cutefish::ui::Theme::current();
    setBackgroundGlass(dockStyleGlassMaterial(theme.darkMode));
    const cutefish::ui::RectF body{0.0, 0.0, size().width, size().height};
    setBackgroundBlur(body, kCornerRadius);
    applyBodyShape(body, kCornerRadius);
    requestPaint();
}

void SpotlightWindow::positionLikeSpotlight()
{
    auto* app = cutefish::ui::Application::instance();
    if (!app)
        return;

    const auto screens = app->screens();
    if (screens.empty())
        return;

    const cutefish::ui::Application::Screen* target = &screens.front();
    for (const auto& s : screens) {
        if (s.primary) {
            target = &s;
            break;
        }
    }

    cutefish::ui::RectF area = target->workArea.width > 0 ? target->workArea : target->geometry;
    // Place in device pixels, which is what the screenshot shows, so the
    // window lands where it is looked for at any scale.
    const double scale = target->scale > 0 ? target->scale : 1.0;
    double cx = area.x + area.width * 0.5;
    double topY = area.y + std::clamp(area.height * 0.22, 68.0, 240.0);
    double leftX = cx - kWindowWidth * 0.5;
    if (const char* px = std::getenv("SPOTFISH_PREVIEW_X"))
        leftX = std::atof(px);
    if (const char* py = std::getenv("SPOTFISH_PREVIEW_Y"))
        topY = std::atof(py);
    leftX *= scale;
    topY *= scale;

    if (!setScreenPosition({leftX, topY})) {
        cutefish::ui::PlacementAnchor anchor;
        anchor.rect = {cx - 1.0, topY, 2.0, 1.0};
        anchor.anchor = cutefish::ui::PopupAnchor::Top;
        anchor.gravity = cutefish::ui::PopupAnchor::Bottom;
        setPlacementAnchor(anchor);
    }
}

void SpotlightWindow::updateTransformAndBlur(double scale, double translateY)
{
    const double w = size().width;
    const double h = size().height;

    if (std::abs(scale - 1.0) < 1e-4 && std::abs(translateY) < 1e-3) {
        m_card->setTransform({});
        setBackgroundBlur({0.0, 0.0, w, h}, kCornerRadius);
        applyBodyShape({0.0, 0.0, w, h}, kCornerRadius);
        return;
    }

    m_card->setTransform({{0.0, translateY}, scale});
    double sw = w * scale;
    double sh = h * scale;
    double sx = std::max(0.0, (w - sw) * 0.5);
    double sy = std::max(0.0, (h - sh) * 0.5 + translateY);
    sw = std::min(sw, w - sx);
    sh = std::min(sh, h - sy);
    setBackgroundBlur({sx, sy, sw, sh}, kCornerRadius * scale);
    applyBodyShape({sx, sy, sw, sh}, kCornerRadius * scale);
}

void SpotlightWindow::openAnimated()
{
    m_closing = false;
    m_closeAnim.stop();
    m_searchEngine.refreshFileIndexIfNeeded(false);

    m_animProgress = 0.0;
    setOpacity(0.0);
    updateTransformAndBlur(0.93, -6.0);

    m_activateGraceTimer.setSingleShot(true);
    m_activateGraceTimer.start(std::chrono::milliseconds(160));

    show();
    activate();
    m_input->setFocus(cutefish::ui::FocusReason::Other);

    m_openAnim.setDuration(std::chrono::milliseconds(220));
    m_openAnim.setEasing(cutefish::ui::Animation::Easing::OutCubic);
    m_openAnim.onUpdate = [this](double v) {
        m_animProgress = v;
        double s = 0.93 + 0.07 * v;
        double dy = (1.0 - v) * -1.5;  // rebote muy suave
        setOpacity(v);
        updateTransformAndBlur(s, dy);
    };
    m_openAnim.onFinished = [this] {
        m_animProgress = 1.0;
        setOpacity(1.0);
        updateTransformAndBlur(1.0, 0.0);
        m_input->setFocus(cutefish::ui::FocusReason::Other);
    };
    m_openAnim.start();
}

void SpotlightWindow::closeAnimated()
{
    if (m_closing)
        return;
    m_closing = true;
    m_openAnim.stop();
    m_heightAnim.stop();

    const double startP = m_animProgress > 0.0 ? m_animProgress : 1.0;

    m_closeAnim.setDuration(std::chrono::milliseconds(140));
    m_closeAnim.setEasing(cutefish::ui::Animation::Easing::InQuad);
    m_closeAnim.onUpdate = [this, startP](double v) {
        double p = startP * (1.0 - v);
        m_animProgress = p;
        double s = 0.94 + 0.06 * p;
        double dy = (1.0 - p) * -1.5;  // rebote muy suave
        setOpacity(p);
        updateTransformAndBlur(s, dy);
    };
    m_closeAnim.onFinished = [this] {
        m_animProgress = 0.0;
        setOpacity(0.0);
        if (onDismissed)
            onDismissed();
    };
    m_closeAnim.start();
}

void SpotlightWindow::setQuery(const std::string& query)
{
    m_input->setText(query);
}

std::string SpotlightWindow::query() const
{
    return m_input->text();
}

void SpotlightWindow::updateResults()
{
    const std::string q = query();
    m_calcResult = evaluateExpression(q);

    if (m_calcResult) {
        m_calcBadge->setResult(m_calcResult->formatted, m_justCopied);
        m_calcBadge->setVisible(true);
    } else if (m_justCopied) {
        m_calcBadge->setResult({}, true);
        m_calcBadge->setVisible(true);
    } else {
        m_calcBadge->setVisible(false);
    }

    if (q.empty()) {
        m_results = {};
        m_showAllApps = false;
        m_showAllFiles = false;
    } else {
        // Reset "show all" flags when query changes
        m_showAllApps = false;
        m_showAllFiles = false;
        m_results = m_searchEngine.search(q, 12, 12);
    }

    rebuildResultViews();
    requestLayout();
}

void SpotlightWindow::rebuildResultViews()
{
    while (!m_resultsContainer->children().empty())
        m_resultsContainer->takeChild(m_resultsContainer->children().front().get());

    m_entries.clear();
    m_rowViews.clear();
    m_selectedEntryIndex = -1;

    const std::string q = query();
    const bool hasApps = !m_results.apps.empty();
    const bool hasFiles = !m_results.files.empty();

    double y = 6.0;
    const double rowW = kWindowWidth;

    if (hasApps) {
        DisplayEntry sec;
        sec.kind = DisplayEntry::Kind::Section;
        sec.withTopDivider = false;
        sec.sectionTitle = TR("Applications");
        sec.y = y;
        sec.height = 24.0;
        m_entries.push_back(sec);

        auto* sep = m_resultsContainer->addChild<SectionSeparatorView>(sec.sectionTitle, false);
        sep->setGeometry({0.0, sec.y, rowW, sec.height});
        y += sec.height;

        const size_t appsToShow = m_showAllApps ? m_results.apps.size()
                                                : std::min(m_results.apps.size(), static_cast<size_t>(kMaxCollapsedResults));
        for (size_t ai = 0; ai < appsToShow; ++ai) {
            const auto& app = m_results.apps[ai];
            int idx = static_cast<int>(m_entries.size());
            DisplayEntry item;
            item.kind = DisplayEntry::Kind::App;
            item.app = app;
            item.y = y;
            item.height = 48.0;
            m_entries.push_back(item);

            std::vector<std::string> appActions = {TR("Open")};
            auto* row = m_resultsContainer->addChild<ResultRowView>(
                idx,
                app.iconName.empty() ? "application-x-executable" : app.iconName,
                app.name,
                app.subtitle,
                appActions,
                false,
                false,
                [this, idx](int buttonIndex, int entryIdx) {
                    if (entryIdx < 0 || entryIdx >= static_cast<int>(m_entries.size()))
                        return;
                    if (onActionInvoked)
                        onActionInvoked(buttonIndex, entryIdx);
                    const DisplayEntry& ent = m_entries[entryIdx];
                    if (ent.kind == DisplayEntry::Kind::App)
                        launchSelectedApp(ent.app);
                });
            row->setName("row." + std::to_string(idx));
            row->setGeometry({0.0, item.y, rowW, item.height});
            row->onHovered = [this](int entryIdx) {
                m_selectedEntryIndex = entryIdx;
                updateSelectionVisuals();
            };
            row->onActivated = [this](int entryIdx) {
                m_selectedEntryIndex = entryIdx;
                activateCurrent();
            };
            m_rowViews.push_back(row);
            if (m_selectedEntryIndex < 0)
                m_selectedEntryIndex = idx;
            y += item.height;
        }

        // "Show more" for apps
        if (!m_showAllApps && m_results.apps.size() > static_cast<size_t>(kMaxCollapsedResults)) {
            const size_t remaining = m_results.apps.size() - kMaxCollapsedResults;
            std::string moreText = TRN("Show %d more…", "Ver %d más…", remaining);
            char buf[64];
            snprintf(buf, sizeof(buf), moreText.c_str(), static_cast<int>(remaining));
            moreText = buf;
            auto* showMore = m_resultsContainer->addChild<ShowMoreView>(moreText);
            showMore->setGeometry({0.0, y, rowW, 28.0});
            showMore->onClicked = [this] {
                m_showAllApps = true;
                rebuildResultViews();
            };
            y += 28.0;
        }
    }

    if (hasFiles) {
        DisplayEntry sec;
        sec.kind = DisplayEntry::Kind::Section;
        sec.withTopDivider = hasApps;
        sec.sectionTitle = TR("Files");
        sec.y = y;
        sec.height = hasApps ? 32.0 : 24.0;
        m_entries.push_back(sec);

        auto* sep = m_resultsContainer->addChild<SectionSeparatorView>(sec.sectionTitle, hasApps);
        sep->setGeometry({0.0, sec.y, rowW, sec.height});
        y += sec.height;

        const size_t filesToShow = m_showAllFiles ? m_results.files.size()
                                                  : std::min(m_results.files.size(), static_cast<size_t>(kMaxCollapsedResults));
        for (size_t fi = 0; fi < filesToShow; ++fi) {
            const auto& file = m_results.files[fi];
            int idx = static_cast<int>(m_entries.size());
            DisplayEntry item;
            item.kind = DisplayEntry::Kind::File;
            item.file = file;
            item.y = y;
            item.height = 48.0;
            m_entries.push_back(item);

            std::vector<std::string> fileActions = {
                TR("Open"),
                TR("Open location"),
            };
            auto* row = m_resultsContainer->addChild<ResultRowView>(
                idx,
                file.iconName,
                file.name,
                file.displayDir,
                fileActions,
                true,
                file.isDir,
                [this, idx](int buttonIndex, int entryIdx) {
                    if (entryIdx < 0 || entryIdx >= static_cast<int>(m_entries.size()))
                        return;
                    if (onActionInvoked)
                        onActionInvoked(buttonIndex, entryIdx);
                    const DisplayEntry& ent = m_entries[entryIdx];
                    if (ent.kind != DisplayEntry::Kind::File)
                        return;
                    if (buttonIndex == 0)
                        openSelectedFile(ent.file);
                    else
                        openFileLocation(ent.file);
                });
            row->setName("row." + std::to_string(idx));
            row->setGeometry({0.0, item.y, rowW, item.height});
            row->onHovered = [this](int entryIdx) {
                m_selectedEntryIndex = entryIdx;
                updateSelectionVisuals();
            };
            row->onActivated = [this](int entryIdx) {
                m_selectedEntryIndex = entryIdx;
                activateCurrent();
            };
            m_rowViews.push_back(row);
            if (m_selectedEntryIndex < 0)
                m_selectedEntryIndex = idx;
            y += item.height;
        }

        // "Show more" for files
        if (!m_showAllFiles && m_results.files.size() > static_cast<size_t>(kMaxCollapsedResults)) {
            const size_t remaining = m_results.files.size() - kMaxCollapsedResults;
            std::string moreText = TRN("Show %d more…", "Ver %d más…", remaining);
            char buf[64];
            snprintf(buf, sizeof(buf), moreText.c_str(), static_cast<int>(remaining));
            moreText = buf;
            auto* showMore = m_resultsContainer->addChild<ShowMoreView>(moreText);
            showMore->setGeometry({0.0, y, rowW, 28.0});
            showMore->onClicked = [this] {
                m_showAllFiles = true;
                rebuildResultViews();
            };
            y += 28.0;
        }
    }

    const bool showEmptyHint = !q.empty() && !hasApps && !hasFiles && !m_calcResult;
    if (showEmptyHint) {
        DisplayEntry hint;
        hint.kind = DisplayEntry::Kind::EmptyHint;
        hint.y = y;
        hint.height = 42.0;
        m_entries.push_back(hint);

        auto* label = m_resultsContainer->addChild<cutefish::ui::Label>(
            TR("No results found"));
        label->setFontSize(13.5);
        label->setSubpixelAntialiasing(false);
        label->setColor(cutefish::ui::withAlpha(cutefish::ui::ColorId::Text, 0.52));
        label->setTextAlignment(cutefish::ui::Label::TextAlignment::Center);
        label->setVerticallyCentered(true);
        label->setGeometry({20.0, y, rowW - 40.0, 42.0});
        y += 42.0;
    }

    const bool showList = hasApps || hasFiles || showEmptyHint;
    m_scrollView->setVisible(showList);

    if (showList) {
        y += 8.0;
        m_resultsContainer->setGeometry({0.0, 0.0, rowW, y});
        static_cast<ResultsContainer*>(m_resultsContainer)->setContentHeight(y);
        m_scrollView->setScrollPosition({0.0, 0.0});
        updateSelectionVisuals();
        double listH = std::min(y, kMaxResultsHeight);
        animateHeightTo(kSearchBarHeight + listH);
    } else {
        m_resultsContainer->setGeometry({0.0, 0.0, rowW, 0.0});
        static_cast<ResultsContainer*>(m_resultsContainer)->setContentHeight(0.0);
        animateHeightTo(kSearchBarHeight);
    }
}

void SpotlightWindow::animateHeightTo(double targetHeight)
{
    if (std::abs(m_targetHeight - targetHeight) < 0.5 && std::abs(m_currentHeight - targetHeight) < 0.5)
        return;

    m_targetHeight = targetHeight;
    m_heightAnimStart = m_currentHeight;
    m_heightAnim.stop();

    if (!cutefish::ui::Application::instance() ||
        cutefish::ui::Application::instance()->platform() == cutefish::ui::Application::Platform::Headless) {
        m_currentHeight = targetHeight;
        resize({kWindowWidth, m_currentHeight});
        updateTransformAndBlur(1.0, 0.0);
        requestLayout();
        return;
    }

    m_heightAnim.setDuration(std::chrono::milliseconds(340));
    m_heightAnim.setEasing(cutefish::ui::Animation::Easing::OutQuad);
    m_heightAnim.onUpdate = [this](double v) {
        m_currentHeight = m_heightAnimStart + (m_targetHeight - m_heightAnimStart) * v;
        resize({kWindowWidth, m_currentHeight});
        double s = m_animProgress < 1.0 && !m_closing ? (0.93 + 0.07 * m_animProgress) : 1.0;
        double dy = m_animProgress < 1.0 && !m_closing ? ((1.0 - m_animProgress) * -1.5) : 0.0;
        updateTransformAndBlur(s, dy);
    };
    m_heightAnim.onFinished = [this] {
        m_currentHeight = m_targetHeight;
        resize({kWindowWidth, m_currentHeight});
        updateTransformAndBlur(1.0, 0.0);
    };
    m_heightAnim.start();
}

void SpotlightWindow::updateSelectionVisuals()
{
    for (auto* row : m_rowViews)
        row->setSelected(row->entryIndex() == m_selectedEntryIndex);
}

void SpotlightWindow::moveSelection(int delta)
{
    std::vector<int> selectable;
    selectable.reserve(m_entries.size());
    for (int i = 0; i < static_cast<int>(m_entries.size()); ++i) {
        if (m_entries[i].kind == DisplayEntry::Kind::App ||
            m_entries[i].kind == DisplayEntry::Kind::File) {
            selectable.push_back(i);
        }
    }
    if (selectable.empty())
        return;

    int curPos = 0;
    for (size_t i = 0; i < selectable.size(); ++i) {
        if (selectable[i] == m_selectedEntryIndex) {
            curPos = static_cast<int>(i);
            break;
        }
    }

    int count = static_cast<int>(selectable.size());
    int nextPos = (curPos + delta) % count;
    if (nextPos < 0)
        nextPos += count;
    m_selectedEntryIndex = selectable[nextPos];
    updateSelectionVisuals();

    const DisplayEntry& ent = m_entries[m_selectedEntryIndex];
    m_scrollView->ensureVisible({0.0, ent.y - 4.0, kWindowWidth, ent.height + 8.0});
}

void SpotlightWindow::activateCurrent()
{
    if (m_selectedEntryIndex >= 0 && m_selectedEntryIndex < static_cast<int>(m_entries.size())) {
        const DisplayEntry& ent = m_entries[m_selectedEntryIndex];
        if (ent.kind == DisplayEntry::Kind::App) {
            launchSelectedApp(ent.app);
            return;
        }
        if (ent.kind == DisplayEntry::Kind::File) {
            openSelectedFile(ent.file);
            return;
        }
    }

    if (m_calcResult) {
        copyCalcResult();
        closeAnimated();
    }
}

void SpotlightWindow::launchSelectedApp(const AppResult& app)
{
    if (suppressActions)
        return;

    if (!app.entry)
        return;

    auto entry = app.entry;
    if (cutefish::ui::Application::instance() &&
        cutefish::ui::Application::instance()->platform() == cutefish::ui::Application::Platform::Wayland) {
        requestActivationToken([this, entry](const std::string& token) {
            SearchEngine::launchApp(*entry, token);
            closeAnimated();
        });
    } else {
        SearchEngine::launchApp(*entry);
        closeAnimated();
    }
}

void SpotlightWindow::openSelectedFile(const FileResult& file)
{
    if (suppressActions)
        return;

    std::string path = file.path;
    if (cutefish::ui::Application::instance() &&
        cutefish::ui::Application::instance()->platform() == cutefish::ui::Application::Platform::Wayland) {
        requestActivationToken([this, path](const std::string& token) {
            SearchEngine::openFile(path, token);
            closeAnimated();
        });
    } else {
        SearchEngine::openFile(path);
        closeAnimated();
    }
}

void SpotlightWindow::openFileLocation(const FileResult& file)
{
    if (suppressActions)
        return;

    std::string dir = file.path;
    size_t pos = dir.find_last_of("/");
    if (pos != std::string::npos)
        dir = dir.substr(0, pos);
    if (dir.empty())
        dir = ".";

    if (cutefish::ui::Application::instance() &&
        cutefish::ui::Application::instance()->platform() == cutefish::ui::Application::Platform::Wayland) {
        requestActivationToken([this, dir](const std::string& token) {
            SearchEngine::openFile(dir, token);
        });
    } else {
        SearchEngine::openFile(dir);
    }
}

void SpotlightWindow::copyCalcResult()
{
    if (!m_calcResult)
        return;

    cutefish::ui::Clipboard::setText(m_calcResult->formatted);
    m_justCopied = true;
    m_calcBadge->setResult(m_calcResult->formatted, true);
    m_calcBadge->setVisible(true);
    requestLayout();

    m_copiedTimer.setSingleShot(true);
    m_copiedTimer.onTimeout = [this] {
        m_justCopied = false;
        if (m_calcResult) {
            m_calcBadge->setResult(m_calcResult->formatted, false);
        } else {
            m_calcBadge->setVisible(false);
        }
        requestLayout();
    };
    m_copiedTimer.start(std::chrono::milliseconds(1200));
}

} // namespace spotlight
