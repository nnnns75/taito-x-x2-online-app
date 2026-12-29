#!/bin/bash
# outrun2.sh : lance OutRun 2 SP (recomp Windows, Wine GE-Proton) pour le launcher ; en ligne, les variables
# OR2_NET_* viennent du salon. Écrit dans Local/outrun2.sh par installer.sh.
dir="$(cd "$(dirname "$0")" && pwd)"
# Cherche Wine (GE-Proton de préférence) : définit R. WINE_DIR force un dossier.
R=
for d in "${WINE_DIR:-}" "$HOME"/.steam/root/compatibilitytools.d/GE-Proton*/files "$HOME"/.local/share/Steam/compatibilitytools.d/GE-Proton*/files \
         "$HOME"/Downloads/konami-natif/runners/GE-Proton*/files "$HOME"/Downloads/konami-natif/runners/GE-Proton* \
         "$HOME/.local/share/Steam/steamapps/common/Proton - Experimental/files"; do
  [ -n "$d" ] && [ -x "$d/bin/wine" ] && { R=$d; break; }
done
[ -n "$R" ] || { echo "Wine introuvable : installez GE-Proton (ProtonUp-Qt) ou indiquez WINE_DIR=/chemin."; exit 1; }
export WINEPREFIX="$HOME/.local/share/outrun2-prefix" WINEDEBUG=-all
unset LD_PRELOAD LD_LIBRARY_PATH APPDIR APPIMAGE GTK_PATH GTK_DATA_PREFIX GDK_PIXBUF_MODULE_FILE GIO_EXTRA_MODULES PYTHONHOME PYTHONPATH PERLLIB QT_PLUGIN_PATH
# Manettes : sans Steam Input, Wine ne voit la manette du Deck qu'avec le backend SDL de winebus (une fois par préfixe).
if [ ! -f "$WINEPREFIX/.sdl-manettes" ]; then
  "$R/bin/wine" reg add 'HKLM\System\CurrentControlSet\Services\winebus' /v 'Enable SDL' /t REG_DWORD /d 1 /f >/dev/null 2>&1
  "$R/bin/wine" reg add 'HKLM\System\CurrentControlSet\Services\winebus' /v DisableHidraw /t REG_DWORD /d 1 /f >/dev/null 2>&1
  "$R/bin/wineserver" -k 2>/dev/null; sleep 2; touch "$WINEPREFIX/.sdl-manettes"
fi
export LINDBERGH_ARB_GLSL=0 LINDBERGH_WINDOW=1280x800 LINDBERGH_REGION=1 LINDBERGH_COUNTRY=1 LINDBERGH_RAW_MOUSE=0 LINDBERGH_UNPACED=0
export LINDBERGH_NVRAM="Z:$(echo "$dir/nvram.bin" | tr / '\\')"
# « Arrêter » dans le launcher tue ce script : un veilleur ferme alors les programmes Wine restés ouverts
setsid bash -c 'while kill -0 $1 2>/dev/null; do read -t 2 <> <(:); done; WINEPREFIX="$2" "$3" -k' veilleur $$ "$WINEPREFIX" "$R/bin/wineserver" </dev/null >/dev/null 2>&1 &
cd "$dir/test/disk0/Jennifer" && exec "$R/bin/wine" "$dir/win64/or2.exe" Jennifer_VGA
