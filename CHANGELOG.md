# Changelog

Each release's section here becomes its GitHub release notes. The day-by-day
engineering history is in [docs/Progress-Log.md](docs/Progress-Log.md).

Versions follow [semantic versioning](https://semver.org); before 1.0 a minor
version may change how things work. Releases carry this project's code only:
games are recompiled on your computer from your own files.

## 10.1.0 - 2026-12-29 (nnnns75)

Reprend tout le contenu de la 10.0.0 ci-dessous, qui n'a pas été publiée.

### Mode confort (Steam Deck)
- Barre de défilement épaisse, interface agrandie, stick droit pour défiler, page que l'on fait glisser.
- Automatique en mode Jeu ; réglage dans À propos > Apparence > « Mode confort ».

### Effets vidéo (CRT)
- Vraie section « Effets vidéo (CRT) » sur la page des jeux, sous Linux et sous Windows : préréglages,
  **écran bombé**, scanlines, masque, vignette, halo, netteté, luminosité, saturation, bords flous,
  format et mise à l'échelle. Elle ne dépend plus de la bibliothèque de correctifs.
- Neo-Geo et Hyper Neo-Geo 64 n'affichent que les réglages que leur émulateur sait reproduire.
- Les curseurs se règlent à la manette avec gauche et droite.

### Correctifs (Linux / Steam Deck)
- Les paquets précédents embarquaient une bibliothèque de correctifs trop ancienne.
- Conséquence : Rumble Fish 2 en ligne (blocage au chargement, décors différents) reçoit enfin son correctif.

## 10.0.0 - 2026-12-27 (nnnns75)

### OutRun 2 SP SDX (Sega Lindbergh)
- Nouveau jeu : [OutRun-2-SP-SDX-Recomp](https://github.com/davidptrssvea/OutRun-2-SP-SDX-Recomp), intégré avec
  l'accord de ses auteurs. Il se trouve dans la section « Autres ».
- **Courses en ligne de 2 à 4 joueurs**, chacun sur sa machine : page En ligne > « OutRun 2 à plusieurs »
  (créer un salon, rejoindre, se déclarer prêt ; l'hôte règle les images d'avance et lance la course).
- Menus ralentis (un pas toutes les 200 ms) et réglages Steam Deck (720p, 60 images/s).
- Le jeu se construit sur votre machine à partir de votre propre copie (SDX 1.003) avec le dossier
  `outrun2/` du paquet : `installer.sh` sous Linux, `Build.cmd` puis `Start.exe` sous Windows.
- En ligne, la pause est désactivée : on quitte une course avec « Arrêter » dans le launcher.
- Essayé en local à 2 et 4 postes ; pas encore entre de vraies machines, et pas sur un vrai Windows.

## 0.9.7 - 2026-12-21 (nnnns75)

### Correctifs
- Le launcher indique enfin la bonne version (0.9.7) : la 0.9.6 affichait encore 0.9.5.
- Paquet Linux : le dossier du zip n'a plus de numéro de version (`TypeX-Recomp/`), il remplace donc
  la version précédente ; `installer-raccourci.sh` crée le raccourci « Multi-Arcade Recomp ».
- LISEZMOI mis à jour (nom Multi-Arcade Recomp).

## 0.9.6 - 2026-12-20 (nnnns75)

### Multi-Arcade Recomp
- L'application s'appelle désormais **Multi-Arcade Recomp** (Taito Type X, Neo-Geo, Hyper Neo-Geo 64, KONAMI).
- Attention : le dossier `usr/lib/<nom du produit>/kit` de l'AppImage doit porter ce nom, sinon le launcher
  ne trouve pas `x2-player`.

### Section Neo-Geo (Linux / Steam Deck)
- 47 jeux Neo-Geo MVS lancés par [neogecomp](https://github.com/tmcleroy/neogecomp) (GPL-3.0, recompilation
  statique, jeux natifs). Aucun fichier du projet n'est redistribué : télécharger la version Linux de
  neogecomp, la mettre dans `~/Applications/Neogecomp`, les ROMs MAME et `neogeo.zip` dans `~/Emulation/roms/neogeo`.
- `tools/neogeo/neo-run.sh` traduit les réglages du launcher (jeu en ligne, effets vidéo) en options de neogecomp.
  `tools/neogeo/gen_art.py` fabrique les artworks de la bibliothèque.

### Section Hyper Neo-Geo 64
- Fatal Fury: Wild Ambition, Samurai Shodown 64 et Warriors Rage (recompilations Windows, lancées sous Wine).
  `tools/hng64/hng-run.sh` les lance ; il active le backend SDL de Wine pour que la manette du Deck soit vue en XInput.
- Jeu en ligne : le rollback intégré aux recomp (`--netplay-host` / `--netplay-join`) est relié au launcher et au lobby.
- `tools/hng64/patch_d3d_effets.py` ajoute aux recomp les effets vidéo ci-dessous (shader final Direct3D 11).

### Lobby
- Les jeux Neo-Geo et Hyper Neo-Geo 64 sont annoncés au lobby et proposés en partie directe.

### Effets vidéo
- Nouveau réglage « Effets vidéo (CRT) » : écran bombé, scanlines, masque de phosphore, vignette, halo, pixels nets,
  luminosité, saturation, avec des préréglages ; rendu Vulkan de `x2-player` (variables `X2VID_*`).
- Mise à l'échelle en pixels entiers, format d'image (original, 4:3, 16:9, étiré) et bords flous autour d'une image
  plus étroite que la fenêtre.
- Pour les jeux Neo-Geo : traduits en shaders de neogecomp ; pour les Hyper Neo-Geo 64 : filtre d'écran et forme de l'image.

## 0.9.5 - 2026-12-12 (nnnns75)

### Nouveaux jeux (NESiCAxLive)
- Rastan Saga, The Rumble Fish 2, Samurai Spirits Sen (NESiCA), Battle Fantasia, Daemon Bride.

### Section KONAMI (Linux / Steam Deck)
- Nouvelle section de la bibliothèque : GTI Club: Supermini Festa!, Silent Hill: The Arcade, Otomedius,
  Metal Gear Arcade, Battle Gear 4 Tuned.
- Ces jeux ne sont pas recompilés par le launcher. `konami/installer.sh <dossier>` (fourni dans le
  paquet Linux) prépare leur lancement : port natif d'Otomedius
  ([nicobm/otomedius-recomp](https://github.com/nicobm/otomedius-recomp), MIT) et, pour les autres,
  [Windows Arcade Loader](https://github.com/aderumier/windowsarcadeloader) (GPL-3.0, sous Wine).
  Aucun fichier de jeu n'est fourni.
- Démarrage vérifié sur Steam Deck : GTI Club, Silent Hill, Battle Gear 4 Tuned, Otomedius.
  Metal Gear Arcade ne fonctionne pas encore (bloqué au démarrage).

### Launcher
- Disposition « menu horizontal » façon jeu de combat (bêta), À propos > Disposition du menu.
- Langue arabe (affichage de droite à gauche).

### Moteur
- 2D absente de certains jeux (sommets déjà transformés) ; décors manquants dans Ikaruga (chapitres
  3 à 5) ; textes en charabia dans Ikaruga (choix du chapitre).

En ligne, les deux joueurs (et les spectateurs) doivent avoir la 0.9.5.

## 0.9.4 - 2026-12-11 (nnnns75)

- **En ligne, même partie entre Linux (Steam Deck) et Windows** : plusieurs sources de désynchronisation
  corrigées dans le moteur.
  - Fonctions mathématiques (sin, cos, pow, exp...) : les bibliothèques de Linux et de Windows ne
    donnaient pas le même dernier chiffre. Le moteur embarque maintenant celles de musl (MIT), identiques
    au bit près sur les deux systèmes.
  - Fichiers du jeu toujours ouverts en binaire sous Windows (le mode texte changeait ce que le jeu lisait).
  - Sons (audiere) : « ce son est-il fini ? » suit l'heure du jeu, et non plus la carte son.
  - Vidéos (DirectShow) : position et fin de la vidéo suivent l'heure du jeu ; l'image et le son de la
    vidéo restent en temps réel.
  - Fils secondaires des jeux ordonnés de la même façon sur les deux consoles.
  Vérifié Linux contre Windows : Chaos Code (mémoire du jeu identique de bout en bout), Vampire Savior,
  Gouketsuji, Ikaruga, Raiden III, Raiden IV, Akai Katana. Entre deux Linux (une console ralentie) :
  KOF 98, KOF 2002, KOF XIII, 3rd Strike, Zero 3. Écarts encore possibles : foule de Gouketsuji,
  Aquapazza (par moments), démo de KOF 2002.
- **Shoot'em up à deux en ligne** : Ikaruga, Raiden III, Raiden IV et Akai Katana se jouent en coopération,
  le deuxième joueur en ligne étant le joueur 2. Pas de classement pour ces jeux.
- **Diffusion des parties solo** : page En ligne > « Diffuser mes parties solo » (désactivé par défaut).
  Une partie lancée seul en étant connecté apparaît dans « Parties en direct » et peut être regardée
  comme un match (jusqu'à 8 spectateurs). Tous les jeux Type X ; pas les portages natifs.
- Connexion au lobby : petite animation (« sweep » de Liquid Glass, MIT) quand le serveur accepte le compte.
- Protocole réseau en version 3 : les deux joueurs (et les spectateurs) doivent avoir la 0.9.4.

## 0.9.3 - 2026-12-06 (nnnns75)

- **En ligne, même stage sur KOF 98 UM, KOF 2002 UM, Vampire Savior**, et entre Linux et Windows.
  Ces jeux amorcent leur hasard au démarrage avec l'heure (KOF 98 : srand(GetTickCount())), qui
  dépendait du temps de chargement de chaque console. Les consoles se connectent maintenant dès la
  première lecture de l'heure, et l'heure du jeu reste figée pendant le chargement sur une valeur
  tirée de la graine commune (garde-fou : elle repart au bout de 30 s). Gouketsuji garde l'ancien
  démarrage (il attend milliseconde par milliseconde ; son hasard est synchronisé à part).
- Protocole réseau en version 2 : une 0.9.2 et une 0.9.3 ne se connectent pas ensemble (message dans
  le jeu) ; les deux joueurs doivent avoir la 0.9.3.
- Lobby, liste des joueurs : « En match · jeu en cours » (le jeu annoncé par l'hôte du match) ; la ligne
  du dessous devient « Meilleur rang : ... (jeu) » : on la prenait pour le jeu du match.
- Pas encore réglé : Street Fighter III 3rd Strike.

## 0.9.2 - 2026-12-06 (nnnns75)

- **En ligne, même stage et même hasard des deux côtés** dans plus de jeux : à la connexion, l'heure
  du jeu des deux consoles repart du même point (avant, elle dépendait du temps de chargement de
  chacune : jusqu'à 5 s d'écart) ; la date du jeu (GetLocalTime, GetSystemTime, time...) est la même
  des deux côtés, en heure universelle, et avance avec les images du match. Vérifié sur KOF XIII
  Climax (stage identique, aussi Linux contre Windows), Aquapazza, Gouketsuji. Les deux joueurs
  doivent avoir la 0.9.2.
- Pas encore réglé : Street Fighter III 3rd Strike et Vampire Savior (émulateur dans un fil à part,
  pas déterministe même hors ligne) ; Chaos Code peut encore diverger en plein combat.

## 0.9.1 - 2026-12-06 (nnnns75)

- **Mode spectateur** : page En ligne > « Matchs en direct » > Regarder (jusqu'à 8 spectateurs par
  match), ou « Regarder un match » avec l'IP de l'hôte en partie directe. Le spectateur rattrape le
  direct en accéléré puis suit avec 1 à 2 s de retard. L'hôte doit avoir la 0.9.1.
- **Replays** : chaque match en ligne est enregistré ; onglet « Replays » (date, heure, jeu, joueurs
  et rangs), bouton Regarder. Gardés une semaine. Les deux joueurs doivent avoir la 0.9.1.
- **Chaos Breaker** : la musique marche (DirectMusic émulé, TinySoundFont, banque GeneralUser GS).
- **Steam Deck** : le bouton ≡ (Start) marche dans tous les jeux (le correctif x2-utf8fix.so est
  ajouté à chaque jeu par le launcher).
- Pseudos, rangs et avatars pendant un match : dans les bandes noires à gauche et à droite des jeux
  4:3, aussi sur l'écran du Deck (colonne étroite), pour ne plus gêner l'image.
- **Mise à jour en un clic** : « Installer et redémarrer » télécharge la version depuis les Releases
  du projet, vérifie son SHA-256, remplace les fichiers (bibliothèque, réglages et replays gardés) et
  redémarre. Depuis la 0.9, cette mise à jour-ci se fait encore à la main.
- Bibliothèque triée par ordre alphabétique.
- Liens et dossiers : s'ouvrent de nouveau depuis l'AppImage (navigateur flatpak du Deck).
- Compatible en ligne avec la 0.9 (mêmes échanges réseau pour jouer).

## 0.9.0 - 2026-12-06 (nnnns75)

- Jeux devenus jouables : Raiden III (écran noir corrigé), Raiden IV (démarrage, vidéo d'intro,
  écran-titre, partie), Yatagarasu (textes manquants), Ikaruga (éléments manquants ou coupés),
  Akai Katana Shin (décors, son), En-Eins Perfektewelt, Chaos Breaker (version NESiCAxLive 2011,
  sans la musique MIDI pour l'instant).
- Nouveau : Senjin Aleste (portage natif, Linux) avec son logo dans la bibliothèque.
- En ligne : rang des joueurs dans la liste, votre ping affiché, compteur de joueurs par jeu
  (façon Fightcade), section « Populaires », bouton « Ajouter un ami » depuis le lobby.
- Partie directe IP à IP (expérimental, page En ligne) : sans le serveur du lobby, avec liste
  d'amis et leur IP ; le port UDP est ouvert automatiquement sur la box (UPnP / NAT-PMP) le
  temps du match ; bouton « Mon IP publique » ; chaque joueur règle son propre délai (0 à 15).
- Bibliothèque : jeux favoris (étoile sur chaque jeu), logos et informations (date de sortie,
  éditeur…) récupérés automatiquement à l'ajout d'un jeu.
- Apparences du launcher (Taito Station / Nuit), aussi sous Windows ; réglages de manette en
  rouge clair avec l'apparence Taito.
- Un stick arcade ou une manette branché passe joueur 1 (la manette intégrée du Deck passe 2).

## 0.8.0 - 2026-12-04 (nnnns75)

Lobby en ligne, jeu en ligne Linux / Windows, classement, version Windows, Hyper Street Fighter II,
Aquapazza, Ikaruga, Chaos Code, Vampire Savior, Street Fighter III 3rd Strike, Street Fighter Zero 3.

## Unreleased (projet d'origine)

- **New game: The King of Fighters '98 Ultimate Match Final Edition** (NESiCAxLive):
  attract mode, the test menu, team select and fights on macOS, and fights at 60 fps in the
  Android app. Not played by hand yet.
- **New game: Chaos Breaker** (Type X, 2004): attract mode, the test menu, character
  select and fights on macOS, and fights at 60 fps in the Android app. Pads get BlazBlue's
  button layout (A B C D in a row). Not played by hand yet.
- **RetroArch:** KOF '98 UM Final Edition gets the KOF 8-button stick preset like the
  other KOF games.
- **KOF 2002 UM no longer crashes in attract mode.** After about two and a half minutes
  of attract mode the game stopped: its logo screens are BMP files, which weren't
  loaded. BMP images now load.

## 0.7.6 - 2026-11-28

- **Android exports without git.** Exporting game packs or the RetroArch core failed with
  "Configuring failed ... FetchContent" on computers without git (most Windows PCs): two
  libraries the build downloads (glslang, SDL) were fetched with git. They now come as
  release archives, checked against their SHA-256.

## 0.7.5 - 2026-11-28

- **adb downloads again on Windows and macOS.** Google replaced the Android platform tools
  37.0.3 downloads with rebuilt files under the same names, so Settings → Tools refused them
  ("its checksum differs"). The launcher now expects the new files, and if Google replaces
  a file again, it checks the download against the checksum Google publishes for it instead
  of refusing it.

## 0.7.4 - 2026-11-27

- **Windows: building with an installed LLVM.** With LLVM's own clang on `PATH` and no
  downloaded clang, building a game failed with "unsupported option '-fPIC' for target
  'x86_64-pc-windows-msvc'" ([#8](https://github.com/PabloVSouza/typex2-recomp/issues/8)).
  That clang builds for MSVC and can't build games; the launcher now says to download LLVM
  clang in Settings → Tools instead.
- **Slow frames in the log (Vulkan).** `X2_PACELOG=<ms>` under a game's Environment logs
  frames that take longer than that (at most one line a second), with how long each waited
  for the GPU and where the rest went. It helps find slowdowns such as the one reported on
  BlazBlue: Calamity Trigger's Litchi stage.

## 0.7.3 - 2026-11-27

- **BlazBlue: Calamity Trigger: Bang's stage drawn in full.** The temple, the posts and
  chains in the foreground and the gears were black shapes
  ([#7](https://github.com/PabloVSouza/typex2-recomp/issues/7)). A texture slot the game
  leaves empty now reads as transparent black instead of opaque black, in all three
  renderers.

## 0.7.2 - 2026-11-26

- **8-button stick layouts match RetroArch's.** The launcher's and the Android app's
  8-button layouts, and the core's *8-button stick* option, now put the same combinations
  on the same buttons as a RetroArch setup with the Game default layout: KOF X / R1 / A are
  C+D / B+C+D / A+B, BlazBlue and Samurai Shodown R1 / A are A+B+C / A+B, and Gouketsuji
  gets the KOF arrangement with punches over kicks. SSF4: L1 / L2 press all three punches /
  kicks, the punches and kicks on the rest of each row (the default layout). Games set to
  the 8-button layout before need it picked again in their settings.
- **Android app: a game's `x2.env` is its settings.** The app now reads each game's `x2.env`
  again whenever it starts, so a change made there (by hand, or by another tool) shows in the
  app and is no longer overwritten the next time the game's settings are saved.

## 0.7.1 - 2026-11-26

- **KOF 2002 UM no longer hangs at boot** at "サーバー認証を行います" (server
  authentication), which happened about one boot in eight. New threads now get their
  thread id before they start running, as on Windows.
- **Gouketsuji runs at 60 fps in RetroArch** (about 46 in fights before).
- **RetroArch core: more headroom for every game with Vulkan.** The game's frames are now
  prepared on a thread of their own, as in the Android app, while RetroArch waits for the
  display and the audio, instead of after those waits.
- **Gouketsuji renders at 1x** by default: it builds its sprites at its own resolution, so 2x
  only cost GPU time. The render scale setting still changes it.

## 0.7.0 - 2026-11-26

- **New game: Gouketsuji Ichizoku Matsuri Senzo Kuyou** (Type X2, NESiCAxLive). Attract mode
  with its opening movie, coin / start, character select, fights with sound and the test menu
  on macOS; scripted fights at 60 fps in the Android app. Not played by hand yet:
  [page](docs/Game-Gouketsuji-Matsuri.md).
- **New game: The King of Fighters 2002 Unlimited Match** (Type X2, NESiCAxLive). Attract mode,
  coin / start, team select and fights with sound on macOS; scripted fights at 60 fps in the
  Android app and in RetroArch. Not played by hand yet: [page](docs/Game-KOF-2002-UM.md). NESiCAxLive games that
  need the NESiCAxLive service get an offline stand-in for it, and the NESiCA card reader
  reports no card.
- **Vulkan (Android, Windows, Linux):** two writes in a row to the same image (a game's
  `StretchRect` into the same target, texture uploads) now wait for each other. Khronos'
  validation layer reported them in BlazBlue: Calamity Trigger; a desktop driver may run them
  out of order. A possible cause of the box of missing effects on Windows with NVIDIA
  ([#7](https://github.com/PabloVSouza/typex2-recomp/issues/7)).
- **Movies:** games that wait for a movie with `WaitForCompletion` now wait for its end (it
  reported the end at once), and a sample grabber hands out the format and size the game asked
  for.
- **Android and Linux:** game files are found whatever the case of their names, as on Windows.
- **KOF on touch screens:** the on-screen buttons put punches over kicks, as for SSF4: A C (light
  and heavy punch) on the top row, B D (light and heavy kick) below. Pads and the stick preset
  already did. In KOF 2002 UM the keyboard's Z X C V now press its A B C D.
- **Touch buttons (Android app):** a game's settings choose the on-screen buttons: this
  project's layout (the default), Neo Geo (A B C D in a row; not for SSF4) or a custom one,
  two rows of four where each button presses a game button or a combination
  (`X2_TOUCH_BUTTONS`). The buttons sit closer to the screen's edge, and COIN / START at the
  bottom in the middle (at the top when the buttons leave no room).
- **RetroArch core: every setting of the app, per game.** *Quick Menu → Core Options* has the
  renderer, render scale, FPS counter, button layout, on-screen touch pad, touch buttons
  (including a custom pad) and log detail. Each game keeps its own settings, saved as they
  change, with no "Save Game Options" needed. The core no longer reads the app's settings from
  `x2.env`. Needs RetroArch 1.15 or later for per-game settings.
- **RetroArch core: the touch pad and the FPS counter**, the same as in the app, out to the
  screen's edges with Vulkan or OpenGL. Turn RetroArch's own overlay off to use the touch pad.
- **OpenGL ES (Android devices without Vulkan 1.3, or the OpenGL renderer chosen):** 16-bit
  textures with alpha (A1R5G5B5, A4R4G4B4) are converted for OpenGL ES, which can't take them
  as they are. KOF '98 UM's palettized sprites (title logo, fights) were black.
- **Android app:** a game whose folder was found before the app supported it (listed as not
  supported yet) no longer stays in the library as a second card without Play once a newer app
  supports it.
- **Japanese text from the NESiCAxLive games:** KOF 2002 UM and Gouketsuji see code page 932
  (Shift-JIS), as on the cabinets' Japanese Windows. KOF 2002 UM's boot screen was garbled.
- **Android:** text a game asks for in a black (900) weight is drawn heavier, closer to the
  Mac: Gouketsuji's menus looked light in the device's single-weight CJK font.
- `X2_VK_VALIDATE=1` turns on Khronos' validation layer and puts its messages in the log
  (for reports from Windows and Linux; needs the Vulkan SDK).
- **Windows:** the game window and `x2-player.exe` show the launcher's icon,
  not a blank one.

## 0.6.5 - 2026-11-23

- **BlazBlue: Calamity Trigger** no longer crashes after a few fights
  ("vm_alloc ... heap-large failed", then a host fault,
  [#6](https://github.com/PabloVSouza/typex2-recomp/issues/6)). A released
  texture kept its pixels in the game's memory, and Calamity Trigger, which
  loads each fight's textures anew, used up its 2 GB. Every game frees them
  now.

## 0.6.4 - 2026-11-21

- **Launcher on Windows:** compiling a game no longer fails with
  `'x2/recomp.h' file not found`. The launcher handed the compiler its own
  folder in a form (`\\?\C:\...`) where Windows doesn't read `/` as a folder
  separator.

## 0.6.3 - 2026-11-20

- **Android app:** "Allow access" opens Android's "All files access" page again
  (it failed with "Java exception was thrown" on every device,
  [#4](https://github.com/PabloVSouza/typex2-recomp/issues/4)); where a device
  lacks that page, it opens the list of apps with that access, or the app's info page.

## 0.6.2 - 2026-11-19

- **Vulkan (Android):** SSF4's small text (CREDIT(S), INSERT COIN(S)) no longer shows
  stray marks around the letters: a texture filled a piece at a time starts out
  zeroed, as with OpenGL and Metal, not holding what a freed texture left.
- **RetroArch:** `X2_PADLOG` logs directions too.

## 0.6.1 - 2026-11-19

- **RetroArch on Android:** two buttons pressed together (SSF4's Focus Attack,
  throws) need RetroArch's Input Block Timeout at 2 ms; the docs and known
  issues say how.

- **Launcher on Android:** the controller layout's Assign reads every button
  of controllers Android doesn't know, such as arcade sticks, including L2 and
  R2 when they are triggers. Before, those buttons couldn't be assigned, and
  sometimes no button registered at all.

## 0.6.0 - 2026-11-19

A launcher you can use from the couch: game art, controller navigation and a
full-screen mode.

- **Launcher:** game art on the library cards and the game page (the
  user's own ES-DE media, else the console port's image from libretro's
  thumbnail server, fetched once); the board, year, publisher and status as
  icons; on narrow screens (a tablet held upright) the sidebar becomes an
  icon rail and the content gets the width. Refresh reloads the art.
- **Launcher:** controller navigation: the d-pad or stick moves between
  controls, A plays the focused game, X opens its page, B goes back. While
  a controller is in use the focused control stands out (the others fade)
  and stays in the middle of the page as it scrolls.
- **Launcher:** full-screen mode: the button by the logo slides the menu
  away and the library takes the width. A controller switches to it; left
  from the page's edge or Y shows the menu over the page, and going back to
  the page hides it.
- **Launcher on Android:** runs at the display's fastest refresh rate
  (90 Hz on the test tablet); the games keep 60.

## 0.5.0 - 2026-11-19

Samurai Shodown: Edge of Destiny at 60 fps on Android, OpenGL as a full
fallback renderer, and a better layout on upright screens.

- **Samurai Shodown: Edge of Destiny** on Android runs in the game's own SD
  mode (640×480, 4:3) by default: fights at 60 fps on the test tablet,
  where HD showed 35-40. `X2_HD=1` in the game's `x2.env` chooses HD, and
  `X2_HD=0` SD on a computer.
- **Samurai Shodown: Edge of Destiny:** the floors are lit all over, not
  only in a square around the fighters, with no dark shape moving over the
  background. The game's own frame limiter is
  off (the runtime paces it), so it no longer costs RetroArch frames.
- **OpenGL / OpenGL ES** stays as the renderer for devices without Vulkan
  1.3, with the same features as Vulkan and Metal: shadow maps (Samurai
  Shodown: Edge of Destiny) now render on it too, and RetroArch's Restart
  works with it as with Vulkan.
- **`X2_SCENE_SCALE`** (opt-in, all renderers): draws a game's 3D scene and
  its effects at a fraction of their size, the HUD at full size. Samurai
  Shodown: Edge of Destiny in HD holds 60 fps on the test tablet at `0.75`.
- **Android, held upright:** the picture sits at the top and the touch
  stick and buttons get the space below it, side by side, instead of
  overlapping each other and the picture.
- **Android (Vulkan):** the picture is drawn in one pass. A block of
  coloured garbage beside 4:3 pictures (on Mali GPUs) is gone, and so,
  very likely, are the single black frames that made movies blink.

## 0.4.0 - 2026-11-18

Samurai Shodown: Edge of Destiny starts working, and clearer build errors.

- **Samurai Shodown: Edge of Destiny** (in progress): recompiles and runs
  in its HD mode, from attract mode to fights, with its stages, toon-shaded
  fighters and their shadows, on macOS and Android. It is in the launcher and
  the Android app, with BlazBlue's pad layout (R in place of D). See its
  [page](docs/Game-Samurai-Shodown-EoD.md).
- **Launcher:** when recompiling fails, the notification shows the
  compiler's last lines and its exit code, not only "Compiling ... failed:"
  (the full output is in Log).

## 0.3.1 - 2026-11-17

Faster on Android, and Load State fixed in RetroArch.

- **Android:** games run faster. Game code is now built with link-time
  optimisation, and calls between its parts are cheaper. **The King of
  Fighters XIII Climax** holds 60 fps in fights on every stage tested on
  the test tablet; before, most stages ran at about 50.
- **Save states in RetroArch:** Load State works with RetroArch's "Undo Load
  State" backup (on by default), which the core used to refuse silently.
  After a game's movie, saving and loading no longer pause the game for a
  second.

## 0.3.0 - 2026-11-16

Save states, and KOF XIII in English.

- **Save states**, in the standalone app (F5 saves, F7 loads) and in
  RetroArch. A state loads on the screen it was saved on, such as the same
  fight, until the game is closed. States hold the game's whole memory, so
  they are large (55-550 MB); see [Save states](docs/Save-States.md).
- **The King of Fighters XIII** starts in English. A language you saved in
  the test menu still applies.

## 0.2.1 - 2026-11-16

The license, and two fixes for the Android app.

- **License:** the project is now GPL-3.0-or-later. The libraries the builds
  include are listed with their licenses in THIRD-PARTY.md.
- **Android app:** game packs now go to `TypeX2/packs` on the device's
  internal storage, where Send to device and file managers can both put
  them (Android hides `Android/data` from file managers). Packs sent before
  the app had ever been opened were not installed.
- **Android app:** the update check works (it failed silently there).

## 0.2.0 - 2026-11-16

The launcher becomes the Android app, and games' code travels as packs.

**Updating the Android app: uninstall the old one first.** The new Type X2
app is signed with the project's release key, so Android refuses to install
it over an older Type X2 app. Your saves and settings are in your game
folders and stay.

1. On the device, uninstall **Type X2**: long-press its icon → App info →
   Uninstall (or Settings → Apps → Type X2 → Uninstall).
2. Install `typex2-android.apk` from this release and open it. Allow "All
   files access" when it asks: it reads your ROMs folder and writes each
   game's `x2.env`.
3. In the launcher on your computer, Export → **Game packs for the Android
   app** with your games, then **Send to device** (USB debugging on). Or
   copy the `x2-*.so` files to `Android/data/com.typex2.recomp/files/packs`
   on the device.
4. Open the app again: it installs the packs and lists your games. ES-DE
   launches them as before.

Later versions of the app update in place.

- **Android app:** the Type X2 app is now the launcher itself, with its
  library, game pages and settings, and comes from the releases page. It
  carries no game code: export **game packs** in the launcher on your
  computer and send them to the device. A new pack (after a runtime fix, or
  another game) needs no new app. The app finds your games in ES-DE's ROMs
  folder, writes each game's settings to its `x2.env` (ES-DE launches use
  them), and runs full screen.
- **Launcher:** games not supported yet are listed too, under their
  folder's name, as *Not supported yet*. The "Also supported" list is gone.
- **Launcher:** sends an Android export straight to a connected device: the
  game packs to the app, or the RetroArch core to RetroArch's downloads, ready
  for *Install or Restore a Core*. Android's platform tools (`adb`) download
  from Build tools when needed.
- **Launcher:** Log → Report a problem copies a report (version, system,
  games, logs; your home folder hidden) and opens a new GitHub issue for it.
  The Log page no longer goes blank in newer web engines.
- **RetroArch:** a closed game now leaves 1-3 MB behind (was 4-20).
- **Android (Vulkan):** BlazBlue Calamity Trigger no longer stalls briefly at
  character select while textures upload.

## 0.1.1 - 2026-11-16

Smoother games, RetroArch Reset, and a launcher that tells you about updates.

**Frame pacing:** steadier in every game. The games' own frame
timers no longer fight the runtime's, and their worker threads no longer
wake each other for nothing. BlazBlue's late frames dropped by half or more.

**Android:**

- RetroArch: Reset restarts the game.
- BlazBlue Calamity Trigger: a shorter pause at fight start.
- KOF XII: bold text is bold again.
- Requires Vulkan 1.3 (most devices from 2022 on, with Android 13 or later).
  OpenGL ES is no longer a supported fallback.

**macOS:** KOF XII's left credit counter shows "00" again.

**Launcher:** tells you when a new version is out, with the release notes
and a link to the downloads (About → Updates turns it off).

## 0.1.0 - 2026-11-15

The first release.

**Games** (Taito Type X / Type X2):

- The King of Fighters XII, XIII and XIII Climax
- Super Street Fighter IV Arcade Edition
- BlazBlue: Calamity Trigger and Continuum Shift
- The King of Fighters '98 Ultimate Match
- The King of Fighters: Maximum Impact Regulation A

**Platforms:**

- macOS (Apple Silicon): play in the launcher, rendered with Metal.
- Android: a RetroArch core with your games (switch games without
  restarting RetroArch), or a standalone app ES-DE can launch. Vulkan, with
  OpenGL ES as a fallback.
- Linux and Windows: the launcher builds the Android exports; playing there
  is untested, so reports are welcome.

**Launcher:** add your game folders (or scan a folder of them), recompile
them on your computer, play, or export for Android. Build tools download on
demand. In 9 languages.

**Controls:** gamepads and arcade sticks with per-game layouts, remapped by
pressing the buttons; touch controls on Android.
