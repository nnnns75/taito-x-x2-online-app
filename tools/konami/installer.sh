#!/bin/bash
# installer.sh <dossier des jeux Konami> : rend les jeux Konami lançables depuis Type X Recomp (Linux / Steam Deck).
# Ne contient aucun fichier de jeu. Télécharge Windows Arcade Loader (GPL-3.0, aderumier/windowsarcadeloader)
# et compile le port natif d'Otomedius (MIT, nicobm/otomedius-recomp) à partir de VOTRE copie du jeu.
# Ensuite, dans le launcher : « Ajouter un dossier » pour chaque jeu.
set -eu
[ $# = 1 ] && [ -d "$1" ] || { echo "usage : $0 <dossier contenant les jeux Konami>" >&2; exit 1; }
G=$(cd "$1" && pwd)
T=${KONAMI_TOOLS:-$HOME/.local/share/typex-konami}
WAL_VER=v0.15
OTO_COMMIT=7fb37cf
OTO_SHA=c55796ad1f2d6ea9bd0fb0d33ed6b6eb6463d0e3ad8f2e1d7c4608ca9dfcf112
PROTON=GE-Proton11-17-x86_64
mkdir -p "$T"

# premier fichier nommé $1 sous le dossier des jeux (chemin du fichier)
trouve() { find "$G" -maxdepth 4 -iname "$1" -type f -print -quit; }
script_jeu() { # <dossier> <nom du script> <commande>
  printf '#!/bin/bash\n%s\n' "$3" > "$1/$2"; chmod +x "$1/$2"; echo "  prêt : $1"
}

# --- chargeur (GTI Club, Silent Hill, Battle Gear 4, Metal Gear Arcade) ---
charge_wal() {
  [ -n "${WAL:-}" ] && return 0
  local run=
  for d in "$HOME/.steam/root/compatibilitytools.d/$PROTON" "$HOME/.local/share/Steam/compatibilitytools.d/$PROTON"; do
    [ -x "$d/files/bin/wine" ] && run=$d/files && break
  done
  [ -n "$run" ] || { echo "Installez d'abord $PROTON (ProtonUp-Qt), puis relancez." >&2; exit 1; }
  WAL=$T/wal/windows-arcade-loader-$WAL_VER
  if [ ! -x "$WAL/arcade-launcher" ]; then
    local u=https://github.com/aderumier/windowsarcadeloader/releases/download/$WAL_VER f=windows-arcade-loader-$WAL_VER.tar.gz
    mkdir -p "$T/dl" "$T/wal"
    ( cd "$T/dl" && curl -fL -o "$f" "$u/$f" && curl -fL -o "$f.sha256" "$u/$f.sha256" && sha256sum -c "$f.sha256" && tar -xzf "$f" -C "$T/wal" )
  fi
  mkdir -p "$T/runners" "$WAL/userprofiles/konami"
  ln -sfn "$run" "$T/runners/$PROTON"
  sed -i "s#^runners_dir: .*#runners_dir: $T/runners#" "$WAL/launcher.yaml"
  # sans ce réglage, Silent Hill demande un redémarrage à chaque lancement
  printf 'env:\n  WAL_KONAMI_SPEAKERS: "5.1"\n' > "$WAL/userprofiles/konami/silent-hill-the-arcade.yaml"
  cat > "$T/konami-wal" <<EOF
#!/bin/bash
# lance un jeu avec Windows Arcade Loader ; quitter en jeu : Échap ou Back+Start
unset LD_PRELOAD LD_LIBRARY_PATH APPDIR APPIMAGE GTK_PATH GTK_DATA_PREFIX GDK_PIXBUF_MODULE_FILE GIO_EXTRA_MODULES PYTHONHOME PYTHONPATH PERLLIB QT_PLUGIN_PATH
# « Arrêter » dans le launcher tue ce processus : le veilleur ferme alors les programmes Wine
setsid bash -c 'while kill -0 \$1 2>/dev/null; do read -t 2 <> <(:); done; WINEPREFIX="\$2" "\$3" -k' veilleur \$\$ "$WAL/wine-prefix/full" "$T/runners/$PROTON/bin/wineserver" </dev/null >/dev/null 2>&1 &
exec "$WAL/arcade-launcher" run "\$1" --root "$WAL"
EOF
  chmod +x "$T/konami-wal"
}

jeu_wal() { # <exe cherché> <identifiant du chargeur> <script> <chemin de l'exe depuis le dossier du jeu>
  local exe dir
  exe=$(trouve "$1"); [ -n "$exe" ] || return 0
  dir=${exe%/"$4"}
  charge_wal
  printf '%s\n' "$4" > "$dir/$2.windowsloader"
  script_jeu "$dir" "$3" "exec \"$T/konami-wal\" \"\$(dirname \"\$(readlink -f \"\$0\")\")\""
  PRETS="${PRETS:-} $2"
}

# Battle Gear 4 : l'exécutable s'appelle game.exe, reconnu par son dossier data/linedata
bg4() {
  local exe dir
  exe=$(find "$G" -maxdepth 4 -type d -name linedata -path '*/data/linedata' -print -quit); [ -n "$exe" ] || return 0
  dir=${exe%/data/linedata}
  [ -f "$dir/game.exe" ] || return 0
  charge_wal
  echo game.exe > "$dir/battle-gear-4-tuned.windowsloader"
  script_jeu "$dir" bg4-deck.sh "exec \"$T/konami-wal\" \"\$(dirname \"\$(readlink -f \"\$0\")\")\""
  PRETS="${PRETS:-} battle-gear-4-tuned"
}

# Metal Gear : certaines mises à jour déclarent le modèle « ACP » au lieu de « I36 » (clé de licence refusée)
mga_modele() {
  local f
  for f in prop/eamuse-config.xml dev/nvram/ea3-config.xml; do
    [ -f "$1/$f" ] && grep -q '<model __type="str">ACP</model>' "$1/$f" || continue
    cp -n "$1/$f" "$1/$f.origine"
    sed -i 's#\(<model __type="str">\)ACP\(</model>\)#\1I36\2#' "$1/$f"
    echo "  Metal Gear : modèle corrigé dans $f (original : $f.origine)"
  done
}

otomedius() {
  local exe dir sdk=org.gnome.Sdk//49
  exe=$(trouve otomedius_orig.exe); [ -n "$exe" ] || exe=$(trouve otomedius.exe); [ -n "$exe" ] || return 0
  dir=$(dirname "$exe")
  [ "$(sha256sum "$exe" | cut -c1-64)" = "$OTO_SHA" ] || { echo "Otomedius : version non reconnue par le port ($exe), ignoré." >&2; return 0; }
  [ -d "$dir/Data" ] || { echo "Otomedius : dossier Data absent, ignoré." >&2; return 0; }
  if [ ! -x "$T/otomedius-recomp/out/dev/otomedius-recomp" ] || [ ! -f "$T/otomedius/otomedius.exe" ]; then
    command -v flatpak >/dev/null || { echo "Otomedius : flatpak est nécessaire." >&2; return 0; }
    flatpak info "$sdk" >/dev/null 2>&1 || flatpak install --user -y flathub "$sdk" org.freedesktop.Sdk.Extension.rust-stable//25.08
    [ -d "$T/otomedius-recomp/.git" ] || git clone -q https://github.com/nicobm/otomedius-recomp "$T/otomedius-recomp"
    git -C "$T/otomedius-recomp" checkout -q "$OTO_COMMIT"
    mkdir -p "$T/otomedius" "$T/cargo" "$T/tmp"
    cp -a "$dir/." "$T/otomedius/"; cp "$exe" "$T/otomedius/otomedius.exe"
    echo "  compilation d'Otomedius (10 minutes environ)…"
    # bac à sable : le code compilé ne voit que le dossier des outils
    env FLATPAK_ENABLE_SDK_EXT=rust-stable flatpak run --user --sandbox --share=network --filesystem="$T" --devel --command=bash "$sdk" -c \
      ". /usr/lib/sdk/rust-stable/enable.sh; export CARGO_HOME='$T/cargo' TMPDIR='$T/tmp'; cd '$T/otomedius-recomp' && cargo run -p otomedius-tools --bin test-build -- '$T/otomedius'"
  fi
  cat > "$T/konami-otomedius" <<EOF
#!/bin/bash
unset LD_PRELOAD LD_LIBRARY_PATH APPDIR APPIMAGE GTK_PATH GTK_DATA_PREFIX GDK_PIXBUF_MODULE_FILE GIO_EXTRA_MODULES PYTHONHOME PYTHONPATH PERLLIB QT_PLUGIN_PATH
exec flatpak run --user --sandbox --die-with-parent --socket=wayland --socket=pulseaudio --device=all --filesystem="$T" \\
  --command="$T/otomedius-recomp/out/dev/otomedius-recomp" $sdk "$T/otomedius"
EOF
  chmod +x "$T/konami-otomedius"
  script_jeu "$dir" otomedius-deck.sh "exec \"$T/konami-otomedius\""
}

jeu_wal gti3.exe gti-club-supermini-festa gticlub-deck.sh gti3.exe
jeu_wal KSHG.exe silent-hill-the-arcade silenthill-deck.sh KSHG.exe
bg4
mga=$(find "$G" -maxdepth 4 -iname launch.dll -path '*/contents/*' -print -quit)
if [ -n "$mga" ]; then mga_modele "$(dirname "$mga")"; jeu_wal launch.dll metal-gear-arcade mga-deck.sh contents/launch.dll; fi
otomedius

if [ -n "${PRETS:-}" ]; then
  echo "préparation de Wine (téléchargements Microsoft, plusieurs minutes)…"
  set -- $PRETS
  "$WAL/arcade-launcher" prepare "$1" --root "$WAL"
fi
echo "Terminé. Dans Type X Recomp : Ajouter un dossier, pour chaque jeu marqué « prêt »."
