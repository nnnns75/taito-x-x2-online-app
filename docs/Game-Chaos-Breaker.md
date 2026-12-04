# Chaos Breaker

![Chaos Breaker, running in typex2-recomp](images/chaosbreaker.jpg)

| | |
|---|---|
| Board | Type X (Taito, 2004; this build: version 2.02A, 2004/12/07) |
| `games/` id | `chaosbreaker` |
| Status | **Playable** on macOS: attract mode, coin / start, How to Play, character and order select, fights, the test menu. The Android app (Vulkan) runs a scripted fight at 60 fps on the test tablet (about 2.5 ms of game work a frame); RetroArch not tested yet. Not played by hand yet. |
| Executable | `game.exe` (the `dinput8.dll` and `Detoured.dll` some dumps carry are ignored) |

## Controls

Four buttons, A B C D (weak, medium and strong attack, blow), on cabinet
SHOT1-4 in a row: the same panel as BlazBlue, so pads get BlazBlue's layout and
`X2_PAD` uses the button numbers 1-4. Helper attacks are A+B and B+C, items C+D.
The test menu opens with the test switch (F2, or hold Select).
[Controls](Controls.md).

## What it needed

Very little: the first game from Taito's own engine, and the oldest one here.

- **Direct3D 8**, as KOF Maximum Impact Regulation A: the D3D8 interfaces run
  over the D3D9 ones.
- **JVS on COM2**: a SEGA-type I/O board, as the other Type X games.
- **Two Win32 calls:** `SystemParametersInfoA` (the desktop work area) and
  `SearchPathA` (finding its own files).
