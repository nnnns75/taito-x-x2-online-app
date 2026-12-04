# CLAUDE.md

Guidance for AI coding agents (Claude Code, Codex, ...) working in this
repository. `AGENTS.md` is a symlink to this file. The README is for players; for
developers read `docs/Building.md` (build steps), `docs/Architecture.md` and the
full list of `X2_*` switches in `docs/Debugging.md#switches`.

## What this is

Static recompilation of Taito Type X and Type X2 arcade games (x86 Windows XP PCs) to
native code for macOS and Android: `x2recomp` lifts `game.exe` (or `launcher.exe`) to C, the C
runtime provides memory, threads, Win32 / D3D9 / D3DX / DirectSound /
DirectShow, a JVS I/O board and renderers (Metal by default on macOS, Vulkan on
Android, OpenGL / GLES as the fallback for devices without Vulkan 1.3). Front ends: a standalone SDL3 player
(macOS; on Android inside the Type X2 app, the launcher built with Tauri, which also ES-DE
launches) and a libretro core holding every game. The Android app holds no game code: each
game comes as a pack (`x2-<size>-<entry>.so`) built on a computer.

| Game | `games/<id>` | State |
|---|---|---|
| The King of Fighters XII | `kof12` | playable (macOS, Android standalone + RetroArch) |
| The King of Fighters XIII | `kof13` | playable |
| The King of Fighters XIII Climax | `kof13cl` | playable; Android: 60 fps in fights on every stage tested (since link-time optimisation) |
| Super Street Fighter IV Arcade Edition | `ssf4ae` | playable; 60 fps on the test tablet with Vulkan (GL: a few stages 50-55 fps) |
| BlazBlue Continuum Shift | `bbcs` | playable (macOS, RetroArch on Android): movie, arcade, versus; fights 60 fps on the tablet |
| BlazBlue Calamity Trigger | `bbct` | playable (macOS, RetroArch on Android at 60 fps); ~0.25 s load pause at fight start |
| The King of Fighters '98 Ultimate Match (Type X) | `kof98um` | playable (macOS, RetroArch on Android at 60 fps); fixed-function D3D9, palettized sprites |
| The King of Fighters Maximum Impact Regulation A | `kofmira` | playable on macOS (D3D8 over D3D9, DirectDraw overlay movie, MSVCR80 HLE); Android: attract mode and scripted fights at 60 fps |
| Samurai Shodown: Edge of Destiny | `sse` | fights run on macOS and Android (HD mode from the JVS feature list order, `.X` stage meshes, toon shading, shadow maps); in the launcher; Android runs it in SD (`X2_HD`) at 60 fps |
| Gouketsuji Ichizoku Matsuri Senzo Kuyou | `goketsuji` | playable on macOS (NESiCAxLive build: iDmacDrv32 I/O board, ID3DXSprite / ID3DXFont, setjmp / longjmp task exits, Shift-JIS); Android app and RetroArch: scripted fights at 60 fps (backbuffer at 1x, the core's replay thread, its frame limiter off in the core); not played by hand yet |
| The King of Fighters 2002 Unlimited Match | `kof2002um` | playable on macOS (NESiCAxLive: an emulated nesys client on its pipe, the NESiCA card reader on JVS, Shift-JIS); Android app and RetroArch: scripted fights at 60 fps; not played by hand yet |
| The King of Fighters '98 Ultimate Match Final Edition | `kof98umfe` | playable on macOS (NESiCAxLive like KOF 2002 UM: same I/O, nesys client and Shift-JIS; D3DX reads BMP logos); Android app: scripted fights at 60 fps (RetroArch not tested); not played by hand yet |
| Chaos Breaker | `chaosbreaker` | playable on macOS (Type X, 2004, Taito's own engine: D3D8 over D3D9 as KOF MI RA, JVS on COM2, BlazBlue's A-D panel); Android app: scripted fights at 60 fps (RetroArch not tested); not played by hand yet |

Every game in the maintainer's collection is playable except Samurai Shodown: Edge of Destiny, in progress.

Documentation lives in `docs/` (also published as the GitHub wiki by
`tools/wiki_sync.sh`): `docs/Game-Status.md` tracks every Type X / X2 game,
each supported game has a `docs/Game-*.md` page, and `docs/Progress-Log.md`
gets an entry per milestone. Update them with the README.

## Hard rules

* **No Python.** Anywhere in the repo, helper scripts included (shell is fine
  for throwaway scripts). The recompiler and tools are C++20, the runtime C;
  the launcher (`launcher/`) is Tauri: Rust and TypeScript.
* **License: GPL-3.0-or-later** (`LICENSE`). A new dependency must be
  GPL-compatible and gets a row in `THIRD-PARTY.md`.
* **Nothing copyrighted in git.** Game executables, assets, dumps and generated
  code (`games/*/gen/`, gitignored) never get committed. Screenshots of the
  games running are fine in the docs and README (`docs/images/`).
* **Commit after each verified milestone and push right after** (origin on
  GitHub; the maintainer wants the remote current). End commit messages with
  the co-author line the session gives you. CI (`.github/workflows/ci.yml`:
  Linux, macOS, Windows builds) runs only for release tags (and by hand:
  `gh workflow run CI`), not on every push; it must be green for each
  release: check `gh run list` after pushing the tag.
* **Versions and releases:** one version everywhere (`tools/version.sh`; CI
  checks the files agree). User-visible changes go under a new top section of
  `CHANGELOG.md` as they land; a release is `tools/version.sh set X.Y.Z`, the
  section dated, a commit, then the tag `vX.Y.Z` pushed (the release workflow
  checks tag = version and publishes). Tag only when the maintainer asks.
  Known issues never go in `CHANGELOG.md`: they live in
  `docs/Known-Issues.md` (with the game pages), which the release notes and
  the Discord post link to; keep it current as issues are found and fixed.
* **The three renderers keep the same features.** Metal, Vulkan and OpenGL /
  GLES (the fallback for older Android devices and the macOS RetroArch core):
  a rendering feature or fix goes into all three in the same change and is
  checked on each (`X2_RENDERER=gl` / `metal` / `vulkan`). Performance may
  differ between them; what they draw and support may not.
* **Never write into the user's game folders** (debug dumps, logs, test
  files). Use `$TMPDIR` / `/tmp` or the session scratchpad. The games' own
  saves (`sv/`, `Ranking/`, ...) are the exception: the game writes them.
