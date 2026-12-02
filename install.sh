#!/bin/bash
# Instala SpotFish en ~/.local: el lanzador, su .desktop, traducciones,
# el hotkey Win+Espacio y los scripts de configuración.
#
# Funciona sin permisos de administrador, excepto para agregar al usuario al
# grupo 'input' (necesario para que el hotkey global funcione).

set -e

cd "$(dirname "$0")"

BIN="$HOME/.local/bin"
APPS="$HOME/.local/share/applications"
AUTOSTART="$HOME/.config/autostart"
LOCALE="$HOME/.local/share/locale"

mkdir -p "$BIN" "$APPS" "$AUTOSTART" "$LOCALE"

echo "Compilando SpotFish..."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build -j"$(nproc)"

echo "Compilando hotkey global (Win+Space)..."
if ! gcc -o "$BIN/spotfish-hotkey" src/hotkey.c 2>/dev/null; then
    echo "  aviso: no se pudo compilar el hotkey; el atajo global no estará disponible"
fi

echo "Instalando binarios en $BIN"
install -m 755 build/spotfish "$BIN/spotfish"
install -m 755 build/cutefish-spotfish "$BIN/cutefish-spotfish" 2>/dev/null || true
install -m 755 tools/spotfish-shortcut.py "$BIN/spotfish-shortcut.py"



# Script de toggle vía D-Bus
cat > "$BIN/spotfish-toggle" <<'TOGGLE_EOF'
#!/bin/sh
dbus-send --session --dest=org.cutefish.Spotlight /Spotlight org.cutefish.Spotlight.Toggle >/dev/null 2>&1
TOGGLE_EOF
chmod +x "$BIN/spotfish-toggle"

# Script de setup del atajo Win+Space
cat > "$BIN/spotfish-setup-shortcut" <<'SETUP_EOF'
#!/bin/sh
echo "=== Configurando Win+Space para SpotFish ==="
echo ""
BIN="$HOME/.local/bin"
AUTOSTART="$HOME/.config/autostart"

echo "1. Quitando binding de Win+Space del compositor..."
timeout 5 dbus-send --session --dest=org.cutefish.Shortcuts1 /org/cutefish/Shortcuts1 org.cutefish.Shortcuts1.removeAccelerator string:"toggle-app-list" uint32:32 uint32:8 2>/dev/null
echo "   Hecho."
echo ""
echo "2. Iniciando hotkey daemon..."
pkill -x spotfish-hotkey 2>/dev/null
nohup "$BIN/spotfish-hotkey" >/tmp/spotfish-hotkey.log 2>&1 &
sleep 1
if pgrep -x spotfish-hotkey > /dev/null; then
    echo "   Hotkey daemon iniciado (PID $(pgrep -x spotfish-hotkey))"
else
    echo "   ERROR: No se pudo iniciar. Ver /tmp/spotfish-hotkey.log"
    echo "   Necesitas estar en el grupo 'input':"
    echo "     sudo usermod -aG input \$USER"
fi
echo ""
echo "3. Configurando autostart..."
mkdir -p "$AUTOSTART"
cat > "$AUTOSTART/spotfish-hotkey.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=SpotFish Hotkey
Comment=Escucha Win+Space para abrir SpotFish
Exec=$BIN/spotfish-hotkey
Terminal=false
Hidden=false
NoDisplay=false
X-GNOME-Autostart-enabled=true
Categories=Utility;System;
EOF
echo "   Autostart: $AUTOSTART/spotfish-hotkey.desktop"
echo ""
echo "=== ¡Listo! Win+Space ahora abre SpotFish. ==="
echo ""
echo "Si el hotkey no funciona, ejecuta una vez (requiere sudo):"
echo "  sudo usermod -aG input \$USER"
echo "Y cierra sesión / vuelve a entrar."
SETUP_EOF
chmod +x "$BIN/spotfish-setup-shortcut"

# Instalar traducciones (i18n): todos los idiomas de po/*.po
echo ""
echo "Instalando traducciones..."
for po in po/*.po; do
    lang=$(basename "$po" .po)
    mkdir -p "$LOCALE/$lang/LC_MESSAGES"
    if command -v msgfmt >/dev/null 2>&1; then
        msgfmt -o "$LOCALE/$lang/LC_MESSAGES/spotlight.mo" "$po" 2>/dev/null || continue
        echo "   $lang instalado"
    elif [ -f "po/locale/$lang/LC_MESSAGES/spotlight.mo" ]; then
        install -m 644 "po/locale/$lang/LC_MESSAGES/spotlight.mo" "$LOCALE/$lang/LC_MESSAGES/"
        echo "   $lang instalado (precompilado)"
    fi
done

# El .desktop de SpotFish
sed "s|^Exec=spotfish |Exec=$BIN/spotfish |" data/spotfish.desktop > "$APPS/spotfish.desktop"

# Icono de la aplicación (lupa de cristal)
ICONSDIR="$HOME/.local/share/icons/hicolor/scalable/apps"
mkdir -p "$ICONSDIR"
install -m 644 data/icons/spotfish.svg "$ICONSDIR/spotfish.svg"
gtk-update-icon-cache -f -t "$HOME/.local/share/icons/hicolor" >/dev/null 2>&1 || true

# El .desktop del daemon de autostart
cat > "$AUTOSTART/spotfish-daemon.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=SpotFish Daemon
Comment=SpotFish launcher daemon
Exec=$BIN/spotfish --daemon
Terminal=false
Hidden=false
NoDisplay=false
X-GNOME-Autostart-enabled=true
Categories=Utility;System;
EOF

echo
echo "=============================================="
echo "  SpotFish instalado en ~/.local"
echo "=============================================="
echo ""
echo "Para usarlo ahora, sin reiniciar la sesión:"
echo "  $BIN/spotfish --daemon &"
echo "  $BIN/spotfish-toggle        # Abrir/cerrar SpotFish"
echo ""
echo "Para configurar Win+Space como atajo global:"
echo "  $BIN/spotfish-setup-shortcut"
echo ""
echo "Idiomas soportados: inglés, francés, español"
echo "  (el idioma se detecta automáticamente de LANG/LC_MESSAGES)"
echo ""
echo "Abre el lanzador con Win+Espacio o ejecutando: $BIN/spotfish"
