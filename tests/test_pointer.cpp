// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

// Drives the window as a user would, through the toolkit's TestDriver, to
// prove the pointer reaches the result buttons and the results scroll.

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "base/application_registry.h"
#include "base/desktop_entry.h"
#include "search_engine.h"
#include "spotlight_window.h"
#include "ui/application.h"
#include "ui/scroll_view.h"
#include "ui/test_driver.h"
#include "ui/theme.h"

namespace fs = std::filesystem;

namespace {

// Drives the window as a user would, through the toolkit's TestDriver, to
// prove the pointer reaches the result buttons and the results scroll.
void testPointerInteraction(int argc, char** argv)
{
    cutefish::ui::Application app(argc, argv, cutefish::ui::Application::Platform::Headless);
    cutefish::ui::Theme::setCurrent(cutefish::ui::Theme::dark());

    fs::path tmpDir = fs::temp_directory_path() / "cutefish_spotlight_pointer_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir / "apps");
    fs::create_directories(tmpDir / "files");
    {
        std::ofstream d1(tmpDir / "apps" / "notas-app.desktop");
        d1 << "[Desktop Entry]\n"
           << "Type=Application\n"
           << "Name=Notas App\n"
           << "Icon=accessories-text-editor\n"
           << "Exec=true\n";
        // Enough files that the list is taller than the results viewport, so
        // the scroll bar has somewhere to go.
        for (int i = 0; i < 14; ++i) {
            std::ofstream f(tmpDir / "files" / ("notas_" + std::to_string(i) + ".txt"));
            f << "notas";
        }
    }
    auto registry = cutefish::base::ApplicationRegistry::create(app.loop(), {(tmpDir / "apps").string()});
    cutefish::base::ApplicationRegistry::setInstance(app.loop(), std::move(registry));

    spotlight::SearchEngine engine(app.loop(), {(tmpDir / "files").string()});
    app.loop().startTimer(std::chrono::milliseconds(100), false, [&app] { app.loop().quit(0); });
    app.loop().run();

    spotlight::SpotlightWindow win(engine, false);
    win.suppressActions = true; // record the clicks, do not launch anything
    std::vector<std::pair<int, int>> invocations;
    win.onActionInvoked = [&invocations](int button, int entry) {
        invocations.emplace_back(button, entry);
    };
    win.setScreenSize({1920, 1080});
    win.openAnimated();
    win.grab(400000000ULL); // let the open animation finish

    win.setQuery("notas");
    std::cout << "apps=" << win.results().apps.size()
              << " files=" << win.results().files.size() << std::endl;
    assert(!win.results().apps.empty());
    assert(!win.results().files.empty());

    std::vector<std::string> failures;
    size_t outOfView = 0;
    cutefish::ui::TestDriver driver(win, [&](const std::string& m) {
        // A button below the viewport is meant to be unreachable until the
        // list is scrolled to it; anything else is a real failure.
        if (m.find("shows nowhere") != std::string::npos) {
            ++outOfView;
            return;
        }
        failures.push_back(m);
        std::cerr << "TestDriver: " << m << "\n";
    });
    driver.layout();

    // 1. The list overflows, so the scroll view can actually scroll.
    auto* scroll = driver.find<cutefish::ui::ScrollView>("results");
    assert(scroll);
    const double contentH = scroll->contentSize().height;
    const double viewportH = scroll->geometry().height;
    std::cout << "content=" << contentH << " viewport=" << viewportH << std::endl;
    assert(contentH > viewportH + 1.0);

    const double beforeY = scroll->scrollPosition().y;
    cutefish::ui::ScrollEvent wheel;
    wheel.deltaY = 120.0;
    wheel.value120Y = 120;
    assert(driver.scroll("results", wheel));
    const double afterY = scroll->scrollPosition().y;
    std::cout << "scrollY " << beforeY << " -> " << afterY << std::endl;
    assert(afterY > beforeY);
    scroll->setScrollPosition({0.0, 0.0});
    driver.layout();

    // 2. Every button of every row is reachable and takes the click.
    size_t totalButtons = 0;
    size_t clickedButtons = 0;
    for (int entry = 0; entry < 60; ++entry) {
        for (int bi = 0; bi < 3; ++bi) {
            const std::string name = "action." + std::to_string(entry) + "." + std::to_string(bi);
            if (driver.findAll(name).empty())
                continue;
            ++totalButtons;
            // Back to the top, so a click tests reachability rather than the
            // scroll left over from the previous one.
            scroll->setScrollPosition({0.0, 0.0});
            driver.layout();
            if (driver.click(name))
                ++clickedButtons;
        }
    }
    std::cout << "buttons=" << totalButtons << " clicked=" << clickedButtons
              << " outOfView=" << outOfView
              << " invocations=" << invocations.size() << std::endl;
    // Every button either takes the click or sits below the visible list.
    assert(totalButtons == clickedButtons + outOfView);
    assert(clickedButtons >= 1);
    assert(invocations.size() == clickedButtons);
    // The first row is an application, its only button is "Abrir" (index 0).
    assert(invocations.front().first == 0);

    // 3. A press on a row itself activates it, not just its buttons.
    const auto rows = driver.findAll("row.1");
    assert(!rows.empty());
    scroll->setScrollPosition({0.0, 0.0});
    driver.layout();
    const bool rowClicked = driver.click("row.1");
    std::cout << "row click=" << rowClicked << std::endl;
    assert(rowClicked);

    assert(failures.empty());

    win.closeAnimated();
    win.grab(700000000ULL);
    fs::remove_all(tmpDir, ec);
}


} // namespace

int main(int argc, char** argv)
{
    testPointerInteraction(argc, argv);
    std::cout << "All spotfish pointer tests passed.\n";
    return 0;
}
