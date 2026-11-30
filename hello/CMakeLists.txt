# Hello: the smallest native Bench OS app, a template. Built as build/apps/hello/ (hello.elf and
# manifest.toml): copy that folder to the card's apps folder.
idf_component_register(SRCS "hello.c" REQUIRES t5desk lvgl__lvgl)
bench_app_elf(NAME hello ELF hello.elf FILES manifest.toml)
