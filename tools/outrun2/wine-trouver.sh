# Cherche Wine (GE-Proton de préférence) : définit R. WINE_DIR force un dossier.
R=
for d in "${WINE_DIR:-}" "$HOME"/.steam/root/compatibilitytools.d/GE-Proton*/files "$HOME"/.local/share/Steam/compatibilitytools.d/GE-Proton*/files \
         "$HOME"/Downloads/konami-natif/runners/GE-Proton*/files "$HOME"/Downloads/konami-natif/runners/GE-Proton* \
         "$HOME/.local/share/Steam/steamapps/common/Proton - Experimental/files"; do
  [ -n "$d" ] && [ -x "$d/bin/wine" ] && { R=$d; break; }
done
[ -n "$R" ] || { echo "Wine introuvable : installez GE-Proton (ProtonUp-Qt) ou indiquez WINE_DIR=/chemin."; exit 1; }
