/* starfish-mplus: STARFISH's host simulator (fm1-base web/emu/emu_web.c) as a native library for the Maschine+.
 * The simulator runs the whole app (UI and sound) against a simulated FM-1; this file adds what the Maschine+ needs:
 * a real-time audio thread (ALSA, 48 kHz, 4 channels, resampled from the app's 44.1 kHz), thread-safe input,
 * and a blit of the 240x240 screen into a framebuffer. */
#include "emu_web.c"
#include <pthread.h>
#include <dlfcn.h>
#include <time.h>
#include <sched.h>
#include <sys/mman.h>
#include <stdio.h>
#include <string.h>

#define MP_RATE 48000u
#define MP_CH 4u
#define MP_BLOCK 128u
#define MP_BUFFER 256u
#define SRC_CHUNK 256u

static pthread_mutex_t mp_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int mp_run;
static volatile uint32_t mp_xruns, mp_blocks, mp_load_pct, mp_peak_us;
static volatile int mp_audio_err;                      /* 0 ok, else a step number of the ALSA set-up that failed */
static float mp_gain = 0.5f;
static pthread_t mp_thread;

/* ---- resampling 44.1 kHz -> 48 kHz (linear: good enough for a first build) ---- */
static float sl[SRC_CHUNK + 1], sr[SRC_CHUNK + 1];
static uint32_t sn;
static double sp;

static void src_refill(void)
{
    uint32_t k;
    sl[0] = sl[sn ? sn - 1 : 0];
    sr[0] = sr[sn ? sn - 1 : 0];
    web_render(SRC_CHUNK);
    for (k = 0; k < SRC_CHUNK; k++) {
        sl[1 + k] = out_l[k];
        sr[1 + k] = out_r[k];
    }
    sp -= (double)(sn ? sn - 1 : 0);
    sn = SRC_CHUNK + 1;
}

/* n output frames at 48 kHz, MP_CH channels interleaved, 32-bit */
static void mp_fill(int32_t *out, uint32_t n)
{
    uint32_t i, c;
    const double step = 44100.0 / (double)MP_RATE;
    for (i = 0; i < n; i++) {
        uint32_t idx;
        float f, l, r;
        while (sn == 0 || (uint32_t)sp + 1u >= sn)
            src_refill();
        idx = (uint32_t)sp;
        f = (float)(sp - (double)idx);
        l = (sl[idx] + (sl[idx + 1] - sl[idx]) * f) * mp_gain;
        r = (sr[idx] + (sr[idx + 1] - sr[idx]) * f) * mp_gain;
        if (l > 1.0f) l = 1.0f; if (l < -1.0f) l = -1.0f;
        if (r > 1.0f) r = 1.0f; if (r < -1.0f) r = -1.0f;
        for (c = 0; c < MP_CH; c += 2) {
            out[i * MP_CH + c] = (int32_t)(l * 2147483520.0f);
            out[i * MP_CH + c + 1] = (int32_t)(r * 2147483520.0f);
        }
        sp += step;
    }
}

/* ---- ALSA through dlopen (no headers needed to build) ---- */
typedef struct { void *h;
    int (*open)(void **, const char *, int, int);
    int (*hw_malloc)(void **); void (*hw_free)(void *);
    int (*hw_any)(void *, void *); int (*hw_access)(void *, void *, int); int (*hw_format)(void *, void *, int);
    int (*hw_channels)(void *, void *, unsigned); int (*hw_rate)(void *, void *, unsigned, int);
    int (*hw_period_near)(void *, void *, unsigned long *, int *); int (*hw_buffer_near)(void *, void *, unsigned long *);
    int (*hw_set)(void *, void *);
    int (*sw_malloc)(void **); void (*sw_free)(void *); int (*sw_current)(void *, void *);
    int (*sw_start)(void *, void *, unsigned long); int (*sw_avail)(void *, void *, unsigned long); int (*sw_set)(void *, void *);
    long (*writei)(void *, const void *, unsigned long); int (*recover)(void *, int, int); int (*drop)(void *); int (*close)(void *);
} alsa_t;

