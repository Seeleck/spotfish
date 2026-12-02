#!/bin/bash
# SpotFish: el lanzador y el atajo Win+Espacio.
#
#   ./run.sh            abre/conmuta el lanzador
#   ./run.sh --daemon   lo deja corriendo y escucha el atajo
#
# El atajo lo sirve tools/spotfish-shortcut.py por D-Bus; ~/.config/autostart
# lo arranca al iniciar sesión. Sin él, Win+Espacio no llega al lanzador
# porque el compositor se queda con la tecla Super.

cd "$(dirname "$0")/build" || exit 1

if [[ "$1" == "--daemon" ]]; then
    exec ./spotfish --daemon
fi

exec ./spotfish "$@"