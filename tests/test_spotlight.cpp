// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "base/application_registry.h"
#include "base/desktop_entry.h"
#include "calculator.h"
#include "search_engine.h"
#include "spotlight_window.h"
#include "ui/application.h"
#include "ui/theme.h"

namespace fs = std::filesystem;

namespace {

void checkNear(double a, double b, double eps = 1e-6)
{
    if (std::abs(a - b) > eps) {
        std::cerr << "Assertion failed: " << a << " != " << b << "\n";
        std::abort();
    }
}

void testCalculator()
{
    // Basic arithmetic and precedence
    {
        auto r = spotlight::evaluateExpression("2 + 3 * 4");
        assert(r.has_value());
        assert(r->formatted == "14");
    }
    {
        auto r = spotlight::evaluateExpression("(12 + 8) / 4");
        assert(r.has_value());
        assert(r->formatted == "5");
    }
    // Unicode operators & comma decimals
    {
        auto r = spotlight::evaluateExpression("3,5 × 2 + 1");
        assert(r.has_value());
        assert(r->formatted == "8");
    }
    {
        auto r = spotlight::evaluateExpression("10 ÷ 4");
        assert(r.has_value());
        assert(r->formatted == "2.5");
    }
    // Percentages
    {
        auto r = spotlight::evaluateExpression("15% de 200");
        assert(r.has_value());
        assert(r->formatted == "30");
    }
    {
        auto r = spotlight::evaluateExpression("200 + 15%");
        assert(r.has_value());
        assert(r->formatted == "230");
    }
    {
        auto r = spotlight::evaluateExpression("200 - 10%");
        assert(r.has_value());
        assert(r->formatted == "180");
    }
    // Functions, exponents, implicit multiplication, constants
    {
        auto r = spotlight::evaluateExpression("2^10");
        assert(r.has_value());
        assert(r->formatted == "1024");
    }
    {
        auto r = spotlight::evaluateExpression("sqrt(144) + pow(2, 3)");
        assert(r.has_value());
        assert(r->formatted == "20");
    }
    {
        auto r = spotlight::evaluateExpression("2(3 + 4)");
        assert(r.has_value());
        assert(r->formatted == "14");
    }
    {
        auto r = spotlight::evaluateExpression("sin(pi / 2)");
        assert(r.has_value());
        assert(r->formatted == "1");
    }
    {
        auto r = spotlight::evaluateExpression("0xFF + 1");
        assert(r.has_value());
        assert(r->formatted == "256");
    }
    // Plain numbers and words should NOT trigger calculator unless '=' is prefixed
    assert(!spotlight::evaluateExpression("2026").has_value());
    assert(!spotlight::evaluateExpression("-42").has_value());
    assert(!spotlight::evaluateExpression("calculadora").has_value());
    assert(!spotlight::evaluateExpression("2 +").has_value());
    assert(!spotlight::evaluateExpression("1 / 0").has_value());

    auto eq = spotlight::evaluateExpression("= 42");
    assert(eq.has_value());
    assert(eq->formatted == "42");
}

std::shared_ptr<const cutefish::base::DesktopEntry> makeEntry(
    std::string id, std::string name, std::string genericName, std::string icon)
{
    auto e = std::make_shared<cutefish::base::DesktopEntry>();
    e->id = std::move(id);
    e->type = "Application";
    e->name = std::move(name);
    e->genericName = std::move(genericName);
    e->icon = std::move(icon);
    e->exec = e->id;
    return e;
}

void testAppAndFileSearch()
{
    std::vector<std::shared_ptr<const cutefish::base::DesktopEntry>> entries = {
        makeEntry("cutefish-calculator.desktop", "Calculadora", "Calculator", "accessories-calculator"),
        makeEntry("cutefish-music.desktop", "Música", "Audio Player", "multimedia-audio-player"),
        makeEntry("cutefish-files.desktop", "Archivos", "File Manager", "system-file-manager"),
    };

    // Accent-insensitive matching
    auto musicApps = spotlight::searchApplications(entries, "musica");
    assert(musicApps.size() == 1);
    assert(musicApps[0].name == "Música");

    auto calcApps = spotlight::searchApplications(entries, "calc");
    assert(calcApps.size() == 1);
    assert(calcApps[0].name == "Calculadora");

    // Temp directory tree for file indexing & search
    fs::path tmpRoot = fs::temp_directory_path() / "cutefish_spotlight_test_tree";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    fs::create_directories(tmpRoot / "Documentos");
    fs::create_directories(tmpRoot / ".git");

    {
        std::ofstream f1(tmpRoot / "Documentos" / "calculo_presupuesto.txt");
        f1 << "test";
        std::ofstream f2(tmpRoot / "calc_notas.md");
        f2 << "notes";
        std::ofstream f3(tmpRoot / ".git" / "calc_ignored");
        f3 << "ignored";
    }

    auto indexed = spotlight::indexDirectoryRoots({tmpRoot.string()}, tmpRoot.string(), 4, 1000);
    auto files = spotlight::searchIndexedFiles(indexed, "calc", 10, false);
    assert(files.size() == 2);
    // Shallow file `calc_notas.md` should outrank deeper `calculo_presupuesto.txt`
    assert(files[0].name == "calc_notas.md");
    assert(files[1].name == "calculo_presupuesto.txt");

    fs::remove_all(tmpRoot, ec);
}

void testHeadlessSpotlightWindow(int argc, char** argv)
{
    cutefish::ui::Application app(argc, argv, cutefish::ui::Application::Platform::Headless);
    cutefish::ui::Theme::setCurrent(cutefish::ui::Theme::dark());

    // Prepare isolated desktop entry directory + file tree
    fs::path tmpDir = fs::temp_directory_path() / "cutefish_spotlight_ui_test";
    std::error_code ec;
    fs::remove_all(tmpDir, ec);
    fs::create_directories(tmpDir / "apps");
    fs::create_directories(tmpDir / "files" / "Documentos");
    fs::create_directories(tmpDir / "files" / "NotasProyecto");
    {
        std::ofstream d1(tmpDir / "apps" / "cutefish-calculator.desktop");
        d1 << "[Desktop Entry]\n"
           << "Type=Application\n"
           << "Name=Calculadora\n"
           << "GenericName=Scientific Calculator\n"
           << "Icon=cutefish-calculator\n"
           << "Exec=true\n";

        std::ofstream d2(tmpDir / "apps" / "cutefish-text-editor.desktop");
        d2 << "[Desktop Entry]\n"
           << "Type=Application\n"
           << "Name=Editor de notas\n"
           << "GenericName=Plain Text Editor\n"
           << "Icon=accessories-text-editor\n"
           << "Exec=true\n";

        std::ofstream f1(tmpDir / "files" / "Documentos" / "notas_reunion.txt");
        f1 << "reunion";
        std::ofstream f2(tmpDir / "files" / "notas_rapidas.md");
        f2 << "rapidas";
    }
    auto registry = cutefish::base::ApplicationRegistry::create(app.loop(), {(tmpDir / "apps").string()});
    cutefish::base::ApplicationRegistry::setInstance(app.loop(), std::move(registry));

    spotlight::SearchEngine engine(app.loop(), {(tmpDir / "files").string()});

    // Pump loop briefly so ApplicationRegistry and background file index finish
    app.loop().startTimer(std::chrono::milliseconds(100), false, [&app] { app.loop().quit(0); });
    app.loop().run();

    spotlight::SpotlightWindow win(engine, false);
    win.setScreenSize({1920, 1080});
    win.openAnimated();

    // Collapsed bar size before typing
    assert(win.size().width == spotlight::SpotlightWindow::kWindowWidth);
    checkNear(win.size().height, spotlight::SpotlightWindow::kSearchBarHeight);

    // Grab frame during open animation and after completion
    auto imgMid = win.grab(100000000ULL);
    assert(!imgMid.isNull());
    auto imgOpen = win.grab(400000000ULL);
    assert(!imgOpen.isNull());

    // Pure math expression: shows inline calculation without expanding downward
    win.setQuery("25 * 4 + 10");
    assert(win.calculation().has_value());
    assert(win.calculation()->formatted == "110");
    assert(win.results().empty());
    checkNear(win.size().height, spotlight::SpotlightWindow::kSearchBarHeight);
    auto imgCalc = win.grab(450000000ULL);
    assert(!imgCalc.isNull());

    // Combined App + Separator + File search query
    win.setQuery("notas");
    assert(win.results().apps.size() == 1);
    assert(win.results().files.size() == 3); // NotasProyecto folder + 2 files
    assert(win.size().height > spotlight::SpotlightWindow::kSearchBarHeight);

    // Selection starts on first app (index 1, after section header 0),
    // and moving down skips the "Archivos" separator header cleanly.
    int firstAppIdx = win.selectedIndex();
    assert(firstAppIdx == 1);
    win.moveSelection(1);
    assert(win.selectedIndex() == 3); // index 2 is "Archivos" section header
    win.moveSelection(-1);
    assert(win.selectedIndex() == firstAppIdx);

    auto imgDarkResults = win.grab(500000000ULL);
    assert(!imgDarkResults.isNull());

    // Also render in Light theme
    cutefish::ui::Theme::setCurrent(cutefish::ui::Theme::light());
    auto imgLightResults = win.grab(520000000ULL);
    assert(!imgLightResults.isNull());

    if (const char* dumpDir = std::getenv("SPOTLIGHT_TEST_SCREENSHOT_DIR")) {
        fs::create_directories(dumpDir);
        imgCalc.savePng((fs::path(dumpDir) / "calc_dark.png").string());
        imgDarkResults.savePng((fs::path(dumpDir) / "results_dark.png").string());
        imgLightResults.savePng((fs::path(dumpDir) / "results_light.png").string());
    }

    // Close animation invokes onDismissed
    bool dismissed = false;
    win.onDismissed = [&] {
        dismissed = true;
        app.loop().quit(0);
    };
    win.closeAnimated();
    assert(win.isClosing());
    win.grab(600000000ULL);
    win.grab(900000000ULL);
    assert(dismissed);

    fs::remove_all(tmpDir, ec);
}

} // namespace

int main(int argc, char** argv)
{
    testCalculator();
    testAppAndFileSearch();
    testHeadlessSpotlightWindow(argc, argv);
    std::cout << "All cutefish-spotlight tests passed.\n";
    return 0;
}
