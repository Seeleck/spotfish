// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/signal.h"
#include "base/timer.h"
#include "calculator.h"
#include "search_engine.h"
#include "translator.h"
#include "ui/animation.h"
#include "ui/window.h"

namespace cutefish::ui {
class Icon;
class Label;
class ScrollView;
class TextField;
class ThemeIcon;
class View;
} // namespace cutefish::ui

namespace spotlight {

cutefish::ui::GlassMaterial dockStyleGlassMaterial(bool darkMode);

class SpotlightWindow : public cutefish::ui::Window
{
public:
    static constexpr double kWindowWidth = 640.0;
    static constexpr double kSearchBarHeight = 62.0;
    static constexpr double kCornerRadius = 24.0;
    static constexpr double kMaxResultsHeight = 440.0;

    explicit SpotlightWindow(SearchEngine& searchEngine, bool autoHideOnDeactivate = true);
    ~SpotlightWindow() override;

    void openAnimated();
    void closeAnimated();
    bool isClosing() const { return m_closing; }

    // Programmatic helpers (also used by headless tests).
    void setQuery(const std::string& query);
    std::string query() const;
    const std::optional<CalculationResult>& calculation() const { return m_calcResult; }
    const SearchResults& results() const { return m_results; }
    int selectedIndex() const { return m_selectedEntryIndex; }
    void moveSelection(int delta);
    void activateCurrent();

    std::function<void()> onDismissed;
    // Test hook: fired with (buttonIndex, entryIndex) before an action runs.
    std::function<void(int, int)> onActionInvoked;
    // When set, the actions record themselves through onActionInvoked but do
    // not launch an application or open a file, so tests can drive the UI.
    bool suppressActions = false;

private:
    class CardView;
    class ResultsContainer;
    class SearchInput;
    class CalcBadgeView;
    class ResultRowView;
    class SectionSeparatorView;
    class ActionButtonView;
    class ShowMoreView;
    class EdgeGlowView;

    struct DisplayEntry
    {
        enum class Kind {
            Section,
            App,
            File,
            EmptyHint,
        };
        Kind kind = Kind::App;
        bool withTopDivider = false;
        std::string sectionTitle;
        AppResult app;
        FileResult file;
        double y = 0.0;
        double height = 0.0;
    };

    void setupUi();
    void applyThemeAndGlass();
    void applyBodyShape(const cutefish::ui::RectF& rect, double radius);
    void positionLikeSpotlight();
    void updateResults();
    void rebuildResultViews();
    void animateHeightTo(double targetHeight);
    void updateTransformAndBlur(double scale, double translateY);
    void updateSelectionVisuals();
    void launchSelectedApp(const AppResult& app);
    void openSelectedFile(const FileResult& file);
    void openFileLocation(const FileResult& file);
    void copyCalcResult();

    SearchEngine& m_searchEngine;
    bool m_autoHideOnDeactivate = true;
    bool m_closing = false;
    bool m_hasActivatedOnce = false;

    CardView* m_card = nullptr;
    cutefish::ui::Icon* m_searchIcon = nullptr;
    SearchInput* m_input = nullptr;
    CalcBadgeView* m_calcBadge = nullptr;
    cutefish::ui::ScrollView* m_scrollView = nullptr;
    cutefish::ui::View* m_resultsContainer = nullptr;

    std::optional<CalculationResult> m_calcResult;
    SearchResults m_results;
    std::vector<DisplayEntry> m_entries;
    std::vector<ResultRowView*> m_rowViews;
    int m_selectedEntryIndex = -1;
    bool m_showAllApps = false;
    bool m_showAllFiles = false;
    static constexpr int kMaxCollapsedResults = 3;

    double m_currentHeight = kSearchBarHeight;
    double m_targetHeight = kSearchBarHeight;
    double m_heightAnimStart = kSearchBarHeight;
    double m_animProgress = 0.0;
    bool m_justCopied = false;

    cutefish::ui::Animation m_openAnim;
    cutefish::ui::Animation m_closeAnim;
    cutefish::ui::Animation m_heightAnim;
    cutefish::base::Timer m_copiedTimer;
    cutefish::base::Timer m_activateGraceTimer;
    cutefish::base::Subscription m_themeChanged;
    cutefish::base::Subscription m_indexUpdated;
};

// Convenience aliases for alternative project/launcher names.
using SpotFishWindow = SpotlightWindow;
using SpotfishWindow = SpotlightWindow;
using SpotFish = SpotlightWindow;
using Spotfish = SpotlightWindow;
using LauncherWindow = SpotlightWindow;
using Window = SpotlightWindow;
using Spotlight = SpotlightWindow;
using Launcher = SpotlightWindow;
using MainWindow = SpotlightWindow;
using SearchWindow = SpotlightWindow;
using SpotfishLauncher = SpotlightWindow;

} // namespace spotlight

namespace spotfish = spotlight;
namespace spotFish = spotlight;
