#!/bin/bash
# Test croisé du classement : A = Linux (hôte, déclare « gagné » à l'image 900), B = Windows sous Wine
# (invité, déclare « perdu »), mode match du lobby → « [x2-match] x1 0 win » chez A, « loss » chez B.
T=/home/deck/Downloads/typex-build/win-net/test; O=$T/croise; mkdir -p $O; rm -f $O/*
P=/home/deck/Downloads/typex-build/main-build/src-main/build2/x2-player
G="/home/deck/Downloads/Rom parrot/Gouketsuji Ichizoku - Matsuri Senzo Kuyou (1.0.1)(2011-12-01)[Taito NESiCAxLive][TP]"
GW='Z:\home\deck\Downloads\Rom parrot\Gouketsuji Ichizoku - Matsuri Senzo Kuyou (1.0.1)(2011-12-01)[Taito NESiCAxLive][TP]'
OW="Z:${O//\//\\}"
cd "$G" && env LD_LIBRARY_PATH=$HOME/Applications/HSF2/lib SDL_AUDIO_DRIVER=dummy X2_NOPRESENT=1 X2NET_MODE=host X2NET_PORT=7100 X2NET_PEER=127.0.0.1:7101 \
  X2NET_NAME=Linux X2NET_MATCH=x1 X2RANK_SERVER=14:300 X2RANK_TEST=900:1 X2_SHOT=1500 X2_SHOT_PATH=$O/A.png X2_SHOT_EXIT=1 \
  LD_PRELOAD=$HOME/.local/share/typex2-llvm/x2-utf8fix.so timeout 300 $P "$G" --game-lib ~/.local/share/io.github.typex2-recomp.launcher/work/games/goketsuji/lib/game.so > $O/A.log 2>&1 &
cd $T/bin
timeout 300 flatpak run --env=X2NET_MODE=join --env=X2NET_PORT=7101 --env=X2NET_PEER=127.0.0.1:7100 --env=X2NET_NAME=Windows \
  --env=X2NET_MATCH=x1 --env=X2RANK_SERVER=7:120 --env=X2RANK_TEST=900:2 --env=X2_SHOT=1500 --env=X2_SHOT_PATH="$OW\\B.png" --env=X2_SHOT_EXIT=1 \
  --command=wine org.winehq.Wine x2-player.exe "$GW" --game-lib 'Z:\home\deck\Downloads\typex-build\win-net\test\game.dll' > $O/B.log 2>&1
wait
echo "== Linux"; grep -a 'x2-match\|x2-rang\|x2-net\] connect' $O/A.log; echo "== Windows"; grep -a 'x2-match\|x2-rang\|x2-net\] connect' $O/B.log
