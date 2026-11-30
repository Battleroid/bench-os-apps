/* Included first into every Doom file (see CMakeLists.txt). On a desktop OS, exit() would end the
 * whole device; here it returns to the Doom task, which then stops cleanly. The engine's memory
 * and files go through bench/doom_reset.c, which frees and closes them all when Doom starts again. */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
void doom_exit(int code) __attribute__((noreturn));
void *doom_malloc(size_t n);
void *doom_malloc_psram(size_t n);
void *doom_calloc(size_t n, size_t size);
void *doom_realloc(void *p, size_t n);
void doom_free(void *p);
char *doom_strdup(const char *s);
FILE *doom_fopen(const char *path, const char *mode);
int doom_fclose(FILE *f);
#ifdef __cplusplus
}
#endif
#define exit(code) doom_exit(code)
#ifndef DOOM_GLUE                      /* the engine only: Bench OS's own files use the plain ones */
#define malloc(n) doom_malloc(n)
#define calloc(n, s) doom_calloc(n, s)
#define realloc(p, n) doom_realloc(p, n)
#define free(p) doom_free(p)
#define strdup(s) doom_strdup(s)
#define fopen(p, m) doom_fopen(p, m)
#define fclose(f) doom_fclose(f)
#endif
