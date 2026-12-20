#!/bin/bash
# hng-run.sh <dossier du build> <exe> : lance une recomp Hyper Neo-Geo 64 (Windows, via Wine GE-Proton) pour le launcher.
# Jeu en ligne : réglages « Jeu en ligne » ou lobby (X2NET_MODE=host|join, X2NET_PEER, X2NET_PORT, X2NET_DELAY)
# traduits en --netplay-host / --netplay-join / --netplay-delay (rollback intégré à la recomp, UDP direct).
dir="$1"; exe="$2"
R="$HOME/Downloads/konami-natif/runners/GE-Proton11-17-x86_64"
export WINEPREFIX="$HOME/.local/share/hng64-prefix" WINEDEBUG=-all
unset LD_PRELOAD LD_LIBRARY_PATH APPDIR APPIMAGE GTK_PATH GTK_DATA_PREFIX GDK_PIXBUF_MODULE_FILE GIO_EXTRA_MODULES PYTHONHOME PYTHONPATH PERLLIB QT_PLUGIN_PATH
# Manettes : sans Steam Input, Wine ne voit pas la manette du Deck en HID brut ; avec son backend SDL (registre winebus)
# elle apparaît comme manette XInput. Réglage fait une fois par préfixe.
if [ ! -f "$WINEPREFIX/.sdl-manettes" ]; then
  "$R/bin/wine" reg add 'HKLM\System\CurrentControlSet\Services\winebus' /v 'Enable SDL' /t REG_DWORD /d 1 /f >/dev/null 2>&1
  "$R/bin/wine" reg add 'HKLM\System\CurrentControlSet\Services\winebus' /v DisableHidraw /t REG_DWORD /d 1 /f >/dev/null 2>&1
  "$R/bin/wineserver" -k 2>/dev/null; sleep 2; touch "$WINEPREFIX/.sdl-manettes"
fi
args=()
port="${X2NET_PORT:-7600}"
case "$X2NET_MODE" in
  host) args+=(--netplay-host "$port") ;;
  join) peer="$X2NET_PEER"; [[ "$peer" == *:* ]] || peer="$peer:$port"; args+=(--netplay-join "$peer") ;;
esac
if [ "$X2NET_MODE" = host ] || [ "$X2NET_MODE" = join ]; then
  [ -n "$X2NET_DELAY" ] && args+=(--netplay-delay "$(( X2NET_DELAY > 8 ? 8 : X2NET_DELAY ))")
fi
# Effets vidéo du launcher (X2VID_*) -> réglages des recomp (--set, pour cette partie seulement) :
# screen_filter 0 net / 1 lissé / 2 scanlines ; picture_shape 0 arcade 4:3 / 1 étiré / 2 4:3 pixels entiers / 3 grand écran.
# (écran bombé, masque, halo : pas dans ces recomp)
if [ "${X2VID_SCAN:-0}" -gt 0 ]; then args+=(--set screen_filter=2)
elif [ "${X2VID_SHARP:-0}" -gt 0 ]; then args+=(--set screen_filter=0); fi
case "$X2VID_ASPECT" in 1) args+=(--set picture_shape=0);; 2) args+=(--set picture_shape=3);; 3) args+=(--set picture_shape=1);;
  *) [ "$X2VID_SCALE" = 1 ] && args+=(--set picture_shape=2);; esac
# « Arrêter » dans le launcher tue ce script : un veilleur ferme alors les programmes Wine restés ouverts
setsid bash -c 'while kill -0 $1 2>/dev/null; do read -t 2 <> <(:); done; WINEPREFIX="$2" "$3" -k' veilleur $$ "$WINEPREFIX" "$R/bin/wineserver" </dev/null >/dev/null 2>&1 &
cd "$dir" && exec "$R/bin/wine" "$exe" "${args[@]}"
