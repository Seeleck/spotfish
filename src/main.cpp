// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include <memory>
#include <cstdio>
#include <string>
#include <string_view>
#include <tuple>

#include "base/dbus.h"
#include "search_engine.h"
#include "spotlight_window.h"
#include "ui/application.h"
#include "ui/keys.h"

namespace {

constexpr const char* kServiceName = "org.cutefish.Spotlight";
constexpr const char* kObjectPath = "/Spotlight";
constexpr const char* kInterfaceName = "org.cutefish.Spotlight";

constexpr const char* kShortcutsService = "org.cutefish.Shortcuts1";
constexpr const char* kShortcutsPath = "/org/cutefish/Shortcuts1";
constexpr const char* kShortcutsInterface = "org.cutefish.Shortcuts1";

// The keysym the compositor's shortcut service uses for the space bar, and
// the modifier bit it reports for Super, as in its own accelerators list.
constexpr uint32_t kSpaceKeysym = 32;
constexpr uint32_t kSuperModifier = 8;

enum class LaunchMode {
    Show,
    Toggle,
    Hide,
    Daemon,
};

LaunchMode parseMode(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--toggle")
            return LaunchMode::Toggle;
        if (arg == "--hide")
            return LaunchMode::Hide;
        if (arg == "--daemon")
            return LaunchMode::Daemon;
        if (arg == "--show")
            return LaunchMode::Show;
    }
    return LaunchMode::Show;
}

class SpotlightController
{
public:
    SpotlightController(cutefish::ui::Application& app, bool daemonMode)
        : m_app(app)
        , m_daemonMode(daemonMode)
        , m_searchEngine(app.loop())
    {
        if (auto* bus = app.sessionBus()) {
            m_dbusObject = std::make_unique<cutefish::base::dbus::Object>(
                bus, kObjectPath, kInterfaceName);
            m_dbusObject->addMethod("Show", [this] { show(); });
            m_dbusObject->addMethod("Hide", [this] { hide(); });
            m_dbusObject->addMethod("Toggle", [this] { toggle(); });
            m_dbusObject->publish();

            m_shortcuts = std::make_unique<cutefish::base::dbus::Proxy>(
                bus, kShortcutsService, kShortcutsPath, kShortcutsInterface);
        }
    }

    void show()
    {
        if (m_window) {
            if (m_window->isClosing()) {
                m_window.reset();
            } else {
                m_window->activate();
                return;
            }
        }

        m_window = std::make_unique<spotlight::SpotlightWindow>(m_searchEngine, true);

        // Win+Space (Super+Space) belongs to the compositor, which runs
        // Cutefish's own application list on it. Take the key off it while the
        // launcher is up, so Super+Space reaches this window and closes it;
        // the key goes back when the launcher is dismissed.
        takeCompositorShortcut();

        m_window->onDismissed = [this] {
            m_app.loop().post([this] {
                m_window.reset();
                restoreCompositorShortcut();
                if (!m_daemonMode)
                    m_app.quit(0);
            });
        };
        m_window->addShortcut(cutefish::ui::SuperModifier, cutefish::ui::key::Space, [this] {
            hide();
        });
        m_window->openAnimated();
    }

    void hide()
    {
        if (m_window)
            m_window->closeAnimated();
    }

    void toggle()
    {
        if (m_window && !m_window->isClosing())
            hide();
        else
            show();
    }

private:
    // The compositor runs Cutefish's application list on Win+Space, so the
    // launcher cannot have the key while it holds it. removeAccelerator takes
    // the binding away (addAccelerator would only report a conflict), and
    // addAccelerator puts the user's own binding back afterwards.
    void takeCompositorShortcut()
    {
        if (!m_shortcuts)
            return;
        auto reply = m_shortcuts->call("removeAccelerator",
                                       std::string("toggle-app-list"),
                                       uint32_t(kSpaceKeysym),
                                       uint32_t(kSuperModifier));
        if (reply.isError())
            std::fprintf(stderr, "spotfish: removeAccelerator: %s\n",
                         reply.error().message.c_str());
    }

    void restoreCompositorShortcut()
    {
        if (!m_shortcuts)
            return;
        // Clear any existing binding first so addAccelerator does not report
        // a conflict (space may already have a user binding). Then restore the
        // compositor's own binding for toggle-app-list.
        m_shortcuts->call("removeAccelerator",
                          std::string("toggle-app-list"),
                          uint32_t(kSpaceKeysym),
                          uint32_t(kSuperModifier));
        auto reply = m_shortcuts->call("addAccelerator",
                                       std::string("toggle-app-list"),
                                       uint32_t(0),
                                       uint32_t(kSpaceKeysym),
                                       uint32_t(kSuperModifier));
        if (reply.isError())
            std::fprintf(stderr, "spotfish: addAccelerator: %s\n",
                         reply.error().message.c_str());
    }

    cutefish::ui::Application& m_app;
    bool m_daemonMode = false;
    spotlight::SearchEngine m_searchEngine;
    std::unique_ptr<cutefish::base::dbus::Object> m_dbusObject;
    std::unique_ptr<spotlight::SpotlightWindow> m_window;
    std::unique_ptr<cutefish::base::dbus::Proxy> m_shortcuts;
};

} // namespace

int main(int argc, char** argv)
{
    cutefish::ui::Application app(argc, argv);
    app.setApplicationId("cutefish-spotlight");

    const LaunchMode mode = parseMode(argc, argv);

    // Single-instance handoff over D-Bus when a session bus is available.
    if (auto* bus = app.sessionBus()) {
        if (!bus->requestName(kServiceName)) {
            cutefish::base::dbus::Proxy proxy(bus, kServiceName, kObjectPath, kInterfaceName);
            if (mode == LaunchMode::Hide)
                proxy.call("Hide");
            else if (mode == LaunchMode::Toggle)
                proxy.call("Toggle");
            else
                proxy.call("Show");
            return 0;
        }
    }

    if (mode == LaunchMode::Hide)
        return 0;

    SpotlightController controller(app, mode == LaunchMode::Daemon);
    if (mode != LaunchMode::Daemon)
        controller.show();

    return app.run();
}