* **Run automated tests without audio**: `SDL_AUDIO_DRIVER=dummy`, plus
  `X2_NOPRESENT=1` for headless runs.
* **Keep the docs current** with every user-visible change: the README (for
  players: games table, platforms, getting started), `docs/` (game status,
  the game's page, `Debugging.md#switches` for new `X2_*` switches,
  `Building.md`, progress log), this file when a rule, game status or
  workflow changes, and `CHANGELOG.md`; then run `tools/wiki_sync.sh`.

## Layout

* `recompiler/src/`: `discover.cpp` (recursive-descent function discovery),
  `lift.cpp` (x86 → C, native signature matches), `main.cpp`. Output per game
  in `games/<id>/gen/` (+ `report.txt` with unsupported instructions).
* `runtime/src/`: `loader.c` (PE + import binding; `hle_modules[]` maps DLL
  names to HLE tables), `thread.c`, `hle/*.c` (one file per DLL family),
  `gfx/` (`gfx_record.c` recording shared by the backends, `gfx_gl*.c` GL and
  `gfx_metal.m` Metal and `gfx_vk.c` Vulkan backends, `gfx_texconv.c` DXT / 16-bit
  conversions, `sm3_glsl.c` bytecode → GLSL / MSL / Vulkan GLSL, `hlsl_glsl.c`
  HLSL → GLSL, `d3dasm.c` shader assembly, `ffp.c` fixed-function pipeline as
  generated shaders), `jvs.c` + `padmap.c` (inputs),
  `platform_sdl.c` / `platform_libretro.c` (front ends; the core runs each
  game after the first in a fresh instance of its library), `heap.c` (the
  core's heap on ELF, releasable at unload), `prof.c` (profiler),
  `savestate.c` (save states: threads stop at reproducible points, guest
  memory and runtime state; loads only into the same call chains, same run).
* `runtime/CMakeLists.txt`: one target per `games/*/gen`; the game's label
  is set in the `if(game STREQUAL ...)` chain.
* `tools/`: `arc`, `kofarc`, `lifttest` (Unicorn differential tests of the
  lifter), `retro_host`, the FFmpeg cross-build (`tools/android`), ES-DE and libretro files.
* `launcher/`: the desktop app and the Android app (Tauri 2, React, Tailwind, shadcn/ui).
  Android: `src-tauri/gen/android` (committed; Tauri rewrites `app/build.gradle.kts` on each
  build, so our Gradle settings live in the root `build.gradle.kts`: SDL's activity and the
  runtime's `x2app` output from `build-android/app`, `.dev` debug builds, release signing),
  `src-tauri/src/android.rs` (ROMs folder library, packs, `x2.env`, Play through JNI).
  `src-tauri/src/`: `games.rs` (supported games, identified by PE image size +
  entry; add new games there too), `recomp.rs` (build jobs: x2recomp, the game
  library for `x2-player`, CMake exports), `toolchain.rs` (pinned tool
  downloads), `kit.rs` (finds x2recomp / x2-player / sources: checkout or
  bundled `kit/`). `examples/cli.rs` runs the jobs from the console.
  `runtime/include/sdkless/` stands in for the C headers when the downloaded
  clang compiles without an OS SDK; a game library is linked as a bundle against
  `x2-player` on macOS.
  Front end (`src/`): one component per file, `@/` imports, an `index.ts` per
  folder, TanStack Query for backend data, Zustand for client state, every
  text in i18n (`src/i18n/locales/en.json` is the typed reference; 9 languages).
  Details in `docs/Launcher.md#front-end-conventions`; `npm run check` before
  committing.

## Adding a game

1. `build/recompiler/x2recomp "<game dir>/game.exe" games/<id>/gen`, check
   `report.txt` (data misread as code shows up as `outsb`/`insd`/`aas`:
   harmless).
2. Add the label in `runtime/CMakeLists.txt`, `cmake -S . -B build`,
   `cmake --build build --target x2-<id>`.
3. Run headless from the game folder:
   `SDL_AUDIO_DRIVER=dummy X2_NOPRESENT=1 X2_SHOT=300,600 X2_SHOT_PATH=$TMPDIR/s.png build/x2-<id> .`
   `-vv` lists unimplemented imports ("unimplemented import DLL!Name"); the
   first call to one is fatal and names the caller.
4. Implement missing imports in the matching `runtime/src/hle/*.c` table.
   A new DLL version (e.g. `d3dx9_31.dll`) is an alias in `hle_modules[]`
   (`loader.c`) and `fake_modules[]` (`hle/k32_misc.c`).
5. Find the cabinet button layout in the game's test menu INPUT TEST
   (`X2_INPUT=900:t,910:-,...` scripts the test switch and buttons) and
   document the `X2_PAD` line in `docs/Controls.md`.
6. Regression-check the other games (attract mode at least) before
   committing.
7. Add it to the launcher: `launcher/src-tauri/src/games.rs` (size and entry
   are the 2nd and 3rd values of `x2_image` in `gen/table.c`), and to
   `src/lib/mockApi.ts` for the browser preview.

## Debugging methods that worked

* Regenerate every game's `gen/` after any recompiler change.
* Stack imbalance / wrong calling convention: instrument the generated C
  with esp checks per call.
* Lifter changes: `tools/lifttest` against Unicorn.
* EFLAGS are C locals: callees whose flags are read by the caller (MSVC CRT
  x87 helpers) are found by `Lifter::analyze_flag_exports`; symptom of a
  miss is procedurally generated textures turning into hard 0/255 grids.
  The reverse (a function reading flags its caller set: MSVC `/RTC`
  `_RTC_CheckEsp`, mid-function entry points) is handled by flag importers in
  the same pass. An `/RTC` build failing a check ends in `failwithmessage` →
  DebugBreak; look at what the check compares before blaming the HLE.
* Before guessing at an I/O protocol, follow the game's own code: which
  thread writes the serial port, what it waits for (BlazBlue CT's I/O thread
  suspends itself every frame and the main thread resumes it), and what the
  reply parser accepts.
* ARM memory ordering: guests rely on x86 TSO (spinlocks released with plain
  stores); see `X2_TSO` in `docs/Debugging.md#switches`.
* GPU / pacing work on Android: measure with `X2_AB` + `X2_AB_TEST` (both
  variants in one run: the games pick random stages, separate runs are not
  comparable), `X2_GPUTIME`, `X2_PACELOG`, `X2_PROF`, `X2_CSPROF`.
* Tooling caution: `perl -0pi s|..|..|` with `|` or `.` in the pattern has
  inserted text at the top of files (several times); use an editor tool, or
  `sed` on single lines, and check `git diff` afterwards. The interactive
  shell's `grep` can print nothing on large binary-laced logs: use
  `/usr/bin/grep -a`.
* Stalled worker threads (no sound, a loader that never finishes): `X2_BT`
  backtraces, then resolve the import they sit in via `gen/table.c`.
  Windows semantics matter exactly: self-suspend + ResumeThread handshakes
  (BlazBlue CT), `PulseEvent` releasing current waiters (KOF '98 UM's sound).
* Geometry missing or misplaced: log a few vertices and the constants the
  vertex shader reads. Pre-transformed (XYZRHW) vertices bypass the vertex
  shader in D3D9 even when one is bound.
* Screenshot comparisons across builds: run the same build twice first;
  attract-mode frames with movies or timed fades are not deterministic.
* Blinking on the tablet: `adb shell screenrecord`, extract the frames
  (ffmpeg), and look for A-B-A (frame i+1 differs from i, i+2 matches i) with
  `imgdiff`. If `X2_DRAWLOG=<a>-<b>` shows the same commands every frame, it is
  GPU synchronisation: on a tile GPU two render passes on one target need a
  barrier even without a layout change (Vulkan: `stored` in `gfx_vk.c`; DXT
  decode passes too). BlazBlue CT picks its stage at random: retry until one
  that shows the bug comes up.
* Never pipe `x2recomp` into `head`: SIGPIPE kills it halfway and leaves a
  `gen/` whose `funcs.h` and `table.c` disagree (undeclared `f_xxxxxxxx`).
* A renderer backend against GL: the same regression frames with both
  (`X2_RENDERER=gl` against the default: Metal on macOS, Vulkan on Android),
  compared pixel by pixel; movie and fade frames vary between runs. When one pass goes wrong,
  `X2_DUMPTEX=<id>@<frame>` its inputs and output on both, then reproduce the
  shader in a small offline harness. Metal compiler warnings are errors in
  `shadertest`: a macro once rewrote `[[texture(n)]]` attributes into ignored
  ones, which silently renumbered texture slots.
* Shader translator changes: dump every shader of every game once
  (`X2_SHADER_DUMP=<dir>` while running them), then `build/tools/shadertest`
  translates the whole set offline: GLSL output must stay byte-identical
  (`diff -r` against a run of the old translator), MSL must pass the Metal
  compiler. Faster and stricter than screenshots.
* First-play shader stalls: macOS caches Metal libraries by exact source, so
  measure with `X2_MTL_COLD=1 X2_PACELOG=1` (empty-cache behaviour). Compile
  time is mostly fixed cost per library (stdlib, sample() templates): keep the
  MSL prelude pruned and shaders batched (`gfx_metal.m`).
* Compiled D3DX effects: `build/tools/fxdump [-v] game.exe` lists every
  embedded effect (parameters, passes, states, shader constant tables,
  preshaders). Shader bytecode may contain comments with their own END token
  (preshaders), so never scan for END without skipping comments.
* Code reached only through tables the scan misses shows up as "jump to
  unknown guest address": find who stores the address (e.g. MSVC CRT x87
  `_trandisp` descriptors, handled in `discover.cpp`), teach discovery the
  pattern, or pass `--entry 0xADDR`.
* Black screen with draws happening: check `X2_DRAWLOG=<frame>` for an empty
  vertex shader body, the target pixel after each draw, and whether the game
  copies its scene with `StretchRect`.
* Load hitches on the tablet: `X2_PACELOG=1` shows "guest work max" (game
  thread) vs "replay max" (renderer); `X2_PROF=2` plus
  `profsym`-style symbolisation against `build-android/*.so.sym` names the hot
  functions. Hot guest routines can become natives (`lift.cpp` native_sigs,
  `natives.c`); verify them with pixel-identical screenshots of a
  deterministic screen (title, character select).
* A "host fault ... at 0x0" in a Java thread (e.g. `queued-work-looper`) on
  Android is ART's implicit null check, not a crash: the handler in `boot.c`
  only reports faults whose pc is in our module or a guest thread.
* The tablet runs throttled while locked or asleep (`mWakefulness=Dozing`):
  check `dumpsys window | grep isKeyguardShowing` before measuring, and raise
  `settings system screen_off_timeout` for long runs (restore it after).
* `X2_INPUT` drives player 2 with upper-case keys (C S U D L R A B X Y), e.g.
  to test versus mode.
* A scripted run only proves what it reached: check with screenshots along
  the way (`X2_SHOT=<f1>,<f2>,...`) that it gets to a real fight (round
  timer, health bars) before measuring "fights". KOF MI needs three
  characters, each with A then a colour (A), moving right between them, then
  the order screen with A, B, C: `1500:c 1700:s 2100:a 2250:a 2400:r 2450:a
  2600:a 2750:r 2800:a 2950:a 3300:a 3450:b 3600:c` (each released 6 frames
  later); the fight starts near frame 4400. Games that pick their stage at
  random (KOF XIII / Climax, SSF4, BlazBlue) can differ by 3x in load from
  one stage to another: identify the stage in each run's screenshot before
  comparing two runs, or the comparison measures the stage.

## Android test device

The maintainer tests on an Apple M3 Pro Mac and a Samsung Galaxy Tab A11
(SM-X130, 8 GB / 128 GB: Helio G99, Mali-G57 MC2, no
S3TC, 2 big + 6 little cores, Android 16) with RetroArch
(`com.retroarch.aarch64`, video driver `gl` with driver switching on: our core
switches it to `vulkan`, the default renderer on Android) and ES-DE
(`org.es_de.frontend`). Games live in
`/storage/emulated/0/ROMs/arcade/<Game>.x2/`.

* adb is over Wi-Fi (wireless debugging); the port changes, ask the user
  for `ip:port` when `adb devices` is empty.
* The app: `cmake --build build-android --target x2app packs`, then in `launcher/`
  `npx tauri android build --debug --apk --target aarch64` (ANDROID_HOME, NDK_HOME) and
  `adb install -r src-tauri/gen/android/app/build/outputs/apk/universal/debug/app-universal-debug.apk`
  (`com.typex2.recomp.dev`). Packs: `cli send android-packs <serial> build-android/packs/x2-*.so`,
  or push to `/sdcard/TypeX2/packs`; the app installs them when its library loads.
  Packs carry the runtime (HLE, renderers): after a runtime change rebuild `packs` and push
  them; rebuilding `x2app` only changes the launcher library.
* Installing the core: push `build-android/typex2_libretro_android.so` to
  `/storage/emulated/0/RetroArch/downloads/`, then in RetroArch tap
  Load Core → Install or Restore a Core → the file (taps work, key events
  don't). Force-stop RetroArch and bring ES-DE back afterwards.
* Screenshots are black while the device is locked
  (`dumpsys window | grep isKeyguardShowing`), and install taps miss: wake
  and unlock first (`input keyevent KEYCODE_WAKEUP`, swipe up). RetroArch may
  open in portrait or landscape: look at a screenshot before tapping.
* Testing inside one RetroArch session (switching games): start it with a
  copy of its config in `/sdcard/Download/x2test` (`-e CONFIGFILE`) with
  `input_overlay_enable` on (the overlay's RetroArch button opens the
  Quick Menu; key events and network commands don't reach it) and
  `quit_on_close_content = "0"` (the user's config quits on close), then
  play games from Playlists → History by taps. A second launch intent
  while RetroArch runs crashes RetroArch itself.
* The user plays the test and says "check": then read `adb logcat -d`
  (tag `x2`). Put temporary switches (`X2_PACELOG=1`, ...) in the game's
  `x2.env` and restore it afterwards (normally `X2_FPS=1` + the `X2_PAD`
  line).
* The user's stick is 8-button with L1 / L2 leading each row; 6-button games
  (SSF4) use `X2_PAD=l1=123,west=1,north=2,r1=3,l2=456,south=4,east=5,r2=6`;
  BlazBlue `X2_PAD=l1=1,west=2,north=3,r1=123,l2=4,south=23,east=12,r2=1234`;
  KOF (A C over B D) `X2_PAD=l1=a,west=c,north=cd,r1=bcd,l2=b,south=d,east=ab,r2=abc`.

## Style and lint

* `.clang-format` (LLVM base, 4 spaces, 120 columns) applies to new and
  changed lines only: `tools/lint.sh format` checks them, `tools/lint.sh fix`
  applies it. Don't reformat untouched code (the existing code is denser than
  any preset; a mass reformat would bury history).
* `.clang-tidy` holds bug-finding checks only (`bugprone`, `clang-analyzer`,
  `performance`): `tools/lint.sh tidy [files]` after `cmake -S . -B build`.
  New code should add no findings.
* Builds use `-Wall -Wextra`; new code should add no warnings. Generated
  code (`games/*/gen`) is built with `-w` and never linted or formatted.
* `.editorconfig`: UTF-8, LF, 4 spaces (2 in CMake / Markdown / XML).
* Match the surrounding code: C11 runtime, 4-space indent, short comments
  that say why. HLE functions are `static void Name(X2Cpu *c)` reading
  `ARG(n)` and returning with `RET(v)`, listed with their stdcall argument
  count in the module's `X2Hle` table.
* The runtime's threads start with `x2_spawn`, not `pthread_create`: a
  closed libretro session parks its own threads and tells them from the
  frontend's.
* Log once per unusual event with `x2_log`; verbose detail behind
  `X2_TRACE` / `-vv`.
* New debugging switches are environment variables named `X2_*`, read once,
  and documented in the table in `docs/Debugging.md#switches`.
