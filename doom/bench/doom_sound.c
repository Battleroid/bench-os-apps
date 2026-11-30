// SPDX-License-Identifier: GPL-2.0-or-later
// Doom's sound effects for Bench OS: doomgeneric's sound module (i_sound.h), mixing up to 16
// channels of the WAD's 8-bit DMX sounds at 11025 Hz stereo on a task of its own, into a Tab5
// media stream (Bench OS's volume, ducked under system sounds). The stream pauses while the game
// isn't on screen. Music isn't played yet: the music module is a silent one.
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "t5_audio/audio.h"
#ifdef BENCH_APP_ELF
#include "t5desk/benchapp.h"
extern const char *doom_self;          /* doom_app.c */
#endif

#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"
#include "deh_str.h"

#define RATE 11025
#define BLOCK 256                     /* frames a pass: 23 ms */
#define CHANNELS 16

bool doom_showing(void);              /* doom_app.c: the game is on screen */

typedef struct {
    const uint8_t *pcm;               /* unsigned 8-bit, mono */
    uint32_t len;                     /* samples */
    uint32_t pos, step;               /* 16.16 */
    int16_t gl, gr;                   /* 0..254 */
    bool on;
} chan_t;

static chan_t s_ch[CHANNELS];
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
static t5_audio_out_t *s_out;
static boolean s_prefix;
static volatile bool s_stop;          /* a native app: the task ends before Doom is unloaded */

/* bound in m_config.c and i_sound.c when FEATURE_SOUND is on; unused here */
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;
void I_InitTimidityConfig(void) {}

