/* Smoke test of the FM-1 app (fm1/app.c) on the Mac without fm1-base's build: a minimal stand-in platform
 * (buttons, encoders, store, clock) and drawing calls that check every pixel lands inside its canvas.
 * Build (from the repository root):
 *   clang -O1 -g -fsanitize=address,undefined -std=c99 -DDRONE_NO_LIBM -DDRONE_NO_MALLOC -DDRONE_SINGLE_CORE \
 *     -DDRONE_GHOSTS=8 -DDRONE_MAX_LAYERS=6 -Ifm1-base/include -Ifm1 -Icore/include tools/fm1_smoke.c \
 *     core/dronedsp.c core/drone_presets.c -o fm1_smoke
 * (the FM-1's flags, fm1.toml's o2_cflags: without them the engine does not fit in the app's DSP memory) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define PLAT_HOST 1
#include "plat.h"
#include "app.h"

/* ---- the stand-in platform ---- */
static uint32_t now_ms, btn, keys, master = 4096;
static int32_t enc[NE];
static uint8_t store[OBJ_NOBJ][4096];
static int store_len[OBJ_NOBJ], store_writes;
uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_buttons(void) { return btn; }
uint32_t plat_keys(void) { return keys; }
int32_t plat_enc(int role)
{
    int32_t e = enc[role];
    enc[role] = 0;
    return e;
}
uint32_t plat_master(void) { return master; }
int plat_midi_in(uint32_t *pkt, int *port) { (void)pkt; (void)port; return 0; }
static uint8_t sx_last[512];
static uint32_t sx_n, sx_count;
int plat_sysex_send(const uint8_t *f, uint32_t n)   /* the link's answers: the last kept */
{
    if (n > sizeof sx_last || f[0] != 0xF0 || f[n - 1] != 0xF7)
        return -1;
    memcpy(sx_last, f, n);
    sx_n = n;
    sx_count++;
    return 0;
}
uint32_t plat_usb_session(void) { return 1u; }
int plat_store_load(uint32_t obj, void *dst, uint32_t max)
{
    if (!store_len[obj]) return -1;
    memcpy(dst, store[obj], (size_t)store_len[obj] < max ? (size_t)store_len[obj] : max);
    return store_len[obj];
}
int plat_store_save(uint32_t obj, const void *src, uint32_t len)
{
    if (len > 3840u) { printf("FAIL store object %u too big: %u\n", obj, len); exit(1); }
    memcpy(store[obj], src, len);
    store_len[obj] = (int)len;
    store_writes++;
    return 0;
}
static uint32_t lit_btn, lit_keys, dim_keys;
void plat_lights(uint32_t b, uint32_t k, uint32_t db, uint32_t dk, int glow) { (void)db; (void)glow; lit_btn = b; lit_keys = k; dim_keys = dk; }
uint32_t plat_cpu_pct(void) { return 40; }

/* ---- drawing: bounds checked ---- */
typedef struct { uint8_t h; } felucca_font_t;
const felucca_font_t FONT_T = {10}, FONT_XS = {12}, FONT_S = {15}, FONT_B = {15}, FONT_M = {23}, FONT_L = {31};
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
static uint32_t cv_w, cv_h, draws, out_of_canvas, blits;
static uint32_t lit_px;
static void cv_begin(uint32_t w, uint32_t h, uint16_t bg)
{
    (void)bg;
    if (w * h > 240u * 144u) { printf("FAIL canvas %ux%u bigger than 240x144\n", w, h); exit(1); }
    cv_w = w;
    cv_h = h;
}
static void cv_blit(uint32_t x, uint32_t y)
{
    if (x + cv_w > 240u || y + cv_h > 240u) { printf("FAIL blit %u,%u %ux%u off screen\n", x, y, cv_w, cv_h); exit(1); }
    blits++;
}
static void cv_pset(int32_t x, int32_t y, uint16_t c) { (void)c; draws++; if (x < 0 || y < 0 || x >= (int32_t)cv_w || y >= (int32_t)cv_h) out_of_canvas++; else lit_px++; }
static void cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)c; (void)w; (void)h; draws++; (void)x; (void)y; }
static void cv_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) { cv_pset(x0, y0, c); cv_pset(x1, y1, c); }
static int32_t text_w(const felucca_font_t *f, const char *s) { return (int32_t)strlen(s) * (f->h / 2 + 1); }
static uint32_t text_off;
static int32_t cv_text(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    (void)c;
    int32_t w = text_w(f, s);
    if (x < -2 || x + w > (int32_t)cv_w + 2 || y < -2 || y + f->h > (int32_t)cv_h + 2) {
        text_off++;
        if (text_off < 12) printf("  note: text '%s' at %d,%d (w %d) leaves the %ux%u canvas\n", s, x, y, w, cv_w, cv_h);
    }
    return x + w;
}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
#define ANN_NOW 1u
static int ann_on(void) { return 0; }
static int ann_where(void) { return 0; }
static void ann_say(const char *a, const char *b, uint32_t f) { (void)a; (void)b; (void)f; }
static void ann_tick(uint32_t t) { (void)t; }

