# Paquets du lobby

## Linux / Steam Deck (AppImage)
- Launcher : `main-build/blauncher.sh` (dans `sdk.sh`), puis `appx/squashfs-root/usr/bin/` reçoit
  `typex2-launcher` et `x2-tailnet` (lobby/tailnet/dist), `mksquashfs … lobby.sqfs` + `runtime.bin` →
  `main-build/TypeX-Recomp-lobby.AppImage`.
- Installé : `~/Applications/TypeX-Recomp/TypeX-Recomp.AppImage` (ancienne : `….avant-lobby`).
- Vérifié le 2026-12-04 : le launcher démarre, `x2-tailnet` tourne (`/status` → running, IP du tailnet),
  `127.0.0.1:8765/health` → ok (lobby du NAS).
- Correctif des jeux : `~/.local/share/typex2-llvm/x2-utf8fix.so` (+ `x2-rkauto.h` à côté du .c) ;
  originaux `.avant-lobby`.

## Windows (zip complet : 0.7.6 + lobby)
- `typex-build/TypeX-Recomp-Windows-lobby.zip` = `TypeX-Recomp-0.7.6-Windows.zip` dont « Type X Recomp.exe » est remplacé
  par le launcher du lobby, + WebView2Loader.dll, x2-tailnet.exe, kit/bin/libz-1.dll (classement), LISEZMOI-LOBBY.txt.
  À décompresser tel quel (ou par-dessus une 0.7.6).

### Construction
- `main-build/build-win.sh` (dans `sdk.sh`) : cible Rust `x86_64-pc-windows-gnu` + llvm-mingw
  (`typex-build/wintool` ; `wintool/stub/libgcc_eh.a` = libunwind de llvm-mingw, `libgcc.a` vide).
  Pas d'installeur NSIS (makensis absent du Deck) : zip `typex-build/TypeX-Recomp-Windows-lobby.zip`
  avec typex2-launcher.exe, WebView2Loader.dll, x2-tailnet.exe, libz-1.dll, LISEZMOI.txt
  (`docs/LISEZMOI-windows.txt`).
- Sous Wine : l'exe démarre puis s'arrête faute de moteur WebView2 (présent sur Windows 10/11) :
  l'affichage se vérifie sur un vrai PC Windows.

## Reste à faire avec l'utilisateur (étape 14.3)
Deck (local) + un ami par Internet (Windows ou Linux) : connexion, fenêtre « est en ligne », défi,
partie, résultat (HSF2 automatique, autres jeux L3/R3), profil mis à jour des deux côtés.
Les amis doivent être invités dans le tailnet ? Non : x2-tailnet entre avec la clé intégrée
(tag:x2player, éphémère) ; il suffit de leur donner le zip ou l'AppImage.
