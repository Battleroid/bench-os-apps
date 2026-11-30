// Doom for Bench OS: doomgeneric on its own task, shown through a display plane.
//
//   The game draws its native 320 x 200 in RGB565 (128 KB). Each frame is handed to a plane:
//   the Tab5's PPA scales it into the framebuffer in one hardware pass, so neither LVGL nor the
//   CPU touches the big picture. (Drawing a 960 x 600 image through LVGL, with Doom hammering the
//   same PSRAM, took 850 ms a frame.)
//   It opens full screen: the desktop hides and the sensors and recorder pause
//   (wm_fullscreen_begin / plat_exclusive) until it's back in its window or quits. Tap the screen
//   to go back to the window; Game > Full Screen to return.
//   Keys come raw from the Tab5 keyboard while Doom is in front (walking needs press and
//   release): arrows move, Ctrl fires, Space opens doors, Shift runs, Alt strafes, Tab is the map,
//   Esc the menu, Enter picks, 1-7 choose weapons.
//   The game needs a WAD in the card's doom folder (Freedoom's freedoom1.wad or freedoom2.wad,
//   or Doom's own doom1.wad / doom.wad / doom2.wad).
//   Closing the window pauses the game; it carries on when the window opens again.
//   Built two ways: into the firmware (BENCH_OS_APPS_BUILTIN), where quitting puts the engine back
//   as it booted (doom_reset.c); or as a native app for the card (BENCH_APP_ELF), where quitting, or
//   closing the window when no game is running, unloads Doom and the next launch loads it fresh.
//
// GPL-2.0, like the engine it drives (see ../doomgeneric/LICENSE).
#include <ctype.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "doomgeneric.h"
#include "doomkeys.h"
#include "t5_core/plane.h"
#include "t5_ui/plane.h"
#include "t5desk/app.h"
#ifdef BENCH_APP_ELF
#include "t5desk/benchapp.h"
#endif
#include "t5desk/plat.h"
#include "t5desk/theme.h"
#include "t5desk/widgets.h"
#include "t5desk/wm.h"

#define DW DOOMGENERIC_RESX                 /* 320 x 200 */
#define DH DOOMGENERIC_RESY
#define FRAME_BYTES (DW * DH * 2)           /* 128000: a whole number of 128-byte cache lines */
#define NBUF 3

enum { ST_IDLE, ST_RUNNING, ST_OVER };
static struct {
    wm_win_t *w;
    lv_obj_t *box, *view, *msg, *full, *full_view;
    lv_timer_t *tick;
    bool keys_on;
    wm_item_t items[2];
    wm_menu_t menu;
} D;
static volatile int s_state = ST_IDLE;
static volatile bool s_showing;
static SemaphoreHandle_t s_lock, s_wake;
static t5_plane_t *s_plane;                 /* where frames go (the window's or the full screen's) */
static uint16_t s_k = 32;                   /* its scale, in 1/16ths */
static volatile bool s_new_plane;
static uint16_t *s_buf[NBUF];               /* frames handed to the plane, PSRAM the PPA reads */
static uint32_t s_seq[NBUF];
static jmp_buf s_home;
static int s_exit_code;
static char s_wad[96];

/* ---- keys: a small ring from the keyboard task to the game ---------------------------------- */
#define KQ 64
static volatile uint16_t s_kq[KQ];
static volatile int s_kh, s_kt;
static void key_push(int pressed, unsigned char k)
{
    int n = (s_kh + 1) % KQ;
    if (!k || n == s_kt) return;
    s_kq[s_kh] = (uint16_t)(pressed << 8 | k);
    s_kh = n;
}
static unsigned char doom_key(uint32_t key, uint8_t mod)
{
    if (mod & PLAT_MOD_CTRL) return KEY_FIRE;
    if (mod & PLAT_MOD_SHIFT) return KEY_RSHIFT;
    if (mod & PLAT_MOD_ALT) return KEY_RALT;
    if (mod) return 0;
    switch (key) {
    case LV_KEY_UP: return KEY_UPARROW;
    case LV_KEY_DOWN: return KEY_DOWNARROW;
    case LV_KEY_LEFT: return KEY_LEFTARROW;
    case LV_KEY_RIGHT: return KEY_RIGHTARROW;
    case LV_KEY_ENTER: return KEY_ENTER;
    case LV_KEY_ESC: return KEY_ESCAPE;
    case LV_KEY_BACKSPACE: case LV_KEY_DEL: return KEY_BACKSPACE;
    case LV_KEY_NEXT: return KEY_TAB;
    case ' ': return KEY_USE;
    case '+': return KEY_EQUALS;
    }
    if (key < 128 && isprint((int)key)) return (unsigned char)tolower((int)key);
    return 0;
}
static void on_raw_key(uint32_t key, uint8_t mod, bool down, void *arg)
{
    (void)arg;
    key_push(down, doom_key(key, mod));
}

