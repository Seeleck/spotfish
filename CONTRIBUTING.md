# Contributing to SpotFish

Thanks for taking the time to help. Bug reports, translations and patches are
all welcome.

## Reporting a bug

Please include:

- Cutefish OS version and your session type (`$XDG_SESSION_TYPE`)
- Whether the glass renders (that needs the compositor, so headless runs cannot
  reproduce it)
- What you did, what you expected, and what happened
- Any output from the terminal when you run `spotfish` directly

## Building and testing

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
cd build && ctest --output-on-failure
```

There are two test binaries:

- `cutefish_spotlight_tests` — headless behaviour: search, files, calculator,
  bounded result lists.
- `spotfish_pointer_tests` — drives the window with the toolkit's test driver:
  clicking result buttons and scrolling the list.

Both must pass before a pull request is merged. New behaviour should come with
a test when it can run headless.

## Translations

Interface strings are marked with `TR(...)` in `src/spotlight_window.cpp`.

1. Create your catalogue:

   ```bash
   msginit --no-translator -i po/spotlight.pot -o po/xx_XX.po
   ```

2. Translate the `msgstr` entries. Keep `Search…`, `Open`, etc. natural; do not
   translate the `%d` placeholder in `Show %d more…`.

3. Check it compiles:

   ```bash
   msgfmt --check -o /dev/null po/xx_XX.po
   ```

4. Add the file to `PO_FILES` in `CMakeLists.txt` (or it is picked up
   automatically by `install.sh`) and mention the language in the README.

If you change a user-visible string, update `po/spotlight.pot` and every
`po/*.po` that already has a translation for it.

## Code

- C++20, four-space indentation, `cutefish::ui` toolkit widgets.
- Keep the window on the toolkit's own painting: the glass and the window body
  are the compositor's, the card paints no background of its own.
- Do not call `setlocale(LC_ALL, "")` without pinning `LC_NUMERIC` to `C`; the
  SVG rasteriser depends on it (see `src/translator.h`).
- Prefer small, focused commits with a short imperative subject line.

## License

By contributing you agree your work is released under the project's
BSD-3-Clause licence.
