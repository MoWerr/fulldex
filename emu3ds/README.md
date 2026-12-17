# FullDex 3DS Emulator

Play (Emulator) for the 3DS games on Windows and Linux: a small player around Azahar's libretro core.
FullDex starts it the way it starts the 3DS games' own programs (`n3ds.h` `PlayEmulator`), from `3ds/emulator`.
It is for players who would rather play now than build the game first, and for games not built yet. The Switch
does not get it: its 3DS games are always built.

- `main.cpp`: the player. One window (OpenGL 4.3), the screens as FullDex sets them (one screen by default; F1 for the
  others), the player's save kept the same as FullDex's copy (the newer one wins, the old one kept as
  `.before-emulator`), save states in FullDex's states folder (F2 save, F4 load), Gateway cheats, and the free camera.
- `patch_azahar.py`: FullDex's changes to Azahar: the free camera in the libretro core (`fulldex_set_freecam`, set by
  the player instead of Azahar's RPC server) and cheats from the frontend (`retro_cheat_set`).
- `build.sh windows|linux`: Azahar's pinned release built with those changes, and the player, into `build-emu3ds/`.

Controls: as FullDex's own (Nintendo's button places), left stick the circle pad, ZR held fast forward, L3 swaps the
screens, the right stick turns and tilts the free camera (low behind the player, no swing), R3 puts it back,
Esc quits. Keyboard: arrows, X/Z/S/A for A/B/X/Y, Q/W for L/R, Enter Start, Space fast forward, C free camera,
F11 full screen.

Tests: `--shot <file> --shot-at <s>`, `--shot2`, `--cam yaw,pitch,at`, `--press "12:A,14:START"`, `--quit-at <s>`,
`--log <file>`, `--mute`.

Azahar (https://github.com/azahar-emu/azahar) is GPL v3, as FullDex; its licence goes with the files as
`LICENSE-Azahar.txt`.
