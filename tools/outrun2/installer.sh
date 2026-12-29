#!/bin/bash
# installer.sh <dossier de votre dump OutRun 2 SP SDX 1.003> : construit le jeu dans Local/ (Steam Deck / Linux).
set -e
[ -d "$1" ] || { echo "usage : $0 <dossier de votre dump du jeu>"; exit 1; }
dump=$(cd "$1" && pwd)
kit=$(cd "$(dirname "$0")" && pwd)
. "$kit/linux/wine-trouver.sh"
python3 -I "$kit/linux/installer.py" "$dump" "$kit"
echo "Compilation (quelques minutes)..."
export WINEPREFIX="$HOME/.local/share/outrun2-prefix" WINEDEBUG=-all
unset LD_PRELOAD
W() { echo "Z:$1" | tr / '\\'; }
export WINEPATH="$(W "$kit/Local/tools/mingw64/bin")"
cd "$kit/Local"
if ! "$R/bin/wine" "$kit/Local/tools/mingw64/bin/python.exe" -IB "$(W "$kit/src/build.py")" "$(W "$kit/Local/test/disk0/Jennifer/Jennifer_VGA")" > build.log 2>&1 || [ ! -f win64/or2.exe ]; then
  echo "La compilation a échoué : voir Local/build.log"; exit 1
fi
cp "$kit/linux/outrun2.sh" outrun2.sh
chmod +x outrun2.sh
[ -f OutRun.ini ] || cp "$kit/linux/OutRun.ini" OutRun.ini
echo
echo "Terminé. Dans Multi-Arcade Recomp, ajoutez ce dossier à la bibliothèque : $kit/Local"