static void mix_task(void *arg)
{
    (void)arg;
    static int32_t acc[BLOCK * 2];
    static int16_t out[BLOCK * 2];
    bool paused = false;
    while (!s_stop) {
        bool show = doom_showing();
        if (!show) {
            if (!paused) { t5_audio_out_pause(s_out, true); paused = true; }
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (paused) { t5_audio_out_pause(s_out, false); paused = false; }
        memset(acc, 0, sizeof acc);
        bool any = false;
        taskENTER_CRITICAL(&s_mux);
        for (int c = 0; c < CHANNELS; c++) {
            chan_t *ch = &s_ch[c];
            if (!ch->on) continue;
            any = true;
            for (int i = 0; i < BLOCK; i++) {
                uint32_t k = ch->pos >> 16;
                if (k >= ch->len) { ch->on = false; break; }
                int32_t v = ((int32_t)ch->pcm[k] - 128) << 8;
                acc[2 * i] += v * ch->gl / 254;
                acc[2 * i + 1] += v * ch->gr / 254;
                ch->pos += ch->step;
            }
        }
        taskEXIT_CRITICAL(&s_mux);
        for (int i = 0; i < BLOCK * 2; i++) out[i] = (int16_t)(acc[i] > 32767 ? 32767 : acc[i] < -32768 ? -32768 : acc[i]);
        (void)any;                    /* silence is written too: the stream keeps its timing */
        t5_audio_out_write(s_out, out, sizeof out, 200);
    }
    t5_audio_out_close(s_out);
    s_out = NULL;
    s_task = NULL;
    s_stop = false;
}

static boolean snd_init(boolean use_sfx_prefix)
{
    s_prefix = use_sfx_prefix;
    if (s_task) return true;          /* Doom's memory stays put after it quits: so does this */
    t5_audio_out_cfg_t c = { .rate = RATE, .channels = 2, .buffer_ms = 80 };
    if (t5_audio_out_open_usage(&c, T5_AUDIO_USAGE_MEDIA, &s_out) != T5_OK) { printf("doom: no audio stream\n"); return false; }
    /* core 1, above the game (core 0) and the UI's own priority, so effects don't stutter */
#ifdef BENCH_APP_ELF
    s_task = (TaskHandle_t)1;          /* (only "running": the task is Bench OS's, bench_app_task) */
    if (!bench_app_task(doom_self, mix_task, NULL, 4, 6, 1, false)) { s_task = NULL;
#else
    if (xTaskCreatePinnedToCore(mix_task, "doom_snd", 4096, NULL, 6, &s_task, 1) != pdPASS) {
#endif
        t5_audio_out_close(s_out);
        s_out = NULL;
        return false;
    }
    return true;
}
static void snd_shutdown(void)
{
    taskENTER_CRITICAL(&s_mux);
    for (int c = 0; c < CHANNELS; c++) s_ch[c].on = false;
    taskEXIT_CRITICAL(&s_mux);
}
void doom_sound_reset(void) { snd_shutdown(); }   /* doom_app.c: before the engine's memory goes */
void doom_sound_stop(void)                          /* doom_app.c, a native app quitting: the mixing task ends */
{
    snd_shutdown();
    if (s_task) s_stop = true;
    for (int i = 0; i < 50 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(10));
}
static int snd_lump(sfxinfo_t *sfx)
{
    char name[9];
    if (sfx->link) sfx = sfx->link;
    snprintf(name, sizeof name, s_prefix ? "ds%s" : "%s", DEH_String(sfx->name));
    return W_CheckNumForName(name);
}
static void snd_update(void) {}
static void gains(int vol, int sep, int16_t *gl, int16_t *gr)
{
    if (vol < 0) vol = 0;
    if (vol > 127) vol = 127;
    if (sep < 0) sep = 0;
    if (sep > 254) sep = 254;
    *gl = (int16_t)((254 - sep) * vol / 127);
    *gr = (int16_t)(sep * vol / 127);
}
static void snd_params(int c, int vol, int sep)
{
    if (c < 0 || c >= CHANNELS) return;
    int16_t gl, gr;
    gains(vol, sep, &gl, &gr);
    taskENTER_CRITICAL(&s_mux);
    s_ch[c].gl = gl; s_ch[c].gr = gr;
    taskEXIT_CRITICAL(&s_mux);
}
static int snd_start(sfxinfo_t *sfx, int c, int vol, int sep)
{
    if (c < 0 || c >= CHANNELS || !s_out) return -1;
    int lump = sfx->lumpnum >= 0 ? sfx->lumpnum : snd_lump(sfx);
    if (lump < 0) return -1;
    /* DMX: format 3, rate, sample count, then the samples with 16 bytes of padding each end */
    const uint8_t *d = W_CacheLumpNum(lump, PU_STATIC);   /* kept: the mixer reads it from its task */
    int size = W_LumpLength(lump);
    if (size < 8 + 32 || d[0] != 3 || d[1] != 0) return -1;
    uint32_t rate = d[2] | d[3] << 8, n = d[4] | d[5] << 8 | (uint32_t)d[6] << 16 | (uint32_t)d[7] << 24;
    if (n > (uint32_t)size - 8) n = (uint32_t)size - 8;
    if (n <= 32 || rate < 4000) return -1;
    int16_t gl, gr;
    gains(vol, sep, &gl, &gr);
    taskENTER_CRITICAL(&s_mux);
    s_ch[c] = (chan_t){ d + 8 + 16, n - 32, 0, (uint32_t)(((uint64_t)rate << 16) / RATE), gl, gr, true };
    taskEXIT_CRITICAL(&s_mux);
    return c;
}
static void snd_stop(int c)
{
    if (c < 0 || c >= CHANNELS) return;
    taskENTER_CRITICAL(&s_mux);
    s_ch[c].on = false;
    taskEXIT_CRITICAL(&s_mux);
}
static boolean snd_playing(int c)
{
    if (c < 0 || c >= CHANNELS) return false;
    return s_ch[c].on;
}
static void snd_cache(sfxinfo_t *sounds, int n) { (void)sounds; (void)n; }

static snddevice_t s_devices[] = { SNDDEVICE_SB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER,
                                   SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32, SNDDEVICE_GENMIDI, SNDDEVICE_ADLIB };
sound_module_t DG_sound_module = {
    s_devices, sizeof s_devices / sizeof s_devices[0],
    snd_init, snd_shutdown, snd_lump, snd_update, snd_params, snd_start, snd_stop, snd_playing, snd_cache,
};

/* music: not yet (MUS would need an OPL synth) */
static boolean mus_init(void) { return true; }
static void mus_none(void) {}
static void mus_volume(int v) { (void)v; }
static void *mus_register(void *data, int len) { (void)data; (void)len; return (void *)1; }
static void mus_unregister(void *h) { (void)h; }
static void mus_play(void *h, boolean loop) { (void)h; (void)loop; }
static boolean mus_playing(void) { return false; }
music_module_t DG_music_module = {
    s_devices, sizeof s_devices / sizeof s_devices[0],
    mus_init, mus_none, mus_volume, mus_none, mus_none, mus_register, mus_unregister, mus_play, mus_none, mus_playing, NULL,
};
