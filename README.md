<p align="center">
  <img src="launcher/src-tauri/icons/icon.png" width="180" alt="Multi-Arcade Recomp">
</p>

<h1 align="center">Multi-Arcade Recomp</h1>

<p align="center">
  <i>(anciennement « Taito Type X / X2 Online » et « Type X Recomp »)</i><br>
  Des jeux d'arcade <b>recompilés</b> pour tourner nativement sur Linux / SteamOS (Steam Deck) et
  Windows : <b>Taito Type X / X2 / NESiCAxLive</b>, <b>Neo-Geo MVS</b> et <b>Hyper Neo-Geo 64</b>,<br>
  avec un lobby, le jeu en ligne et des effets vidéo CRT.
</p>

<p align="center">
  <a href="https://github.com/nnnns75/taito-x-x2-online-app/releases"><img src="https://img.shields.io/github/v/release/nnnns75/taito-x-x2-online-app?label=version" alt="Dernière version"></a>
</p>

Version développée par **[nnnns75](https://github.com/nnnns75)** à partir de
[typex2-recomp](https://github.com/PabloVSouza/typex2-recomp) de PabloVSouza (GPL v3), le
recompilateur qui transforme le code de chaque jeu en code natif. Ce dépôt y ajoute tout le
jeu en ligne, la version Steam Deck / Windows, de nouveaux jeux et de nouvelles familles de jeux.

## Les sections de l'application

| Section | Contenu | Jeu en ligne | Plateforme |
|---|---|---|---|
| **Taito Type X** (Combat / Shmup / Autres) | jeux Type X, Type X2 et NESiCAxLive recompilés par ce projet | lobby, lockstep à délai | Linux, Windows |
| **Neo-Geo** | 47 jeux Neo-Geo MVS via [neogecomp](https://github.com/tmcleroy/neogecomp) (GPL-3.0) | netcode de neogecomp, via le lobby | Linux / Steam Deck |
| **Hyper Neo-Geo 64** | Fatal Fury : Wild Ambition, Samurai Shodown 64, Samurai Shodown 64 : Warriors Rage (recompilations de nnnns75) | rollback intégré aux recompilations, via le lobby | Linux / Steam Deck (sous Wine) |
| **KONAMI** | GTI Club, Silent Hill, Otomedius, Metal Gear Arcade, Battle Gear 4 | non | Linux / Steam Deck |
| **Autres** : Sega Lindbergh | OutRun 2 SP SDX ([recomp](https://github.com/davidptrssvea/OutRun-2-SP-SDX-Recomp)) | salons de 2 à 4 joueurs | Linux (sous Wine), Windows |

## Nouveautés de la 10.0.0

**OutRun 2 SP SDX**, avec des **courses en ligne à 4**, chacun sur sa machine (page En ligne >
« OutRun 2 à plusieurs »). Recompilation de
[davidptrssvea](https://github.com/davidptrssvea/OutRun-2-SP-SDX-Recomp), intégrée avec l'accord des
auteurs. Aucun fichier du jeu n'est fourni : le dossier `outrun2/` du paquet construit le jeu à partir de
votre copie (version SDX 1.003). Voir [Installer](#installer). Pas encore essayé entre de vraies
machines.

## Nouveautés de la 0.9.6 / 0.9.7

**Renommage** : l'application s'appelle désormais **Multi-Arcade Recomp** (titre, logo, barre
latérale, raccourcis). La section Taito s'appelle « Taito Type X ».

**Section Neo-Geo** (47 jeux, via neogecomp)
- Chaque jeu se lance en plein écran depuis sa fiche, avec ses propres ROM (aucune n'est fournie).
- **Jeu en ligne** avec le netcode de neogecomp (connexion directe, sans service tiers) ; ces jeux
  se défient et se rejoignent par le lobby comme les jeux Taito.
- Pochettes dans l'interface pour les 47 jeux.
- Jeux : Art of Fighting 3, Andro Dunos, Blazing Star, Breakers, Breakers Revenge, Garou : Mark of the Wolves, Kizuna Encounter, Magical Drop III, Metal Slug (1, 2, 3, 4, 5, X), Neo Drift Out, Neo Turf Masters, Power Instinct Matrimelee, Pulstar, Rage of the Dragons, Samurai Shodown II et V Special, Sengoku 3, Shock Troopers, SNK vs. Capcom SVC Chaos, Street Hoop, Strikers 1945 Plus, Super Dodge Ball, Super Sidekicks 1 à 3, The King of Fighters '94 (et Team Edit Edition) à 2003, The Last Blade 1 et 2, The Ultimate 11, Twinkle Star Sprites, Waku Waku 7, Windjammers.

**Section Hyper Neo-Geo 64**
- Fatal Fury : Wild Ambition, Samurai Shodown 64 et Samurai Shodown 64 : Warriors Rage, les trois
  recompilations de nnnns75, lancées sous Wine (GE-Proton) avec un préfixe Wine dédié (`~/.local/share/hng64-prefix`).
- **Rollback** intégré aux recompilations : défi et partie jouable par le lobby.
- **Manettes** reconnues (XInput via le backend SDL de Wine, réglé tout seul au premier lancement).
- Effets vidéo CRT appliqués directement dans le rendu D3D11 des recompilations.

**Effets vidéo** (jeux Taito, Neo-Geo et Hyper Neo-Geo 64), page du jeu > « Effets vidéo (CRT) » :
- Écran bombé (courbure), lignes de balayage, masque de phosphore, lueur (bloom), vignettage,
  luminosité, saturation, netteté ;
- préréglages : Aucun, CRT léger, CRT arcade, Vieux téléviseur, Pixels nets ;
- **mise à l'échelle en pixels entiers**, format d'image (arcade 4:3, étiré, …) et **bords
  flous** autour de l'image ; (pixels entiers : Linux seulement) ;
- pour Neo-Geo, les réglages sont traduits en options de neogecomp (shader CRT, scanlines,
  mise à l'échelle, bords) ; pour Hyper Neo-Geo 64, en filtre d'écran et forme d'image.

**Correctifs 0.9.7**
- Le launcher indique la bonne version (la 0.9.6 affichait encore 0.9.5).
- Paquet Linux : le dossier du zip n'a plus de numéro de version (`TypeX-Recomp/`), donc il
  remplace la version précédente ; le raccourci s'appelle « Multi-Arcade Recomp ».

Le détail de chaque version est dans le [CHANGELOG](CHANGELOG.md).

## Ce qu'apporte cette version (nnnns75)

**Serveur et jeu en ligne**
- **Serveur de lobby** (`lobby/server/`, Node.js + WebSocket + SQLite, hébergé sur un NAS) :
  comptes (pseudo, mot de passe, avatar), joueurs connectés, défis entre joueurs (les deux jeux
  se lancent et se connectent seuls), nombre de joueurs par jeu façon Fightcade.
- **Réseau privé intégré** (`lobby/tailnet/`, Tailscale embarqué, chiffré) : rien à installer ni
  à ouvrir sur la box pour jouer par le lobby.
- **Netcode** (`netplay/`) pour Linux et Windows, compatibles entre eux : les deux machines font
  tourner le jeu et n'échangent que les boutons (lockstep à délai), hasard du jeu synchronisé,
  horloge déterministe, détection de désynchronisation.
- **Classement en ligne** par jeu (rangs kyu / dan avec emblèmes, victoires / défaites), rang
  affiché dans la liste des joueurs, ping, bandeau des joueurs pendant le match.
- **Partie directe IP à IP** (sans serveur) avec liste d'amis, ouverture automatique du port sur
  la box (UPnP / NAT-PMP), IP publique affichée et délai réglé par chaque joueur.

**Application**
- Version **Linux / SteamOS** (Steam Deck) et version **Windows** portable (compilée depuis Linux).
- Bibliothèque : favoris, jeux populaires, logos et informations (date de sortie, éditeur)
  récupérés automatiquement, apparences Taito Station / Nuit, pochettes pour tous les jeux.
- Manettes : stick arcade ou manette branché = joueur 1, réglages des boutons par jeu, schémas de
  panneaux (Vewlix, Astro City, Egret…).
- Mises à jour proposées par l'application à chaque nouvelle version de ce dépôt.
- Menu horizontal façon jeu de combat (bêta), plusieurs langues dont l'arabe.

**0.9.5** : Rastan Saga, The Rumble Fish 2, Samurai Spirits Sen, Battle Fantasia, Daemon Bride ;
section **KONAMI** (Linux / Steam Deck, voir [`tools/konami/installer.sh`](tools/konami/installer.sh)).

## Jeux supportés (86)

### Taito Type X / Type X2 (12)
| Jeu | Carte | Année |
|---|---|---|
| The King of Fighters '98 Ultimate Match | Type X | 2008 |
| BlazBlue: Calamity Trigger | Type X2 | 2008 |
| BlazBlue: Continuum Shift | Type X2 | 2009 |
| The King of Fighters XII | Type X2 | 2009 |
| The King of Fighters XIII | Type X2 | 2010 |
| The King of Fighters XIII Climax | Type X2 | 2012 |
| Super Street Fighter IV Arcade Edition | Type X2 | 2010 |
| The King of Fighters: Maximum Impact Regulation A | Type X2 | 2007 |
| Samurai Shodown: Edge of Destiny | Type X2 | 2008 |
| Gouketsuji Ichizoku Matsuri Senzo Kuyou | Type X2 | 2012 |
| The King of Fighters 2002 Unlimited Match | Type X2 | 2011 |
| The King of Fighters '98 Ultimate Match Final Edition | Type X2 | 2011 |

### Taito NESiCAxLive (17)
| Jeu | Année | État |
|---|---|---|
| Hyper Street Fighter II: The Anniversary Edition | 2014 | jouable, fin de combat lue pour le classement |
| Street Fighter III 3rd Strike: Fight for the Future | 2014 | jouable, son corrigé |
| Vampire Savior: The Lord of Vampire | 2014 | jouable |
| Street Fighter Zero 3 | 2014 | jouable |
| Rastan Saga | 2014 | jouable |
| Ikaruga | 2013 | jouable |
| Yatagarasu | 2013 | jouable |
| Akai Katana Shin | 2012 | jouable |
| En-Eins Perfektewelt | 2012 | jouable |
| The Rumble Fish 2 | 2012 | jouable |
| Aquapazza: Aquaplus Dream Match | 2011 | jouable |
| Chaos Code | 2011 | jouable |
| Chaos Breaker (version 2011) | 2011 | jouable, sans la musique MIDI |
| Raiden III | 2011 | jouable |
| Raiden IV | 2011 | jouable |
| Battle Fantasia | 2011 | jouable |
| Daemon Bride: Additional Gain | 2011 | jouable |

### Autres cartes Taito / ALL.Net (2)
| Jeu | Carte | Année | État |
|---|---|---|---|
| Senjin Aleste | ALL.Net P-ras Multi | 2019 | portage natif (Linux) lancé depuis l'application |
| Battle Gear 4 Tuned | Type X+ (TeknoParrot) | 2006 | Linux / Steam Deck |

### Sega Lindbergh (1)
| Jeu | Carte | Année |
|---|---|---|
| OutRun 2 SP SDX | Sega Lindbergh | 2006 |

### KONAMI (4, Linux / Steam Deck)
| Jeu | Année | État |
|---|---|---|
| GTI Club: Supermini Festa! | 2008 | via Arcade Loader, sans TeknoParrot |
| Silent Hill: The Arcade | 2007 | via Arcade Loader |
| Otomedius | 2008 | natif |
| Metal Gear Arcade | 2011 | ne fonctionne pas encore (clé de licence) |

### Neo-Geo MVS (47, Linux / Steam Deck, via neogecomp)
Art of Fighting 3, Andro Dunos, Blazing Star, Breakers, Breakers Revenge, Garou : Mark of the Wolves,
Kizuna Encounter, Magical Drop III, Metal Slug, Metal Slug 2, 3, 4, 5, Metal Slug X, Neo Drift Out,
Neo Turf Masters, Power Instinct Matrimelee, Pulstar, Rage of the Dragons, Samurai Shodown II,
Samurai Shodown V Special, Sengoku 3, Shock Troopers, SNK vs. Capcom SVC Chaos, Street Hoop,
Strikers 1945 Plus, Super Dodge Ball, Super Sidekicks, 2 et 3, The King of Fighters '94,
'94 Team Edit Edition, '95, '96, '97, '98, '99, 2000, 2001, 2002, 2003, The Last Blade, The Last Blade 2,
The Ultimate 11, Twinkle Star Sprites, Waku Waku 7, Windjammers.

### Hyper Neo-Geo 64 (3, Linux / Steam Deck, sous Wine)
| Jeu | Année |
|---|---|
| Samurai Shodown 64 | 1997 |
| Fatal Fury: Wild Ambition | 1998 |
| Samurai Shodown 64: Warriors Rage | 1998 |

Les jeux en ligne (lobby) : tous, sauf KONAMI. Les ROM, images disque et fichiers de jeu ne sont jamais fournis.

## Installer

Dans **[Releases](https://github.com/nnnns75/taito-x-x2-online-app/releases)** :

- `TypeX-Recomp-<version>-Linux-SteamOS.zip` : extraire, lancer `./installer-raccourci.sh` une fois
  (ajoute « Multi-Arcade Recomp » au menu), puis lancer depuis le menu ou `./typex-recomp.sh`.
  Mise à jour : remplacer l'ancien dossier ; bibliothèque et réglages sont conservés.
- `TypeX-Recomp-<version>-Windows.zip` : extraire (garder le dossier entier), lancer
  `Multi-Arcade Recomp.exe`. Les sections Neo-Geo et Hyper Neo-Geo 64 ne sont pas disponibles sous
  Windows (leurs lanceurs sont des scripts bash).

**Neo-Geo** : le paquet Linux contient `neogeo/` (lanceur `neo-run.sh`) ; installer les binaires de
[neogecomp](https://github.com/tmcleroy/neogecomp) dans `~/Applications/Neogecomp/` et fournir ses
ROM. **Hyper Neo-Geo 64** : `hng64/` (lanceur `hng-run.sh`), Wine / GE-Proton requis, recompilations
de nnnns75 à placer dans les dossiers indiqués par le LISEZMOI du paquet.

**OutRun 2 SP SDX** (dossier `outrun2/` des paquets, à garder hors du dossier de votre copie du jeu) :
- Linux / Steam Deck : installer GE-Proton, puis `./installer.sh <dossier de votre copie>` (télécharge
  environ 120 Mo d'outils, compile quelques minutes), et ajouter `outrun2/Local` à la bibliothèque.
- Windows : lancer `Build.cmd`, puis `Start.exe` (guide du recomp), et ajouter `outrun2\Local` à la bibliothèque.
- En ligne, chaque joueur a la 10.0.0 et son propre jeu construit.

Aucun jeu n'est fourni : chacun utilise ses propres copies (format TeknoParrot accepté pour Taito).
Le code généré à partir des jeux n'est jamais publié ici. Détails en français :
[LISEZMOI.md](LISEZMOI.md) ; nouveautés de chaque version : [CHANGELOG.md](CHANGELOG.md).

## Crédits

- **nnnns75** : cette version (lobby, serveur, jeu en ligne, classement, version Steam Deck et
  Windows, nouveaux jeux, sections Neo-Geo et Hyper Neo-Geo 64, effets vidéo, application) et les
  recompilations Hyper Neo-Geo 64.
- **PabloVSouza** et les contributeurs de [typex2-recomp](https://github.com/PabloVSouza/typex2-recomp) :
  le recompilateur, le lecteur et le launcher d'origine.
- **davidptrssvea** et [OutRun-2-SP-SDX-Recomp](https://github.com/davidptrssvea/OutRun-2-SP-SDX-Recomp) (fondé sur
  lindberghrecomp et lindbergh-recomp-ports) : la recompilation d'OutRun 2 SP SDX.
- **tmcleroy** et [neogecomp](https://github.com/tmcleroy/neogecomp) (GPL-3.0) : les recompilations
  statiques Neo-Geo MVS utilisées par la section Neo-Geo.
- Pochettes Neo-Geo : [libretro-thumbnails](https://github.com/libretro-thumbnails/SNK_-_Neo_Geo).

---

# Projet d'origine : typex2-recomp

*Le texte ci-dessous est celui du projet d'origine (en anglais) ; ses liens de téléchargement,
Discord et tickets concernent le projet d'origine.*

Taito's Type X boards are Windows PCs inside arcade cabinets, so their games
are Windows programs. typex2-recomp is **not an emulator**: it translates each
game's code ahead of time into native code for your device, and supplies
what the game expects from Windows, Direct3D, its sound and the cabinet's
controls. The result runs at full speed on a budget Android tablet.

**How it differs from TeknoParrot.** TeknoParrot (and OpenParrot) run the
original Windows game on a Windows PC, standing in for the cabinet's hardware
(I/O board, dongle, network service) around it. typex2-recomp rebuilds the
game itself: its code becomes native code for your device, and the project
supplies Windows and Direct3D too, so no Windows and no x86 processor are
needed. That's what lets these games run on an Android tablet, in RetroArch,
or on a Mac. The cost is that every game is ported one by one, so there are
far fewer of them than TeknoParrot supports; on a Windows PC, TeknoParrot
remains the broader choice. Both need your own copy of the games, and
TeknoParrot-format dumps work here.

**Bring your own games.** Nothing from the games is in this project or its
releases: you point the launcher at your own copy, and the recompiling
happens on your computer.

## Screenshots

Recompiled games running on a Mac (Metal); the same games run on Android and in RetroArch.

<table>
  <tr>
    <td align="center"><a href="docs/Game-KOF-XII.md"><img src="docs/images/kof12.jpg" width="280" alt="The King of Fighters XII"></a><br><sub>The King of Fighters XII</sub></td>
    <td align="center"><a href="docs/Game-KOF-XIII.md"><img src="docs/images/kof13.jpg" width="280" alt="The King of Fighters XIII"></a><br><sub>The King of Fighters XIII</sub></td>
    <td align="center"><a href="docs/Game-KOF-XIII-Climax.md"><img src="docs/images/kof13cl.jpg" width="280" alt="The King of Fighters XIII Climax"></a><br><sub>The King of Fighters XIII Climax</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/Game-SSF4-AE.md"><img src="docs/images/ssf4ae.jpg" width="280" alt="Super Street Fighter IV Arcade Edition"></a><br><sub>Super Street Fighter IV Arcade Edition</sub></td>
    <td align="center"><a href="docs/Game-BlazBlue-CS.md"><img src="docs/images/bbcs.jpg" width="280" alt="BlazBlue: Continuum Shift"></a><br><sub>BlazBlue: Continuum Shift</sub></td>
    <td align="center"><a href="docs/Game-BlazBlue-CT.md"><img src="docs/images/bbct.jpg" width="280" alt="BlazBlue: Calamity Trigger"></a><br><sub>BlazBlue: Calamity Trigger</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/Game-KOF-98-UM.md"><img src="docs/images/kof98um.jpg" width="280" alt="The King of Fighters '98 Ultimate Match"></a><br><sub>The King of Fighters '98 Ultimate Match</sub></td>
    <td align="center"><a href="docs/Game-KOF-MI-Regulation-A.md"><img src="docs/images/kofmira.jpg" width="280" alt="KOF Maximum Impact Regulation A"></a><br><sub>KOF Maximum Impact Regulation A</sub></td>
    <td align="center"><a href="docs/Game-Samurai-Shodown-EoD.md"><img src="docs/images/sse.jpg" width="280" alt="Samurai Shodown: Edge of Destiny"></a><br><sub>Samurai Shodown: Edge of Destiny</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/Game-Gouketsuji-Matsuri.md"><img src="docs/images/goketsuji.jpg" width="280" alt="Gouketsuji Ichizoku Matsuri Senzo Kuyou"></a><br><sub>Gouketsuji Ichizoku Matsuri Senzo Kuyou</sub></td>
    <td align="center"><a href="docs/Game-KOF-2002-UM.md"><img src="docs/images/kof2002um.jpg" width="280" alt="The King of Fighters 2002 Unlimited Match"></a><br><sub>The King of Fighters 2002 Unlimited Match</sub></td>
    <td align="center"><a href="docs/Game-KOF-98-UM-FE.md"><img src="docs/images/kof98umfe.jpg" width="280" alt="The King of Fighters '98 Ultimate Match Final Edition"></a><br><sub>The King of Fighters '98 Ultimate Match Final Edition</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/Game-Chaos-Breaker.md"><img src="docs/images/chaosbreaker.jpg" width="280" alt="Chaos Breaker"></a><br><sub>Chaos Breaker</sub></td>
    <td align="center"><a href="docs/Launcher.md"><img src="docs/images/launcher-library.jpg" width="280" alt="The launcher's library"></a><br><sub>The launcher</sub></td>
  </tr>
</table>

## Games

| Game | Android | macOS | |
|---|---|---|---|
| The King of Fighters XII | ✅ | ✅ | [page](docs/Game-KOF-XII.md) |
| The King of Fighters XIII | ✅ | ✅ | [page](docs/Game-KOF-XIII.md) |
| The King of Fighters XIII Climax | ✅ | ✅ | [page](docs/Game-KOF-XIII-Climax.md) |
| Super Street Fighter IV Arcade Edition | ✅ | ✅ | [page](docs/Game-SSF4-AE.md) |
| BlazBlue: Continuum Shift | ✅ | ✅ | [page](docs/Game-BlazBlue-CS.md) |
| BlazBlue: Calamity Trigger | ✅ | ✅ | [page](docs/Game-BlazBlue-CT.md) |
| The King of Fighters '98 Ultimate Match | ✅ | ✅ | [page](docs/Game-KOF-98-UM.md) |
| The King of Fighters Maximum Impact Regulation A | fights tested (scripted) | ✅ | [page](docs/Game-KOF-MI-Regulation-A.md) |
| Samurai Shodown: Edge of Destiny | fights run, 60 fps (SD mode) | arcade runs (scripted) | [page](docs/Game-Samurai-Shodown-EoD.md) |
| Gouketsuji Ichizoku Matsuri Senzo Kuyou | fights at 60 fps (scripted) | ✅ | [page](docs/Game-Gouketsuji-Matsuri.md) |
| The King of Fighters 2002 Unlimited Match | fights at 60 fps (scripted) | ✅ | [page](docs/Game-KOF-2002-UM.md) |
| The King of Fighters '98 Ultimate Match Final Edition | fights at 60 fps (scripted) | ✅ | [page](docs/Game-KOF-98-UM-FE.md) |
| Chaos Breaker | fights at 60 fps (scripted) | ✅ | [page](docs/Game-Chaos-Breaker.md) |

✅ playable start to finish. Android is tested on a Samsung Galaxy Tab A11
(Helio G99, Mali-G57), where these games run at 60 fps. The status of every
Type X / X2 game, including the ones not supported yet:
[Game status](docs/Game-Status.md); what doesn't work yet: [Known issues](docs/Known-Issues.md).

## Platforms

- **Android:** in RetroArch (one core with all your games) or as a standalone
  app that ES-DE can launch. **Requires Vulkan 1.3** (most devices from 2022
  on, with Android 13 or later). Rendered with Vulkan,
  with on-screen touch controls when no pad is connected.
- **macOS** on Apple Silicon: games play right in the launcher, rendered with
  Metal.
- **Linux and Windows:** the launcher runs there and builds the Android
  exports, and games play in it too, but development happens on a Mac, so
  this is barely tested. On Windows, a player has played BlazBlue: Calamity
  Trigger ([#6](https://github.com/PabloVSouza/typex2-recomp/issues/6)); the
  other games, and Linux, are untested. If you try them, please report how
  it went, working or not, in [GitHub issues](https://github.com/PabloVSouza/typex2-recomp/issues)
  or on [Discord](https://discord.gg/bEQYMsEe9A).

## Getting started

1. **Download the launcher** from the
   [releases page](https://github.com/PabloVSouza/typex2-recomp/releases):
   `.dmg` (macOS on Apple Silicon), `.AppImage` / `.deb` (Linux, glibc 2.39+, as on Ubuntu
   24.04), `.msi` / setup `.exe` (Windows). The apps aren't signed yet:
   on macOS allow it once in System Settings → Privacy & Security ("Open
   Anyway"); on Windows choose SmartScreen's "More info" → "Run anyway".
2. **Add your games:** each game's folder, the one with its `game.exe`. The
   launcher recognises the game from it.
3. **Play or export:**
   - On a Mac, press Play: the launcher recompiles the game the first time
     (a few minutes), then starts it.
   - For Android, install the **Type X2 app** from the releases page and
     export **game packs** for it, or export the **RetroArch core**, with
     the games you choose; Send to device puts either on the device:
     [Android and RetroArch](docs/Android-and-RetroArch.md).

The launcher downloads the build tools it needs (clang, CMake, Ninja, the
Android NDK) into its own folder: [Launcher](docs/Launcher.md).

## Controls

Gamepads and arcade sticks work out of the box, with a layout per game that
matches its arcade panel (four buttons for KOF and BlazBlue, six for Street
Fighter). Hold Select / Back for the game's test menu. Custom layouts and
keyboard keys: [Controls](docs/Controls.md).

Save states work in the standalone app (F5 / F7) and in RetroArch, on the
screen they were saved on, until the game is closed:
[Save states](docs/Save-States.md).

## Documentation

Everything is in [`docs/`](docs/Home.md), also published as the
[wiki](https://github.com/PabloVSouza/typex2-recomp/wiki):

- [Android and RetroArch](docs/Android-and-RetroArch.md): installing the core
  and the app, ES-DE, settings.
- [Controls](docs/Controls.md) · [Launcher](docs/Launcher.md) ·
  [Game status](docs/Game-Status.md) · [Known issues](docs/Known-Issues.md) ·
  a page per game.
- For developers: [Building from source](docs/Building.md),
  [Architecture](docs/Architecture.md),
  [Porting a game](docs/Porting-a-Game.md), [Debugging](docs/Debugging.md),
  [Hardware](docs/Hardware.md), and the [progress log](docs/Progress-Log.md).

What changed in each release: [CHANGELOG.md](CHANGELOG.md).

## Community and help

- **Discord:** [discord.gg/bEQYMsEe9A](https://discord.gg/bEQYMsEe9A): help in
  #support, bug reports, performance results and stick layouts.
- **Bugs and ideas:**
  [GitHub issues](https://github.com/PabloVSouza/typex2-recomp/issues).
  Please include your device, how you run it (RetroArch, the app, the
  launcher), the game, and the log.
- **Contributing:** start with [Building from source](docs/Building.md) and
  [`CLAUDE.md`](CLAUDE.md), the project's working rules.

## Legal

typex2-recomp is an independent fan project. It is not affiliated with or
endorsed by Taito, SNK, Capcom or Arc System Works, and contains no game code
or assets (the screenshots show the games running in it). Game names and trademarks belong to their owners. Please own the
games you play.

## License

[GPL-3.0-or-later](LICENSE). The libraries the builds include keep their own
licenses: [THIRD-PARTY.md](THIRD-PARTY.md). Game files and recompiled game code
are never part of this project or its releases.
