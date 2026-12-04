#!/bin/bash
# memwatch.sh <id> <dossier du jeu> <sortie> <images des captures a,b,c> <X2_INPUT> [images des instantanés a,b,c]
# Variables : SO (correctif), TMO (secondes), WATCH (X2FIX_MEMWATCH), AUTOTEST=1 (X2RANK_AUTOTEST)
# Lance le jeu sans fenêtre avec une entrée scriptée ; captures <sortie>/shot-<image>.png ;
# instantanés de la mémoire du jeu (X2FIX_MEMDUMP) dans <sortie>/mem-<image>.bin.
B=$HOME/Downloads/typex-build/main-build; id=$1; dir=$2; out=$3; shots=$4; input=$5; every=$6
mkdir -p "$out"; rm -f "$out"/shot-*.png "$out"/mem-*.bin
LIB=$HOME/.local/share/io.github.typex2-recomp.launcher/work/games/$id/lib/game.so
cd "$dir" && env LD_LIBRARY_PATH=$HOME/Applications/HSF2/lib SDL_AUDIO_DRIVER=dummy X2_NOPRESENT=1 \
  X2_SHOT="$shots" X2_SHOT_PATH="$out/shot.png" X2_SHOT_EXIT=1 X2_INPUT="$input" \
  ${every:+X2FIX_MEMDUMP="$out" X2FIX_MEMDUMP_AT=$every} ${WATCH:+X2FIX_MEMWATCH=$WATCH} ${AUTOTEST:+X2RANK_AUTOTEST=1} \
  LD_PRELOAD=${SO:-$HOME/.local/share/typex2-llvm/x2-utf8fix.so} timeout ${TMO:-300} \
  "$B/src-main/build2/x2-player" "$dir" --game-lib "$LIB" -v > "$out/jeu.log" 2>&1
echo "rc=$?"; ls "$out" | head -100 | tr '\n' ' '; echo
