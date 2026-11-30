# Doom for Bench OS: the doomgeneric engine (GPL-2.0, doomgeneric/) and its Bench OS layer
# (bench/doom_app.c, GPL-2.0 too). Built when the Bench OS firmware is configured with
# BENCH_OS_APPS pointing at this repository, one of two ways:
#   - a native app for the card (the default): build/apps/doom/ (doom.elf and manifest.toml), to copy
#     to the card's apps folder. The firmware has none of Doom in it.
#   - built into the firmware, as before: set BENCH_OS_APPS_BUILTIN=1 too.
file(GLOB DG_SRCS "doomgeneric/*.c")
set(GLUE "bench/doom_app.c" "bench/doom_sound.c" "bench/doom_reset.c")
if(DEFINED ENV{BENCH_OS_APPS_BUILTIN})
    idf_component_register(SRCS ${DG_SRCS} ${GLUE} "bench/doom_marks.c"
        INCLUDE_DIRS "bench"
        PRIV_INCLUDE_DIRS "doomgeneric"
        REQUIRES t5desk t5_core t5_ui t5_audio lvgl__lvgl esp_timer esp_mm
        LDFRAGMENTS "linker.lf"
        WHOLE_ARCHIVE)   # bench_apps_register() replaces Bench OS's weak one: keep it in the link
else()
    idf_component_register(SRCS ${DG_SRCS} ${GLUE}
        INCLUDE_DIRS "bench"
        PRIV_INCLUDE_DIRS "doomgeneric"
        REQUIRES t5desk t5_core t5_ui t5_audio lvgl__lvgl esp_timer esp_mm)
    bench_app_elf(NAME doom ELF doom.elf FILES manifest.toml)      # t5desk/project_include.cmake
endif()

# native 320 x 200, in RGB565 (-gfxmode rgb565); the PPA scales it (bench/doom_app.c)
target_compile_definitions(${COMPONENT_LIB} PRIVATE DOOMGENERIC_RESX=320 DOOMGENERIC_RESY=200)
# sound effects through bench/doom_sound.c (in place of doomgeneric's SDL_mixer module)
target_compile_definitions(${COMPONENT_LIB} PRIVATE FEATURE_SOUND BENCH_OS)
# exit() means "the game is over", not "reset the device": doom_compat.h turns it into a jump home
target_compile_options(${COMPONENT_LIB} PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/bench/doom_compat.h -O2 -w
    -msmall-data-limit=0)   # no .sdata/.sbss (built in: a restart resets .data and .bss, linker.lf; a native app: gp is the firmware's)
# the Bench OS glue keeps plain malloc and fopen (doom_compat.h tracks only the engine's)
set_source_files_properties(bench/doom_app.c bench/doom_sound.c bench/doom_reset.c PROPERTIES COMPILE_DEFINITIONS DOOM_GLUE)
