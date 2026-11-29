# Doom for Bench OS

The [doomgeneric](https://github.com/ozkl/doomgeneric) engine running as a Bench OS application on
the M5Stack Tab5: full screen by default (the desktop steps aside and the sensors and data
recorder pause until you're done), or in a window.

GPL-2.0: the engine's licence is in [doomgeneric/LICENSE](doomgeneric/LICENSE); the Bench OS layer
in `bench/` is GPL-2.0 too.

## Playing

1. Put a WAD in the microSD card's `doom` folder. [Freedoom](https://freedoom.github.io/)
   (BSD-licensed) works: `freedoom1.wad` or `freedoom2.wad` from its release zip. Doom's own
   `doom1.wad` (shareware), `doom.wad` or `doom2.wad` work too. None is included here.
   Copy it with a card reader, or over USB with Bench OS's `tools/rxsend.py`:
   `python tools/rxsend.py freedoom1.wad /sd/doom/freedoom1.wad` (about 4 minutes for 28 MB).
2. Build Bench OS with this repository (see the [top README](../README.md)) and open **Doom** from
   the Applications window.

Keys (the Tab5 keyboard): arrows move, **Ctrl** fires, **Space** opens doors, **Shift** runs,
**Alt** strafes, **Tab** shows the map, **Esc** is the menu, **Enter** picks, **1-7** choose
weapons. Tap the screen to leave full screen; **Game > Full Screen** goes back.

Closing the window pauses the game; opening it again carries on. Doom can only start once per
session, so after quitting from its menu, restart Bench OS to play again. There's no sound yet
(doomgeneric leaves it to the platform). Config and saves go to the card's `doom` folder.

## How it runs

- The game draws its native 320 x 200 in RGB565 (128 KB). Each frame goes to a display plane, and
  the Tab5's PPA scales it into the framebuffer in one hardware pass (3.6x full screen, 2x in the
  window): about 33 to 38 frames a second, with the UI core around 15 to 20% busy.
- It runs on core 0 below the console and sensor tasks, paced to its 35 tics a second.
- Its zone memory (6 MB), frame buffers and big zero-initialised tables are in PSRAM; it costs
  the Tab5's internal RAM about 22 KB.

## Changes to doomgeneric

From upstream commit `e257a09527062bfb986b6e5e0780839b6cbd5b71` (tarball sha256
`26f8f60daa6c6e4d3c01e5eac9fb700d592dede803d13ac848154ff356b2a2e7`; per-file hashes of the
files as taken are in [SHA256SUMS.txt](SHA256SUMS.txt)). Platform ports, Makefiles and
screenshots were left out. Three files changed, each marked "Bench OS":

- `m_config.c`: the default config folder is `/sd/doom/` (the device has no current directory).
- `info.c`, `info.h`: `states` and `mobjinfo` start from `const` tables in flash and are copied to
  PSRAM at startup (`doom_tables_init`), keeping 40 KB out of internal RAM; Doom still changes them
  for fast monsters.

`bench/doom_compat.h` is force-included into every file so `exit()` returns to the Doom task
instead of resetting the device.