#include "app.c"

/* ---- the script ---- */
static int32_t lr[2 * APP_BLOCK];
static double rms_acc;
static long rms_n;
static float peak_q23;

static void run(uint32_t ms)
{
    uint32_t end = now_ms + ms;
    while (now_ms < end) {
        /* 16 ms a frame; about 2.75 audio blocks of 256 at 44.1 kHz */
        static double audio_debt;
        audio_debt += 16.0 * 44.117647 / 256.0;
        while (audio_debt >= 1.0) {
            int i;
            app_render(lr, APP_BLOCK, master);
            for (i = 0; i < 2 * (int)APP_BLOCK; i++) {
                double s = lr[i] / 8388607.0;
                rms_acc += s * s;
                rms_n++;
                if (labs(lr[i]) > peak_q23) peak_q23 = (float)labs(lr[i]);
                if (lr[i] > 8388607 || lr[i] < -8388607) { printf("FAIL sample out of 24-bit range\n"); exit(1); }
            }
            audio_debt -= 1.0;
        }
        app_frame();
        now_ms += 16;
    }
}
static void tap(int b) { btn |= 1u << b; run(48); btn &= ~(1u << b); run(48); }
static void turn(int e, int d) { enc[e] += d; run(48); }
static int got(const char *w) { int g = -999; app_expect(w, &g); return g; }
static int fails;
static void expect(const char *w, int v)
{
    int g = got(w);
    printf("  %-12s %5d %s\n", w, g, g == v ? "ok" : "FAIL");
    if (g != v) { printf("    expected %d\n", v); fails++; }
}
static double level_db(void) { double r = rms_n ? sqrt(rms_acc / rms_n) : 0; rms_acc = 0; rms_n = 0; return 20 * log10(r + 1e-12); }

/* records as the first version saved them: the app must move them on */
static void v1_patch(patch_v1_t *p, int preset, const char *name)
{
    float v[DP_COUNT], m[DRONE_NUM_LFOS * DP_COUNT];
    int i, k, d;
    drone_preset_get(preset, v, m);
    memset(p, 0, sizeof *p);
    strcpy(p->name, name);
    for (i = 0; i < 16; i++) {
        p->v[i] = v[i];
        p->m[i] = m[i];
    }
    for (k = 0; k < 2; k++)
        for (d = 0; d < 19; d++) {
            p->v[16 + k * 19 + d] = v[DP_VOICE_BASE + k * DV_COUNT + d];
            p->m[16 + k * 19 + d] = m[DP_VOICE_BASE + k * DV_COUNT + d];
        }
}