#define SYM(f, n) do { a->f = dlsym(a->h, n); if (!a->f) return -1; } while (0)
static int alsa_load(alsa_t *a)
{
    a->h = dlopen("libasound.so.2", RTLD_NOW);
    if (!a->h) return -1;
    SYM(open, "snd_pcm_open"); SYM(hw_malloc, "snd_pcm_hw_params_malloc"); SYM(hw_free, "snd_pcm_hw_params_free");
    SYM(hw_any, "snd_pcm_hw_params_any"); SYM(hw_access, "snd_pcm_hw_params_set_access");
    SYM(hw_format, "snd_pcm_hw_params_set_format"); SYM(hw_channels, "snd_pcm_hw_params_set_channels");
    SYM(hw_rate, "snd_pcm_hw_params_set_rate"); SYM(hw_period_near, "snd_pcm_hw_params_set_period_size_near");
    SYM(hw_buffer_near, "snd_pcm_hw_params_set_buffer_size_near"); SYM(hw_set, "snd_pcm_hw_params");
    SYM(sw_malloc, "snd_pcm_sw_params_malloc"); SYM(sw_free, "snd_pcm_sw_params_free");
    SYM(sw_current, "snd_pcm_sw_params_current"); SYM(sw_start, "snd_pcm_sw_params_set_start_threshold");
    SYM(sw_avail, "snd_pcm_sw_params_set_avail_min"); SYM(sw_set, "snd_pcm_sw_params");
    SYM(writei, "snd_pcm_writei"); SYM(recover, "snd_pcm_recover"); SYM(drop, "snd_pcm_drop"); SYM(close, "snd_pcm_close");
    return 0;
}

static uint64_t mp_now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void *audio_main(void *arg)
{
    alsa_t a;
    void *pcm = 0, *hw = 0, *sw = 0;
    static int32_t blk[MP_BLOCK * MP_CH];
    unsigned long period = MP_BLOCK, buffer = MP_BUFFER;
    int dir = 0;
    struct sched_param sp_;
    uint64_t acc_ns = 0, acc_blocks = 0;
    (void)arg;
    memset(&a, 0, sizeof a);
    if (alsa_load(&a)) { mp_audio_err = 1; return 0; }
    if (a.open(&pcm, "hw:CARD=Plus,DEV=0", 0, 0) < 0) { mp_audio_err = 2; return 0; }
    a.hw_malloc(&hw);
    if (a.hw_any(pcm, hw) < 0 || a.hw_access(pcm, hw, 3) < 0 || a.hw_format(pcm, hw, 10) < 0 ||
        a.hw_channels(pcm, hw, MP_CH) < 0 || a.hw_rate(pcm, hw, MP_RATE, 0) < 0 ||
        a.hw_period_near(pcm, hw, &period, &dir) < 0 || a.hw_buffer_near(pcm, hw, &buffer) < 0 ||
        a.hw_set(pcm, hw) < 0) { mp_audio_err = 3; return 0; }
    a.hw_free(hw);
    a.sw_malloc(&sw);
    if (a.sw_current(pcm, sw) < 0 || a.sw_start(pcm, sw, buffer) < 0 || a.sw_avail(pcm, sw, period) < 0 ||
        a.sw_set(pcm, sw) < 0) { mp_audio_err = 4; return 0; }
    a.sw_free(sw);
    sp_.sched_priority = 80;
    if (sched_setscheduler(0, SCHED_FIFO, &sp_)) { /* not allowed: normal priority */ }
    mlockall(MCL_CURRENT | MCL_FUTURE);
    while (mp_run) {
        uint32_t left = (uint32_t)period;
        const int32_t *p = blk;
        uint64_t t0 = mp_now_ns(), dt;
        pthread_mutex_lock(&mp_lock);
        mp_fill(blk, left);
        pthread_mutex_unlock(&mp_lock);
        dt = mp_now_ns() - t0;
        acc_ns += dt; acc_blocks++;
        if ((uint32_t)(dt / 1000u) > mp_peak_us) mp_peak_us = (uint32_t)(dt / 1000u);
        while (left && mp_run) {
            long w = a.writei(pcm, p, left);
            if (w < 0) { a.recover(pcm, (int)w, 1); mp_xruns++; continue; }
            left -= (uint32_t)w; p += (uint32_t)w * MP_CH;
        }
        mp_blocks++;
        if (acc_blocks >= 375) {                          /* about every second */
            mp_load_pct = (uint32_t)(acc_ns * 100ull / (acc_blocks * (uint64_t)period * 1000000000ull / MP_RATE));
            acc_ns = acc_blocks = 0;
        }
    }
    a.drop(pcm); a.close(pcm);
    return 0;
}

