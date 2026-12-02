// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

// Shows the launcher already filled with results, so the expanded state can
// be screenshotted and measured without typing into it.

#include <chrono>
#include <cstdlib>
#include <string>

#include "search_engine.h"
#include "spotlight_window.h"
#include "ui/application.h"
#include "ui/theme.h"

int main(int argc, char** argv)
{
    cutefish::ui::Application app(argc, argv);
    app.setApplicationId("cutefish-spotlight-preview");

    const std::string query = argc > 1 ? argv[1] : "notas";

    spotlight::SearchEngine engine(app.loop(), {});
    spotlight::SpotlightWindow win(engine, false);
    win.suppressActions = true;
    // Una pantalla de 1920x1080 da escala 1: la ventana se ve a tamano real,
    // sin que el compositor la escale.
    win.setScreenSize({1920, 1080});
    win.setScale(1.0);
    win.openAnimated();
    win.setQuery(argc > 2 ? argv[2] : "");

    // Long enough to screenshot the settled, expanded window.
    app.loop().startTimer(std::chrono::seconds(60), false, [&app] { app.quit(0); });
    return app.run();
}
