# usage : match.sh [match]  — deux instances de Goketsuji, déclarations 900:1 / 900:2
S=/tmp/claude-1000/s/418787803116/scratchpad; T=$S/rang; rm -f $T/*.png
echo "goketsuji 14 300 42 17" > $T/rang-hote.txt; echo "goketsuji 7 120 12 9" > $T/rang-invite.txt
G="/home/deck/Downloads/Rom parrot/Gouketsuji Ichizoku - Matsuri Senzo Kuyou (1.0.1)(2011-12-01)[Taito NESiCAxLive][TP]"
LIB=$HOME/.local/share/io.github.typex2-recomp.launcher/work/games/goketsuji/lib/game.so
PLAYER=~/Downloads/typex-build/main-build/src-main/build2/x2-player
SO=${SO:-$HOME/.local/share/typex2-llvm/x2-utf8fix.so}
M=$1
run() { cd "$G" && env LD_LIBRARY_PATH=$HOME/Applications/HSF2/lib SDL_AUDIO_DRIVER=dummy LD_PRELOAD=$SO \
  X2NET_MODE=$1 X2NET_PORT=$2 X2NET_PEER=127.0.0.1:$3 X2NET_NAME="$4" X2RANK_FILE=$T/rang-$5.txt X2RANK_TEST=$6 \
  ${M:+X2NET_MATCH=$M X2RANK_SERVER=$7 X2NET_AVATAR=$T/$8.rgba X2NET_OP_AVATAR=$T/$9.rgba} \
  timeout 32 $PLAYER "$G" --game-lib $LIB > $T/$5.log 2>&1; }
run host 7301 7302 "Nico" hote 900:1 14:300 nico ryuji &
sleep 1
run join 7302 7301 "Ryuji" invite 900:2 7:120 ryuji nico &
sleep 7; spectacle -b -n -o $T/ecran1.png; sleep 9; spectacle -b -n -o $T/ecran2.png; sleep 3; spectacle -b -n -o $T/ecran3.png
wait
echo "--- hote"; grep -a 'x2-match\|x2-rang' $T/hote.log; echo "--- invite"; grep -a 'x2-match\|x2-rang' $T/invite.log; echo "--- rangs"; cat $T/rang-hote.txt $T/rang-invite.txt
