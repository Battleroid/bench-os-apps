# Bench OS apps

Optional applications for [Bench OS](https://github.com/Battleroid/bench-os), the Mac OS 9-style
desktop for the M5Stack Tab5. They live here, apart from Bench OS, because their licences differ
from it: each app's folder says what it is under.

| App | What | License |
|---|---|---|
| [doom](doom/) | Doom (the doomgeneric engine), full screen or in a window | GPL-2.0 |

## Building them in

Each app is an ESP-IDF component. Point the Bench OS build at a checkout of this repository and
every app folder in it is built in; use a build folder of its own, so the plain build is untouched:

```
set BENCH_OS_APPS=C:/path/to/bench-os-apps        (or export BENCH_OS_APPS=... )
idf.py -B build-apps -DSDKCONFIG=build-apps/sdkconfig build
idf.py -B build-apps -DSDKCONFIG=build-apps/sdkconfig -p COM5 app-flash
```

Without `BENCH_OS_APPS`, Bench OS builds exactly as before.

A firmware image that includes a GPL app is covered by the GPL when you share it; the Bench OS
sources themselves keep their own licences.

## Writing one

An app registers with Bench OS through `bench_apps_register()`, which replaces a weak, empty one
in Bench OS (so its component uses `WHOLE_ARCHIVE`). Today there is one app; a second will need a
small shared registrar here that calls each app's own register function.