static int migration_test(void)
{
    settings_v1_t s1;
    user_v1_t u1;
    int bad = 0;
    printf("migration: the first version's records\n");
    memset(&s1, 0, sizeof s1);
    memset(&u1, 0, sizeof u1);
    s1.magic = SET_MAGIC;
    s1.count = DRONE_COUNT_V1;
    s1.preset = 5;
    s1.max_layers = 4;
    v1_patch(&s1.p, 5, "Kaval D Hijaz");
    s1.p.v[DP_KEY] = 7;
    s1.p.v[16 + 19 + DV_VMIX] = 0.33f;   /* voice B's MIX in the old layout */
    s1.p.v[DP_POWER] = 1;
    u1.magic = USER_MAGIC;
    u1.count = DRONE_COUNT_V1;
    u1.used = 1;
    v1_patch(&u1.slot[0], 2, "OLD SOUND");
    plat_store_save(OBJ_SETTINGS, &s1, sizeof s1);
    plat_store_save(OBJ_USER, &u1, sizeof u1);
    app_init();
#define CHECK(what, got, want)                                                                                    \
    do {                                                                                                          \
        int ok_ = fabs((double)(got) - (double)(want)) < 1e-4;                                                    \
        printf("  %-22s %8.3f %s\n", what, (double)(got), ok_ ? "ok" : "FAIL");                                  \
        bad += !ok_;                                                                                              \
    } while (0)
    CHECK("key", pget(DP_KEY), 7);
    CHECK("B mix (moved)", pget(VB(DV_VMIX)), 0.33f);
    CHECK("B wave (moved)", pget(VB(DV_WAVE)), 2);
    CHECK("B stereo (new: Init)", pget(VB(DV_STEREO)), 0.7f);
    CHECK("shimmer (new: Init)", pget(DP_SHIMMER), 0);
    CHECK("preset", cur_preset, 5);
    CHECK("layers", max_layers, 4);
    CHECK("user slots", user.used, 1);
    CHECK("user slot 1 B res", user.slot[0].v[VB(DV_VRES)], 0.95f);
    printf("  user slot 1 name: %s\n", user.slot[0].name);
    /* start again from nothing for the rest */
    memset(store_len, 0, sizeof store_len);
    store_writes = 0;
    eng = 0;
    eng_ready = 0;
    max_layers = DRONE_MAX_LAYERS;
    memset(&user, 0, sizeof user);
    return bad;
}

