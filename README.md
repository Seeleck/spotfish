# SpotFish

A native Spotlight-style launcher for **Cutefish OS**: search applications and
files, do inline calculations, and open anything without leaving the keyboard.
It is drawn with the same glass material as the Cutefish dock, so it looks like
part of the desktop rather than another window.

![SpotFish](docs/screenshot.png)

## Features

- **One search box for everything** — applications first, then files, with a
  thin separator between the two sections.
- **Inline calculator** — type `12*3+1` and the result appears on the same
  line, right aligned. Press Enter to copy it.
- **Result actions** — `Open` for applications; `Open` and `Open location` for
  files, with the buttons working from the keyboard and the mouse.
- **Top three, then more** — each section shows three results and a
  `Show N more…` link, so the window never grows out of hand.
- **Dock glass** — the window uses the dock's own glass material and tint
  (read from `shell.conf`), a single lit edge, and the same blur.
- **Animated** — fades and scales in and out, and springs smoothly when it
  grows or shrinks.
- **Localised** — English, Spanish, French, German, Italian, Portuguese,
  Russian, Chinese (simplified and traditional).

## Requirements

- Cutefish OS (or a system with the Cutefish toolkit)
- `cutefish-toolkit`, `cutefish-toolkit-base`, `cutefish-files` development
  packages
- CMake ≥ 3.22, a C++20 compiler, and `msgfmt` (from `gettext`) to build the
  translations

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

Run the tests:

```bash
cd build && ctest --output-on-failure
```

## Install (user, no root)

```bash
./install.sh
```

It builds, then installs into `~/.local`:

- `~/.local/bin/spotfish` — the launcher
- `~/.local/bin/spotfish-toggle` — show/hide over D-Bus
- `~/.local/share/applications/spotfish.desktop` — the launcher entry
- `~/.local/share/icons/hicolor/scalable/apps/spotfish.svg` — the icon
- `~/.local/share/locale/<lang>/LC_MESSAGES/spotlight.mo` — translations
- `~/.config/autostart/spotfish-daemon.desktop` — starts the daemon at login

## Install (system, as root)

```bash
cmake --install build --prefix /usr
```

## Usage

```bash
spotfish --toggle     # show or hide
spotfish --show       # show
spotfish --hide       # hide
spotfish --daemon     # stay resident, waiting for D-Bus calls
```

Inside the window:

| Key | Action |
| --- | --- |
| Type | Filter applications and files; evaluate maths |
| `↓` / `↑`, `Tab` / `Shift+Tab` | Move the selection |
| `PageDown` / `PageUp` | Jump five rows |
| `Enter` | Open the selection |
| `Esc` | Close |
| `Ctrl+C` | Copy the calculator result |

## The Win+Space shortcut

On Wayland an application cannot take a global key while its window is closed:
only the compositor can. Cutefish binds `Super+Space` to its own application
list, and the shortcut service only accepts its built-in actions, so SpotFish
cannot register an arbitrary one there.

The launcher does two things about it:

1. **While it is open**, it takes the key away from the compositor
   (`removeAccelerator` on `toggle-app-list`) so `Super+Space` closes it again,
   and restores it when it hides.
2. **While it is closed**, an optional helper can hold the key:
   `spotfish-setup-shortcut` installs and starts a small daemon that listens on
   the keyboard device and calls SpotFish over D-Bus.

```bash
spotfish-setup-shortcut
```

That helper reads `/dev/input/event*`, so your user must be in the `input`
group once:

```bash
sudo usermod -aG input "$USER"
```

and then log out and back in. Without that permission the helper exits and the
shortcut simply does not fire; SpotFish itself works normally.

## Translations

The interface strings live in `po/spotlight.pot`; each language is a
`po/<LANG>.po` file and `msgfmt` turns them into `.mo` files at build time
(CMake) or install time (`install.sh`). The language follows the usual
`LANG` / `LC_MESSAGES` environment.

To add a language:

```bash
msginit --no-translator -i po/spotlight.pot -o po/xx_XX.po
# edit po/xx_XX.po
msgfmt --check -o /dev/null po/xx_XX.po
```

Then either add it to the `PO_FILES` list in `CMakeLists.txt` or let
`install.sh` pick it up automatically (it reads every `po/*.po`).

## Project layout

```
src/        the launcher: window, search engine, calculator, translations
tests/      headless tests, including pointer and scroll interaction
tools/      preview tool and the login helper
data/       .desktop entries and the application icon
po/         gettext catalogues
docs/       screenshot used by this README
```

## Notes

- The SVG icon rasteriser needs the C numeric locale; `Translator::init()`
  sets `LC_NUMERIC=C` after `setlocale(LC_ALL, "")`, otherwise every SVG icon
  is drawn blank under locales with a comma decimal separator.
- The glass edge comes from the material alone: the window names its body with
  `setBodyShape`, which stops the compositor from outlining it as well.

## License

BSD-3-Clause. See [LICENSE](LICENSE).
