# The King of Fighters '98 Ultimate Match Final Edition

![The King of Fighters '98 Ultimate Match Final Edition, running in typex2-recomp](images/kof98umfe.jpg)

| | |
|---|---|
| Board | Type X2, NESiCAxLive (SNK Playmore, 2011; this build: version 1.10, 2011/11/25) |
| `games/` id | `kof98umfe` |
| Status | **Playable** on macOS: attract mode, coin / start, the NESiCA prompt, How to Play, mode, member and order select, fights, the test menu. The Android app (Vulkan) runs a scripted fight at 60 fps on the test tablet (about 3 ms of game work a frame); RetroArch not tested yet. Not played by hand yet. |
| Executable | `game.exe` (TeknoParrot-format dumps work: the extra files in the folder are ignored) |

## Controls

The test menu's INPUT SETTING puts light / strong punch on cabinet buttons A
and B and light / strong kick on D and E (INPUT TEST shows A-F on SHOT1-6):
KOF XII's layout (SHOT1 SHOT2 over SHOT4 SHOT5), so pads get the KOF layout and
`X2_PAD`'s letters a-d work as in the other KOF games. The test menu opens with
the test switch (F2, or hold Select). [Controls](Controls.md).

## What it needed

Almost nothing new: the game is built like KOF 2002 UM and uses the same
pieces.

- **I/O.** Controls come from Taito's FAST I/O board (`iDmacDrv32.dll`, as
  Goketsuji and KOF 2002 UM); the JVS device on COM2 is the NESiCA card reader
  (no card). The NESiCAxLive client pipe is KOF 2002 UM's (`hle/nesys.c`).
- **Shift-JIS.** The NESiCA prompt and the test menu are Japanese text drawn
  with `GetGlyphOutlineA`: the game runs with code page 932, like the other
  NESiCAxLive games.
- **BMP files in D3DX.** The logo screens are 24-bit BMPs loaded with
  `D3DXCreateTextureFromFileExA`, which read only DDS and PNG. The game adds
  each loaded texture to a list without checking the result, so a failed load
  put a stale pointer there (a palette texture), released twice when the attract
  mode loops: a crash after about two minutes. D3DX now reads uncompressed BMPs
  (8, 24 and 32 bits). KOF 2002 UM loads the same files and had the same crash.

## Known issues

- Not played by hand yet; on member select, scripted presses shorter than about
  10 frames were missed (longer ones work): check quick taps when it is played.
