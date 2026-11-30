// Hello: the smallest native Bench OS app (t5desk/benchapp.h). One window with a counter. Closing
// the window ends the app: Bench OS unloads it, and the next launch starts it fresh.
#include <stdio.h>
#include "t5desk/benchapp.h"
#include "t5desk/theme.h"
#include "t5desk/widgets.h"
#include "t5desk/wm.h"

static char s_self[160];             /* argv[0]: who's asking, to bench_app_exit */
static wm_win_t *s_win;
static lv_obj_t *s_label;
static int s_taps;

static void on_tap(lv_event_t *e)
{
    (void)e;
    char b[48];
    s_taps++;
    snprintf(b, sizeof b, "Tapped %d time%s.", s_taps, s_taps == 1 ? "" : "s");
    lv_label_set_text(s_label, b);
}
static void closed(wm_win_t *w)
{
    (void)w;
    s_win = NULL;
    bench_app_exit(s_self);          /* nothing of ours runs after this returns */
}

__attribute__((visibility("default"))) int bench_app_main(int argc, char **argv)
{
    (void)argc;
    if (s_win) { wm_focus(s_win); return 0; }          /* opened again while it's running */
    snprintf(s_self, sizeof s_self, "%s", argv[0]);
    wm_win_cfg_t c = { .title = "Hello", .x = -1, .w = 260, .h = 130, .app_name = "Hello", .on_close = closed };
    s_win = wm_window(&c);
    lv_obj_t *b = wm_content(s_win);
    ui_flex(b, LV_FLEX_FLOW_COLUMN, 8, 12);
    s_label = ui_label(b, "Hello from the card.", T5F_BODY, C_INK);
    ui_button(b, "Tap Me", true, on_tap, NULL);
    wm_fit_height(s_win);
    return 0;
}
