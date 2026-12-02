#!/usr/bin/env python3
"""Win+Espacio (Super+Espacio) abre SpotFish, no la lista de Cutefish.

El compositor se queda con la tecla Super y la usa para su propia lista de
aplicaciones. SpotFish resuelve eso solo: mientras su ventana está arriba,
desactiva los aceleradores del compositor (preventProcessingAccelerators) y
captura Super+Espacio; al ocultarse se los devuelve.

Lo único que hace este servicio es arrancar SpotFish en modo demonio al
iniciar sesión, para que el atajo esté vivo desde el primer momento sin tener
que abrir el lanzador a mano. Escuchar por D-Bus no hace falta: el propio
SpotFish se queda con org.cutefish.Spotlight.

Solo necesita las bindings D-Bus de Python y PyGObject, ambas presentes en
Cutefish OS. Se arranca desde autostart:

    ~/.config/autostart/spotfish-shortcut.desktop
"""

import os
import subprocess
import sys

SPOTFISH_BIN = os.path.expanduser("~/.local/bin/spotfish")

# Si el binario no está donde se instaló, probar el PATH.
if not os.path.exists(SPOTFISH_BIN):
    SPOTFISH_BIN = "spotfish"


def main() -> int:
    # --daemon deja el proceso vivo esperando el atajo; 0 si ya había uno.
    return subprocess.call(
        [SPOTFISH_BIN, "--daemon"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )


if __name__ == "__main__":
    sys.exit(main())