int main(void)
{
    fails += migration_test();
    printf("boot\n");
    app_init();
    app_ui_init();
    run(3000);
    printf("  sound after 3 s: %.1f dBFS rms\n", level_db());
    expect("preset", 1);
    expect("power", 1);
    expect("sec", 0);

    printf("EDIT: voice A, again voice B; SELECT pages\n");
    tap(B_EDIT);
    expect("sec", 1);
    expect("part", 0);
    tap(B_EDIT);
    expect("part", 1);
    turn(EN_SELECT, 3);
    expect("page", 3);
    turn(EN_SELECT, 3);                  /* B has 5 pages: wraps */
    expect("page", 1);

    printf("ALGORITHM: voice B's wave (a rebuild while it plays)\n");
    turn(EN_ALGO, 2);
    expect("wave_b", 4);
    run(1500);
    printf("  sound after the rebuild: %.1f dBFS rms\n", level_db());

    printf("hold LFO + turn K1 on voice A's FILTER page: an LFO amount, no section change\n");
    tap(B_EDIT);                         /* to A */
    turn(EN_SELECT, 2);                  /* A's FILTER (from OSC) */
    expect("part", 0);
    expect("page", 2);
    btn |= 1u << B_LFO;
    run(48);
    turn(EN_K1, 10);
    btn &= ~(1u << B_LFO);
    run(64);
    expect("sec", 1);
    expect("mod_lpf_a", 20);
    tap(B_LFO);
    expect("sec", 2);

    printf("LFO's five tabs (LFO 1, 2, 3, BREATHE, MATRIX): LFO again and SELECT both walk all of them\n");
    expect("lfo", 0);
    expect("lfopage", 0);
    tap(B_LFO);                          /* LFO 2, LFO 3, BREATHE, MATRIX, LFO 1 */
    expect("lfo", 1);
    tap(B_LFO);
    expect("lfo", 2);
    tap(B_LFO);
    expect("lfopage", 1);
    tap(B_LFO);
    expect("lfopage", 2);
    tap(B_LFO);
    expect("lfopage", 0);
    expect("lfo", 0);
    turn(EN_SELECT, -1);                 /* back round: MATRIX */
    expect("lfopage", 2);
    turn(EN_SELECT, 1);                  /* on round: LFO 1 */
    expect("lfopage", 0);
    expect("lfo", 0);
    turn(EN_SELECT, 2);                  /* LFO 3 */
    expect("lfo", 2);
    expect("lfopage", 0);
    turn(EN_SELECT, 1);                  /* BREATHE, still LFO 3's (the one a held LFO assigns) */
    expect("lfopage", 1);
    expect("lfo", 2);
    turn(EN_SELECT, 1);
    tap(B_HOME);                         /* LFO from elsewhere: the LFO shown, not MATRIX */
    tap(B_LFO);
    expect("sec", 2);
    expect("lfopage", 0);
    expect("lfo", 2);

    printf("keys: the drone's key\n");
    keys = 1u << 9;                      /* F3 + 9 = D4 */
    run(48);
    keys = 0;
    run(48);
    expect("key", 2);

    printf("OCT-, ARP, FX knobs, SEL, GLOBAL\n");
    {
        int oa = got("oct_a");
        tap(B_OCTDN);
        expect("oct_a", oa - 1 >= -2 ? oa - 1 : oa);
    }
    {
        int v = got("vowel");
        tap(B_ARP);
        expect("vowel", !v);
        tap(B_ARP);
    }
    tap(B_FX);
    turn(EN_K1, 5);
    tap(B_SEL);
    turn(EN_ALGO, 1);
    tap(B_GLO);
    turn(EN_SELECT, 20);
    turn(EN_K2, 1);
    tap(B_HOME);
    expect("sec", 0);

    printf("PRESETS: browse, load when it rests\n");
    turn(EN_PRESET, 2);
    run(600);
    expect("preset", 3);
    expect("dirty", 0);

    printf("SAVE: to user slot 1, then reboot\n");
    turn(EN_K1 + 3, 3);                  /* an edit on HOME (reverb) */
    expect("dirty", 1);
    tap(B_SAVE);
    expect("sec", 6);
    turn(EN_K3, 2);
    tap(B_SAVE);
    expect("dirty", 0);
    expect("user_used", 1);
    expect("preset", 7);
    printf("  store writes: %d\n", store_writes);

    printf("the Mac's link: HELLO, a key, a sound kept in slot 4\n");
    {
        static const uint8_t hello[] = {0x7D, 0x44, 0x53, 0x01};
        static const uint8_t key7[] = {0x7D, 0x44, 0x53, 0x03, 0, 0, 0x51, 0x3A};
        static uint8_t patch[3 + 21 + 2 * DP_COUNT + 1 + 5];
        uint32_t n = 0, i;
        app_sysex(hello, sizeof hello);
        expect("link", 1);
        if (sx_n < 9 || sx_last[4] != 2) {
            printf("  FAIL no INFO\n");
            fails++;
        }
        app_sysex(key7, sizeof key7);
        expect("key", 7);
        patch[n++] = 0x7D, patch[n++] = 0x44, patch[n++] = 0x53;
        patch[n++] = 5, patch[n++] = 3, patch[n++] = 3;               /* play + keep, slot 4 */
        patch[n++] = DP_COUNT >> 7, patch[n++] = DP_COUNT & 0x7F;
        memcpy(patch + n, "FROM MAC", 8);
        n += 16;
        for (i = 0; i < DP_COUNT; i++)
            patch[n++] = 0x3F, patch[n++] = 0x7F;                    /* every value mid */
        patch[n++] = 1;
        patch[n++] = 2, patch[n++] = 0, patch[n++] = 20, patch[n++] = 0x5D, patch[n++] = 0x60;   /* LFO 3 */
        app_sysex(patch, n);
        expect("user_used", 1 | 8);
        expect("preset", 10);
        run(4000);
        expect("routes", 1);
        /* the FM-1's own key turn goes to the Mac */
        keys = 1u << 9;
        run(48);
        keys = 0;
        run(48);
        if (sx_n != 10 || sx_last[4] != 3 || sx_last[6] != 0) {
            printf("  FAIL the key turn did not go to the Mac\n");
            fails++;
        }
        printf("  %u frames to the Mac\n", sx_count);
    }

    printf("PLAY off: silent, then the settings kept\n");
    tap(B_PLAY);
    expect("power", 0);
    run(3000);
    level_db();
    run(1000);
    printf("  sound 3-4 s after PLAY off: %.1f dBFS rms\n", level_db());
    printf("  store writes (the settings kept once silent): %d\n", store_writes);

    printf("reboot\n");
    memset(&ui, 0, sizeof ui);
    eng = 0;
    eng_ready = 0;
    app_init();
    app_ui_init();
    run(500);
    expect("preset", 10);
    expect("power", 0);
    tap(B_PLAY);
    run(3000);
    printf("  sound after PLAY on: %.1f dBFS rms, peak %.1f dBFS\n", level_db(), 20 * log10(peak_q23 / 8388607.0 + 1e-12));

    printf("every page drawn: %u blits, %u draws, %u pixels off their canvas, %u texts at the edge\n", blits, draws,
           out_of_canvas, text_off);
    printf("LEDs: buttons %05x, keys lit %07x, keys dim %07x\n", lit_btn, lit_keys, dim_keys);
    printf("dsp memory: %zu of %u bytes\n", drone_mem_size(SR_FM1), DSP_MEM);
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
