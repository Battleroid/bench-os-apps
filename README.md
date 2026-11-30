# Bench OS apps

Native applications for [Bench OS](https://github.com/Battleroid/bench-os), the Mac OS 9-style
desktop for the M5Stack Tab5. Each one is a file you drop on the microSD card: no rebuilding or
reflashing Bench OS. They live here, apart from Bench OS, because their licenses differ from it:
each app's folder says what it is under.

| App | What | License |
|---|---|---|
| [doom](doom/) | Doom (the doomgeneric engine), full screen or in a window. Needs a WAD in the card's `doom` folder | GPL-2.0 |
| [hello](hello/) | The smallest app: a window with a button. Start yours from it | |

## Installing

1. Build them (below), or get a build made for your Bench OS's app SDK number.
2. Copy each app's folder from `build-apps/apps/` to the card's `apps` folder: `/sd/apps/doom/` holds
   `doom.elf` and `manifest.toml`. Use USB disk mode or a card reader (Web Sharing refuses uploads
   to `apps`).
3. Open Applications on the Tab5. The app is there; the first time it opens, Bench OS asks whether
   you trust it, since a native app runs with full access.

## Building

Each app is an ESP-IDF component that calls `bench_app_elf()` (Bench OS's
`t5desk/project_include.cmake`). Point the Bench OS build at a checkout of this repository, in a
build folder of its own:

```
set BENCH_OS_APPS=C:/path/to/bench-os-apps        (or export BENCH_OS_APPS=... )
idf.py -B build-apps -DSDKCONFIG=build-apps/sdkconfig build
```

Every app lands in `build-apps/apps/NAME/`. The firmware built alongside has none of them in it.
Without `BENCH_OS_APPS`, Bench OS builds exactly as before.

**Built in instead:** set `BENCH_OS_APPS_BUILTIN=1` as well, and Doom is built into the firmware as
it used to be (then a firmware image you share is covered by the GPL).

## Writing one

Start from [hello](hello/), and read the guide: [Writing native apps](https://github.com/Battleroid/bench-os/blob/master/docs/native-apps.md) in the Bench OS repository. In short:

- **Entry:** `bench_app_main(argc, argv)` runs on the UI task when the app opens. `argv[0]` is the
  app's own path, and `argv[1]` is what to open (or NULL). It makes its windows and returns. Opening
  it again while it runs calls it again.
- **Exit:** when it's done, it calls `bench_app_exit(argv[0])`. Bench OS unloads it once the tasks
  it started with `bench_app_task` have ended. Nothing of it may run after that: no timer, event
  callback or task.
- **The SDK:** t5desk (windows, controls, charts, sensors, `plat.h`), LVGL, the display plane, audio,
  libc, FreeRTOS and some of ESP-IDF. A name the SDK doesn't export fails the build; it's listed in
  Bench OS's `firmware/main/sdk_exports.txt`.
- **`manifest.toml`:** `name`, `main` (the `.elf`), `sdk` (the `BENCH_SDK` it was built against:
  Bench OS refuses any other) and `icon` (an icon name, or a PNG in the folder).