/* ---- what doomgeneric asks of a platform ------------------------------------------------------ */
void DG_Init(void) {}
void DG_DrawFrame(void)
{
    while (!s_showing) xSemaphoreTake(s_wake, portMAX_DELAY);    /* closed or collapsed: the game waits */
    static int nb;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_new_plane) { memset(s_seq, 0, sizeof s_seq); s_new_plane = false; }   /* the old plane gave everything back */
    t5_plane_t *p = s_plane;
    if (p && !t5_plane_closed(p)) {
        int b = nb;
        for (int tries = 0; s_seq[b] && !t5_plane_released(p, s_seq[b]) && tries < 20; tries++) {
            xSemaphoreGive(s_lock); vTaskDelay(1); xSemaphoreTake(s_lock, portMAX_DELAY);
        }
        if (p == s_plane && (!s_seq[b] || t5_plane_released(p, s_seq[b])) && t5_plane_ready(p)) {
            memcpy(s_buf[b], DG_ScreenBuffer, FRAME_BYTES);
            esp_cache_msync(s_buf[b], FRAME_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M);   /* the PPA reads memory, not the cache */
            t5_plane_src_t src = { .buf = s_buf[b], .fmt = T5_PLANE_RGB565, .pic_w = DW, .pic_h = DH, .w = DW, .h = DH, .k = s_k };
            s_seq[b] = t5_plane_post(p, &src);
            nb = (b + 1) % NBUF;
        }
    }
    xSemaphoreGive(s_lock);
    /* The game runs at 35 tics a second; drawing faster only burns the core it shares with the
     * console and sensors. Wait out the rest of the frame (and always yield a tick). */
    static int64_t last;
    int64_t now = esp_timer_get_time(), spare = 28571 - (now - last);
    vTaskDelay(spare > 1000 ? pdMS_TO_TICKS(spare / 1000) : 1);
    last = esp_timer_get_time();
}
void DG_SleepMs(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms ? ms : 1)); }
uint32_t DG_GetTicksMs(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
int DG_GetKey(int *pressed, unsigned char *key)
{
    if (s_kt == s_kh) return 0;
    uint16_t v = s_kq[s_kt];
    s_kt = (s_kt + 1) % KQ;
    *pressed = v >> 8;
    *key = (unsigned char)(v & 0xff);
    return 1;
}
void DG_SetWindowTitle(const char *title) { (void)title; }
void doom_exit(int code)
{
    s_exit_code = code;
    longjmp(s_home, 1);
}

static void doom_task(void *arg)
{
    (void)arg;
    extern int doom_tables_init(void);        /* info.c: the writable tables, copied to PSRAM */
    if (!doom_tables_init()) { s_exit_code = -2; s_state = ST_OVER; vTaskSuspend(NULL); }
    if (setjmp(s_home) == 0) {
        char *argv[] = { "doom", "-iwad", s_wad, "-gfxmode", "rgb565", NULL };
        doomgeneric_Create(5, argv);
        for (;;) doomgeneric_Tick();
    }
    s_state = ST_OVER;                       /* quit from the menu, or an error */
    vTaskSuspend(NULL);                      /* until it's opened again: restart() deletes this task */
}

/* Doom again after it quit: the old task goes, the engine's memory and files are given back and its
 * globals put back as they booted (doom_reset.c). */
extern bool doom_reset_prepare(void);
extern void doom_reset(void);
extern void doom_sound_reset(void);
extern size_t doom_heap_bytes(void);
static TaskHandle_t s_task;
static void restart(void)
{
    if (s_task) {
        for (int i = 0; i < 100 && eTaskGetState(s_task) != eSuspended; i++) vTaskDelay(pdMS_TO_TICKS(10));
        vTaskDeleteWithCaps(s_task);
        s_task = NULL;
    }
    doom_sound_reset();
    doom_reset();
    s_exit_code = 0;
    s_kh = s_kt = 0;
    s_state = ST_IDLE;
}

/* ---- planes: one in the window (2x), or one filling the screen ------------------------------ */
static lv_obj_t *plane_in(lv_obj_t *parent, int k)
{
    t5_plane_src_t probe = { .pic_w = DW, .pic_h = DH, .w = DW, .h = DH, .k = (uint16_t)k };
    int ow, oh;
    t5_plane_src_out(&probe, &ow, &oh);
    t5_plane_t *p = t5_plane_new(ow, oh);
    if (!p) return NULL;
    lv_obj_t *o = t5_ui_plane_create(parent, p);
    if (!o) { t5_plane_release(p); return NULL; }
    lv_obj_center(o);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    t5_plane_t *old = s_plane;
    s_plane = p;                             /* our reference: the game's */
    s_k = (uint16_t)k;
    s_new_plane = true;
    xSemaphoreGive(s_lock);
    if (old) t5_plane_release(old);
    return o;
}
static void plane_none(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    t5_plane_t *old = s_plane;
    s_plane = NULL;
    xSemaphoreGive(s_lock);
    if (old) t5_plane_release(old);
}
static void window_view(void)
{
    if (!D.w || D.view) return;
    D.view = plane_in(D.box, 32);            /* 640 x 400: the window fits on screen whole (the fast path needs that) */
    lv_obj_move_background(D.view);
}
static void leave_full(void);
static void on_full_tap(lv_event_t *e) { (void)e; leave_full(); }
static void go_full(void *a)
{
    (void)a;
    if (D.full || s_state != ST_RUNNING) return;
    D.full = wm_fullscreen_begin();
    lv_obj_add_event_cb(D.full, on_full_tap, LV_EVENT_CLICKED, NULL);
    int sw = PT(ui_screen_w()), sh = PT(ui_screen_h());
    D.full_view = plane_in(D.full, LV_MIN(16 * sw / DW, 16 * sh / DH));
    if (D.full_view) lv_obj_remove_flag(D.full_view, LV_OBJ_FLAG_CLICKABLE);
    if (D.view) { lv_obj_delete(D.view); D.view = NULL; }  /* one plane at a time */
}
static void leave_full(void)
{
    if (!D.full) return;
    plane_none();
    D.full_view = NULL;
    wm_fullscreen_end();                     /* deletes the full-screen object and its plane */
    D.full = NULL;
    window_view();
}

/* ---- the window --------------------------------------------------------------------------------- */
static void say(const char *text)
{
    if (!D.msg) return;
    lv_label_set_text(D.msg, text);
    if (text[0]) lv_obj_remove_flag(D.msg, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(D.msg, LV_OBJ_FLAG_HIDDEN);
}
static void keys(bool on)
{
    if (on == D.keys_on) return;
    D.keys_on = on;
    plat_raw_keys(on ? on_raw_key : NULL, NULL);
}
static void on_tick(lv_timer_t *t)
{
    (void)t;
    bool showing = D.full || (D.w && wm_showing(D.w));
    if (showing != s_showing) { s_showing = showing; if (showing && s_wake) xSemaphoreGive(s_wake); }
    keys(showing && s_state == ST_RUNNING && (D.full || wm_active() == D.w));
    if (s_state == ST_OVER) {
        keys(false);
        if (D.full) leave_full();
        if (!s_exit_code) {                          /* quit from its menu: like any app, its memory and window go */
            restart();
            wm_close(D.w);
            return;
        }
        say("Doom stopped with an error (the console has the details).\nClose this window and open Doom again to restart it.");
        return;
    }
    if (s_state == ST_RUNNING && D.msg && !lv_obj_has_flag(D.msg, LV_OBJ_FLAG_HIDDEN)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        bool posted = s_plane && t5_plane_posted(s_plane) > 0;
        xSemaphoreGive(s_lock);
        if (posted) say("");                 /* the first picture is up */
    }
}
#ifdef BENCH_APP_ELF
/* a native app with no game running: everything it holds goes, then Bench OS unloads it */
const char *doom_self;                       /* its path: who's asking, to bench_app_task and bench_app_exit */
extern void doom_sound_stop(void);
static void restart(void);
static void unload(void)
{
    restart();                               /* the engine's task, memory and files */
    doom_sound_stop();
    for (int i = 0; i < NBUF; i++) { heap_caps_free(s_buf[i]); s_buf[i] = NULL; }
    if (s_lock) { vSemaphoreDelete(s_lock); vSemaphoreDelete(s_wake); s_lock = s_wake = NULL; }
    bench_app_exit(doom_self);
}
#endif
static void closed(wm_win_t *w)
{
    (void)w;
    keys(false);
    s_showing = false;                       /* the game pauses at its next frame */
    if (D.full) leave_full();
    plane_none();
    if (D.tick) lv_timer_delete(D.tick);
    memset(&D, 0, sizeof D);
#ifdef BENCH_APP_ELF
    if (s_state != ST_RUNNING) unload();     /* (a game in progress waits for the window to open again) */
#endif
}
static bool find_wad(void)
{
    static const char *const NAMES[] = { "freedoom1.wad", "freedoom2.wad", "doom1.wad", "doom.wad", "doom2.wad" };
    for (int i = 0; i < 5; i++) {
        char vp[64], real[160];
        struct stat st;
        snprintf(vp, sizeof vp, "/sd/doom/%s", NAMES[i]);
        plat_path(vp, real, sizeof real);
        if (stat(real, &st) == 0 && st.st_size > 1024 * 1024) { snprintf(s_wad, sizeof s_wad, "%s", real); return true; }
    }
    return false;
}
static bool prepare(void)
{
    if (!s_lock) { s_lock = xSemaphoreCreateMutex(); s_wake = xSemaphoreCreateBinary(); }
    for (int i = 0; i < NBUF; i++)
        if (!s_buf[i] && !(s_buf[i] = heap_caps_aligned_calloc(128, 1, FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))) return false;
    return true;
}
static void doom_open(const char *arg)
{
    (void)arg;
    if (D.w) { wm_focus(D.w); return; }
    if (!prepare()) return;
    D.items[0] = (wm_item_t){ .label = "Full Screen", .fn = go_full };
    D.menu = (wm_menu_t){ "Game", D.items, 1 };
    int cw = PX2PT(DW * 2), ch = PX2PT(DH * 2);
    wm_win_cfg_t c = { .title = "Doom", .x = -1, .w = cw + 12, .h = ch + 34, .app_name = "Doom", .on_close = closed,
                       .menus = &D.menu, .menu_count = 1 };
    D.w = wm_window(&c);
    lv_obj_t *b = wm_content(D.w);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    D.box = lv_obj_create(b);
    lv_obj_remove_style_all(D.box);
    lv_obj_set_size(D.box, DW * 2, DH * 2);  /* pixels: the plane's size */
    lv_obj_center(D.box);
    lv_obj_remove_flag(D.box, LV_OBJ_FLAG_SCROLLABLE);
    D.msg = ui_label(b, "", T5F_UI, 0xd0d0d0);
    lv_obj_set_style_text_align(D.msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(D.msg);
    D.tick = lv_timer_create(on_tick, 50, NULL);
    window_view();

    if (s_state == ST_OVER) restart();
    if (s_state == ST_IDLE) {
        if (!doom_reset_prepare()) { say("Doom couldn't start (not enough memory)."); return; }
        if (!plat_volume_present("/sd") || !find_wad()) {
            say("Doom needs a WAD in the card's doom folder:\nFreedoom's freedoom1.wad or freedoom2.wad, or Doom's own.");
            return;
        }
        s_showing = true;
        say("Starting Doom...");
        /* PSRAM stack (Doom recurses through its BSP tree); core 0, below the console and sensors */
        if (xTaskCreatePinnedToCoreWithCaps(doom_task, "doom", 64 * 1024, NULL, 1, &s_task, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
            say("Doom couldn't start (no memory for its task).");
            return;
        }
        s_state = ST_RUNNING;
        go_full(NULL);                       /* games start full screen; tap to get the window back */
    }
}

bool doom_showing(void) { return s_showing && s_state == ST_RUNNING; }   /* doom_sound.c */
/* for About This Computer: what the engine holds (its zone and the rest) and the frame buffers */
static size_t doom_mem(void) { return s_state == ST_IDLE ? 0 : doom_heap_bytes() + (size_t)NBUF * FRAME_BYTES; }
#ifdef BENCH_APP_ELF
/* opened from the card (t5desk/benchapp.h): argv[0] is where it's loaded from */
static char s_self[160];
__attribute__((visibility("default"))) int bench_app_main(int argc, char **argv)
{
    snprintf(s_self, sizeof s_self, "%s", argv[0]);
    doom_self = s_self;
    doom_open(argc > 1 ? argv[1] : NULL);
    return 0;
}
#else
static const app_t DOOM = { "doom", "Doom", "game", doom_open, APP_APPLICATION, doom_mem };
void bench_apps_register(void) { app_register(&DOOM); }
#endif