/* ---- the interface for the Python host ---- */
__attribute__((visibility("default"))) void mp_boot(void) { pthread_mutex_lock(&mp_lock); web_boot(); web_master(4096); pthread_mutex_unlock(&mp_lock); }
__attribute__((visibility("default"))) void mp_set_gain(float g) { mp_gain = g; }
__attribute__((visibility("default"))) void mp_audio_start(void) { mp_run = 1; pthread_create(&mp_thread, 0, audio_main, 0); }
__attribute__((visibility("default"))) void mp_audio_stop(void) { if (mp_run) { mp_run = 0; pthread_join(mp_thread, 0); } }
__attribute__((visibility("default"))) int mp_audio_error(void) { return mp_audio_err; }
__attribute__((visibility("default"))) void mp_stats(uint32_t *v)   /* xruns, blocks, load %, worst block us, app cpu % */
{ v[0] = mp_xruns; v[1] = mp_blocks; v[2] = mp_load_pct; v[3] = mp_peak_us; v[4] = web_cpu(); mp_peak_us = 0; }
__attribute__((visibility("default"))) void mp_buttons(uint32_t m) { pthread_mutex_lock(&mp_lock); web_buttons(m); pthread_mutex_unlock(&mp_lock); }
__attribute__((visibility("default"))) void mp_key(uint32_t k, uint32_t vel, uint32_t press) { pthread_mutex_lock(&mp_lock); web_key(k, vel, press); pthread_mutex_unlock(&mp_lock); }
__attribute__((visibility("default"))) void mp_enc(int role, int32_t n) { pthread_mutex_lock(&mp_lock); web_enc(role, n); pthread_mutex_unlock(&mp_lock); }
__attribute__((visibility("default"))) void mp_lights(uint32_t *v)  /* lit buttons, lit keys, dim buttons, dim keys */
{ pthread_mutex_lock(&mp_lock); v[0] = web_lit_buttons(); v[1] = web_lit_keys(); v[2] = web_dim_buttons(); v[3] = web_dim_keys(); pthread_mutex_unlock(&mp_lock); }
__attribute__((visibility("default"))) uint32_t mp_blits(void) { return web_blits(); }

/* The 240x240 screen (RGB565 with the bytes swapped, as the LCD takes it) scaled to 272x272 with bilinear smoothing
 * into a 32-bit XRGB framebuffer at (x0, y0); stride in bytes. */
#define MP_OUT 272u
__attribute__((visibility("default"))) void mp_blit(uint8_t *fbmem, uint32_t stride, uint32_t x0, uint32_t y0)
{
    static uint32_t rgb[240 * 240];
    uint16_t tmp[240 * 240];
    uint32_t x, y, i;
    pthread_mutex_lock(&mp_lock);
    memcpy(tmp, web_fb(), sizeof tmp);
    pthread_mutex_unlock(&mp_lock);
    for (i = 0; i < 240 * 240; i++) {
        uint16_t p = (uint16_t)((tmp[i] >> 8) | (tmp[i] << 8));
        uint32_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        rgb[i] = (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
    }
    for (y = 0; y < MP_OUT; y++) {
        uint32_t fy = (y * 239u * 256u) / (MP_OUT - 1u), sy = fy >> 8, wy = fy & 255u, sy1 = sy < 239u ? sy + 1u : sy;
        uint32_t *row = (uint32_t *)(fbmem + (size_t)(y0 + y) * stride) + x0;
        for (x = 0; x < MP_OUT; x++) {
            uint32_t fx = (x * 239u * 256u) / (MP_OUT - 1u), sx = fx >> 8, wx = fx & 255u, sx1 = sx < 239u ? sx + 1u : sx;
            uint32_t p00 = rgb[sy * 240 + sx], p10 = rgb[sy * 240 + sx1], p01 = rgb[sy1 * 240 + sx], p11 = rgb[sy1 * 240 + sx1];
            uint32_t out = 0, sh;
            for (sh = 0; sh <= 16; sh += 8) {
                uint32_t a0 = (p00 >> sh) & 255u, a1 = (p10 >> sh) & 255u, b0 = (p01 >> sh) & 255u, b1 = (p11 >> sh) & 255u;
                uint32_t top = a0 * (256u - wx) + a1 * wx, bot = b0 * (256u - wx) + b1 * wx;
                out |= (((top * (256u - wy) + bot * wy) >> 16) & 255u) << sh;
            }
            row[x] = out;
        }
    }
}

/* for tests without a sound card: n frames at 48 kHz into out (MP_CH channels), and the key constants */
__attribute__((visibility("default"))) void mp_test_fill(int32_t *out, uint32_t n) { pthread_mutex_lock(&mp_lock); mp_fill(out, n); pthread_mutex_unlock(&mp_lock); }
__attribute__((visibility("default"))) void mp_keymap(uint8_t *white16) { static const uint8_t W[16] = PLAT_WHITE_KEYS; memcpy(white16, W, 16); }
