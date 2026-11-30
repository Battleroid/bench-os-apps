// SPDX-License-Identifier: GPL-2.0-or-later
// Starting Doom again without restarting Bench OS. The engine was written to run once per process:
// it keeps everything in globals and never frees. So every block it allocates and every file it
// opens goes through here (doom_compat.h), and a restart frees and closes them all, puts back the
// values its .data had at boot (copied before the first start) and zeroes its .bss (linker.lf
// brackets both with symbols).
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"

#ifndef BENCH_APP_ELF                  /* built in (linker.lf); a native app is loaded fresh each time instead */
/* linker.lf */
/* doom_marks.c: .data runs from the first marker to the end of the last */
extern volatile uint32_t doom_data_first, doom_data_last;
#define DATA_START ((uint8_t *)&doom_data_first)
#define DATA_END ((uint8_t *)(&doom_data_last + 1))
extern uint8_t _doom_bss_start[], _doom_bss_end[];
extern uint8_t _doom_common_start[], _doom_common_end[];
#endif

typedef struct blk { struct blk *next, *prev; size_t n; uint32_t magic; } blk_t;   /* 16 bytes: keeps alignment */
#define MAGIC 0xD00D1E55u
static blk_t s_blocks = { &s_blocks, &s_blocks, 0, MAGIC };
static size_t s_live;
#define MAX_FILES 16
static FILE *s_files[MAX_FILES];
static uint8_t *s_data_copy;

static void *track(blk_t *b, size_t n)
{
    if (!b) return NULL;
    b->n = n;
    b->magic = MAGIC;
    b->next = s_blocks.next;
    b->prev = &s_blocks;
    s_blocks.next->prev = b;
    s_blocks.next = b;
    s_live += n;
    return b + 1;
}
static blk_t *untrack(void *p)
{
    blk_t *b = (blk_t *)p - 1;
    if (b->magic != MAGIC) return NULL;    /* not ours (shouldn't happen): leave it */
    b->prev->next = b->next;
    b->next->prev = b->prev;
    b->magic = 0;
    s_live -= b->n;
    return b;
}
void *doom_malloc(size_t n) { return track(malloc(sizeof(blk_t) + n), n); }
void *doom_malloc_psram(size_t n) { return track(heap_caps_malloc(sizeof(blk_t) + n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT), n); }
void *doom_calloc(size_t n, size_t size)
{
    size_t t = n * size;
    void *p = doom_malloc(t);
    if (p) memset(p, 0, t);
    return p;
}
void doom_free(void *p)
{
    if (!p) return;
    blk_t *b = untrack(p);
    if (b) free(b);
}
void *doom_realloc(void *p, size_t n)
{
    if (!p) return doom_malloc(n);
    blk_t *b = untrack(p);
    if (!b) return NULL;
    size_t old = b->n;
    blk_t *nb = realloc(b, sizeof(blk_t) + n);
    if (!nb) { track(b, old); return NULL; }
    return track(nb, n);
}
char *doom_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = doom_malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}
FILE *doom_fopen(const char *path, const char *mode)
{
    FILE *f = fopen(path, mode);
    for (int i = 0; f && i < MAX_FILES; i++) if (!s_files[i]) { s_files[i] = f; break; }
    return f;
}
int doom_fclose(FILE *f)
{
    for (int i = 0; i < MAX_FILES; i++) if (s_files[i] == f) s_files[i] = NULL;
    return fclose(f);
}

/* the zone and the rest: for About This Computer */
size_t doom_heap_bytes(void) { return s_live; }

/* before the first start: the engine's starting values */
bool doom_reset_prepare(void)
{
#ifdef BENCH_APP_ELF
    return true;                                        /* loaded fresh: nothing to keep */
#else
    if (s_data_copy) return true;
    if (DATA_END <= DATA_START) return false;           /* the markers aren't in order: no restart */
    size_t n = (size_t)(DATA_END - DATA_START);
    s_data_copy = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_data_copy) return false;
    memcpy(s_data_copy, DATA_START, n);
    return true;
#endif
}
/* the engine back to how it booted (its task already gone) */
void doom_reset(void)
{
    for (int i = 0; i < MAX_FILES; i++) if (s_files[i]) { fclose(s_files[i]); s_files[i] = NULL; }
    while (s_blocks.next != &s_blocks) {
        blk_t *b = s_blocks.next;
        untrack(b + 1);
        free(b);
    }
#ifndef BENCH_APP_ELF
    if (s_data_copy) memcpy(DATA_START, s_data_copy, (size_t)(DATA_END - DATA_START));
    memset(_doom_bss_start, 0, (size_t)(_doom_bss_end - _doom_bss_start));
    memset(_doom_common_start, 0, (size_t)(_doom_common_end - _doom_common_start));
#endif
}
