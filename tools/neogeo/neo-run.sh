#!/bin/bash
# Lance un jeu Neo-Geo (neogecomp). Traduit les réglages « Jeu en ligne » du launcher Type X
# (X2NET_MODE=host|join, X2NET_PEER, X2NET_PORT, X2NET_DELAY, X2NET_NAME) en options du netcode rollback de neogecomp.
# --net-service off : connexion directe par adresse, aucun service externe (pas de Cloudflare).
id="$1"; D="$HOME/Applications/Neogecomp"
args=(--roms "$HOME/Emulation/roms/neogeo" --fullscreen)
port="${X2NET_PORT:-7200}"
case "$X2NET_MODE" in
  host) args+=(--host "$port" --net-service off --net-spectators) ;;
  join) peer="$X2NET_PEER"; [[ "$peer" == *:* ]] || peer="$peer:$port"
        args+=(--join "$peer" --net-service off) ;;
esac
if [ -n "$X2NET_MODE" ] && [ "$X2NET_MODE" != off ]; then
  [ -n "$X2NET_NAME" ] && args+=(--net-name "$X2NET_NAME")
  [ -n "$X2NET_DELAY" ] && args+=(--net-delay "$(( X2NET_DELAY > 8 ? 8 : X2NET_DELAY ))")
fi
# Effets vidéo du launcher (X2VID_*) -> shaders RetroArch de neogecomp et fond flou latéral
v() { echo "${!1:-$2}"; }
curve=$(v X2VID_CURVE 0); scan=$(v X2VID_SCAN 0); mask=$(v X2VID_MASK 0); bloom=$(v X2VID_BLOOM 0); side=$(v X2VID_SIDE 0)
# neogecomp prend l'index de l'option : shader 1 CRT Geom, 2 Lottes, 7 scanlines légères, 8 scanlines fortes
if   [ "$curve" -ge 20 ]; then sh=1
elif [ "$scan" -gt 0 ] && { [ "$mask" -gt 0 ] || [ "$bloom" -gt 0 ]; }; then sh=2
elif [ "$scan" -ge 60 ]; then sh=8
elif [ "$scan" -gt 0 ];  then sh=7
else sh=; fi
[ -n "$sh" ] && args+=(--features "shader=$sh")
[ "$side" -gt 0 ] && args+=(--features "side_art=3")        # Blurred game
[ "$X2VID_SCALE" = 1 ] && args+=(--features "scaling=0")     # Whole pixels
[ "$X2VID_ASPECT" = 1 ] && args+=(--features "aspect=0")     # as the cabinet (4:3)
cd "$D" && exec "$D/$id" "${args[@]}"
