# SpotFish

Lanzador nativo estilo Spotlight para **Cutefish OS**: busca aplicaciones y
archivos, hace cálculos en línea y abre lo que sea sin soltar el teclado. Usa
el mismo material de cristal que el dock de Cutefish, así que parece parte del
escritorio y no otra ventana.

![SpotFish](docs/screenshot.png)

## Características

- **Un solo campo para todo** — primero aplicaciones, después archivos, con un
  separador fino entre ambas secciones.
- **Calculadora en línea** — escribe `12*3+1` y el resultado sale a la derecha
  en la misma línea. Enter lo copia.
- **Acciones por resultado** — `Abrir` para aplicaciones; `Abrir` y
  `Abrir ubicación` para archivos, con botones que responden al ratón y al
  teclado.
- **Tres y luego más** — cada sección muestra tres resultados y un enlace
  `Ver N más…`, para que la ventana no crezca sin control.
- **Cristal del dock** — usa el mismo material y el mismo tinte que el dock
  (leídos de `shell.conf`), un único borde iluminado y el mismo desenfoque.
- **Animado** — aparece y desaparece con fundido y escala, y se estira con
  suavidad al crecer o encogerse.
- **Traducido** — inglés, español, francés, alemán, italiano, portugués, ruso y
  chino (simplificado y tradicional).

## Requisitos

- Cutefish OS (o un sistema con el toolkit de Cutefish)
- Paquetes de desarrollo `cutefish-toolkit`, `cutefish-toolkit-base` y
  `cutefish-files`
- CMake ≥ 3.22, un compilador C++20 y `msgfmt` (de `gettext`) para las
  traducciones

## Compilar

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
cd build && ctest --output-on-failure
```

## Instalar (usuario, sin root)

```bash
./install.sh
```

Compila e instala en `~/.local`:

- `~/.local/bin/spotfish` — el lanzador
- `~/.local/bin/spotfish-toggle` — abrir/cerrar por D-Bus
- `~/.local/share/applications/spotfish.desktop` — entrada del lanzador
- `~/.local/share/icons/hicolor/scalable/apps/spotfish.svg` — el icono
- `~/.local/share/locale/<idioma>/LC_MESSAGES/spotlight.mo` — traducciones
- `~/.config/autostart/spotfish-daemon.desktop` — arranca el demonio al entrar

## Instalar en el sistema (root)

```bash
cmake --install build --prefix /usr
```

## Uso

```bash
spotfish --toggle     # abrir o cerrar
spotfish --show       # abrir
spotfish --hide       # cerrar
spotfish --daemon     # quedarse residente esperando llamadas D-Bus
```

Dentro de la ventana:

| Tecla | Acción |
| --- | --- |
| Escribir | Filtra aplicaciones y archivos; evalúa matemáticas |
| `↓` / `↑`, `Tab` / `Shift+Tab` | Mover la selección |
| `PageDown` / `PageUp` | Saltar cinco filas |
| `Enter` | Abrir la selección |
| `Esc` | Cerrar |
| `Ctrl+C` | Copiar el resultado de la calculadora |

## El atajo Win+Espacio

En Wayland una aplicación no puede capturar una tecla global con su ventana
cerrada: solo el compositor puede. Cutefish tiene `Super+Espacio` asignado a su
propia lista de aplicaciones, y su servicio de atajos solo acepta sus acciones
predefinidas, así que SpotFish no puede registrar una acción propia.

El lanzador hace dos cosas:

1. **Mientras está abierto**, le quita la tecla al compositor
   (`removeAccelerator` sobre `toggle-app-list`) para que `Super+Espacio` lo
   cierre, y la devuelve al ocultarse.
2. **Mientras está cerrado**, un ayudante opcional puede quedarse con la tecla:
   `spotfish-setup-shortcut` instala y arranca un pequeño demonio que escucha
   el teclado y llama a SpotFish por D-Bus.

```bash
spotfish-setup-shortcut
```

Ese ayudante lee `/dev/input/event*`, así que tu usuario debe estar en el grupo
`input` una vez:

```bash
sudo usermod -aG input "$USER"
```

y después cerrar y volver a iniciar sesión. Sin ese permiso el ayudante termina
y el atajo no se dispara; SpotFish funciona igual.

## Traducciones

Las cadenas están en `po/spotlight.pot`; cada idioma es un `po/<IDIOMA>.po` y
`msgfmt` los convierte en `.mo` al compilar (CMake) o al instalar
(`install.sh`). El idioma sigue las variables `LANG` / `LC_MESSAGES`.

Para añadir uno:

```bash
msginit --no-translator -i po/spotlight.pot -o po/xx_XX.po
# edita po/xx_XX.po
msgfmt --check -o /dev/null po/xx_XX.po
```

Después añádelo a `PO_FILES` en `CMakeLists.txt`, o deja que `install.sh` lo
recoja (lee todos los `po/*.po`).

## Estructura

```
src/        lanzador: ventana, buscador, calculadora, traducciones
tests/      pruebas sin pantalla, incluidos clics y desplazamiento
tools/      herramienta de vista previa y el ayudante de inicio
data/       entradas .desktop y el icono de la aplicación
po/         catálogos gettext
docs/       captura usada en este README
```

## Notas

- El rasterizador de SVG necesita la locale numérica C: `Translator::init()`
  fija `LC_NUMERIC=C` tras `setlocale(LC_ALL, "")`; si no, todos los iconos SVG
  salen en blanco en idiomas con coma decimal.
- El borde del cristal lo pone solo el material: la ventana nombra su cuerpo con
  `setBodyShape`, lo que impide que el compositor dibuje además su contorno.

## Licencia

BSD-3-Clause. Ver [LICENSE](LICENSE).
