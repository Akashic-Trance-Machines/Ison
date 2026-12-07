/* Ison, a drone choir synth for the M-VAVE FM-1.
 *
 * The same two-voice drone engine as the macOS app (../core: voice A a continuous swarm, voice B a choir through a
 * vowel filter), with a screen in the spirit of Shrub: a header with the section's name and an output meter, a row
 * of pills, a picture of what is being edited, and four knobs under it that KNOB 1-4 turn.
 *
 * Panel:
 *   HOME        key, scale, preset and the notes both swarms play; knobs CHORD A, CHORD B, VOWEL MIX, REVERB
 *   EDIT        VOICE A, again VOICE B; SELECT steps the pages (PITCH, OSC, FILTER; B: VOWEL, VOICE too)
 *   ENV         straight to voice B's VOWEL page
 *   LFO         the LFO; hold LFO and turn a knob anywhere: how far the LFO moves that knob
 *   FX          chorus A / B, reverb, decay
 *   SEL         key, scale, tuning, just intonation
 *   GLO         the global list (SELECT a row, any knob changes it)
 *   SAVE        to a user slot: SELECT/K1 slot, K2 cursor, K3 letter, SAVE again
 *   PLAY        drone on / off          ARP   vowel filter on / off       OCT- / OCT+   both voices an octave
 *   ALGORITHM   the part's type: a voice's WAVE, the LFO's shape, the scale; KEY on HOME
 *   PRESETS     browse the factory and user presets (loads when the knob rests)
 *   keys        the key of the drone (the note's pitch class); lit: the chord's notes, dim: the scale
 *   MASTER      volume
 *
 * Part of the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in
 * scope. The DSP core is its own unit (dsp.c, -O2). */
#include "fastmath.h"
#include "dronedsp.h"

#define SR_FM1 44117.647f                /* the FM-1's real rate: 24 MHz / 544 */
#define DSP_MEM (248u * 1024u)

static uint8_t dsp_mem[DSP_MEM] PLAT_POOL __attribute__((aligned(8)));
static DroneEngine *eng;
static volatile int eng_ready;
static float bufL[APP_BLOCK], bufR[APP_BLOCK];
static float gain_now;

#define VA(x) (DP_VOICE_BASE + (x))
#define VB(x) (DP_VOICE_BASE + DV_COUNT + (x))
#define NUSER 8
#define NAME_LEN 16

/* ------------------------------------------------------------------ names --- */
static const char *const NOTE_N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const SCALE_N[DRONE_NUM_SCALES] = {"MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN",
                                                      "MIXOLYDIAN", "HARM MINOR", "BHAIRAV", "HIJAZ", "TODI"};
static const char *const CHORD_N[DRONE_NUM_CHORDS] = {"UNISON", "OCTAVE", "FIFTH", "FIFTH+8VA", "TRIAD",
                                                      "SUS2", "SUS4", "SIXTH", "SEVENTH", "7SUS4", "ADD9",
                                                      "NINTH", "QUARTAL"};
static const char *const WAVE_N[DRONE_NUM_WAVES] = {"CLASSIC", "ORGAN", "VOX", "REED", "GLASS"};
static const char *const VOWEL_N[DRONE_NUM_VOWELS] = {"A", "E", "I", "O", "U", "EU", "UU", "AW", "M"};
static const char *const LFO_N[DRONE_NUM_LFO_SHAPES] = {"SINE", "BREATH", "SHRUTI", "DRIFT", "RANDOM"};

/* ------------------------------------------------------------------ text --- */
static void tcat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void tcpy(char *d, const char *s, uint32_t max)
{
    uint32_t i;
    for (i = 0; i + 1 < max && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void tint(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void tfix(float v, int dec, char *b)      /* v with dec decimals (0..2) */
{
    int32_t scale = dec == 2 ? 100 : dec == 1 ? 10 : 1;
    int32_t x = (int32_t)fm_floorf(fm_fabsf(v) * (float)scale + 0.5f);
    char t[8];
    b[0] = 0;
    if (v < 0.0f && x)
        tcat(b, "-");
    tint(x / scale, t);
    tcat(b, t);
    if (dec) {
        int32_t f = x % scale;
        tcat(b, ".");
        if (dec == 2 && f < 10)
            tcat(b, "0");
        tint(f, t);
        tcat(b, t);
    }
}

static int tlen(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static int stepped(int id) { return drone_param_stepped(id); }
static int ival(float v) { return (int)fm_floorf(v + 0.5f); }
static float pget(int id) { return drone_get_param(eng, id); }

static int voice_of(int id) { return id >= DP_VOICE_BASE ? (id - DP_VOICE_BASE) / DV_COUNT : -1; }
static int dv_of(int id) { return id >= DP_VOICE_BASE ? (id - DP_VOICE_BASE) % DV_COUNT : -1; }

static const char *param_label(int id)
{
    switch (dv_of(id)) {
    case DV_CHORD: return "CHORD";
    case DV_OCT: return "OCT";
    case DV_SPREAD: return "SPREAD";
    case DV_FLUTTER: return "FLUTTER";
    case DV_WAVE: return "WAVE";
    case DV_POS: return "POSITION";
    case DV_SWARM: return voice_of(id) ? "CHOIR" : "SWARM";
    case DV_DETUNE: return "DETUNE";
    case DV_LPF: return "LPF";
    case DV_RES: return "RES";
    case DV_DRIVE: return "DRIVE";
    case DV_VOL: return "VOL";
    case DV_CHORUS: return "CHORUS";
    case DV_VOWEL_ON: return "VOWEL";
    case DV_VOWEL1: return "VOWEL 1";
    case DV_VOWEL2: return "VOWEL 2";
    case DV_VMIX: return "MIX";
    case DV_VRES: return "RES";
    case DV_LOWS: return "LOWS";
    case DV_STEREO: return "STEREO";
    case DV_FOLLOW: return "FOLLOW";
    default: break;
    }
    if (id >= DP_SEQ_DEG0 && id < DP_SEQ_DEG0 + DRONE_SEQ_STEPS)
        return "CHORD";
    if (id >= DP_SEQ_OCT0 && id < DP_SEQ_OCT0 + DRONE_SEQ_STEPS)
        return "OCT";
    switch (id) {
    case DP_LFO2_SHAPE:
    case DP_LFO3_SHAPE: return "SHAPE";
    case DP_LFO2_SPEED:
    case DP_LFO3_SPEED: return "SPEED";
    case DP_LFO2_DEPTH:
    case DP_LFO3_DEPTH: return "DEPTH";
    case DP_SEQ_ON: return "RUN";
    case DP_SEQ_BPM: return "BPM";
    case DP_SEQ_BEATS: return "BEATS";
    case DP_SEQ_LEN: return "LENGTH";
    case DP_KEY: return "KEY";
    case DP_SCALE: return "SCALE";
    case DP_LFO_SHAPE: return "SHAPE";
    case DP_LFO_SPEED: return "SPEED";
    case DP_LFO_DEPTH: return "DEPTH";
    case DP_REVERB: return "REVERB";
    case DP_VOLUME: return "VOLUME";
    case DP_SPEED: return "MOTION";
    case DP_TUNE_REF: return "A4";
    case DP_JUST: return "TUNING";
    case DP_GLIDE: return "GLIDE";
    case DP_REV_DECAY: return "DECAY";
    case DP_VOICE_SIZE: return "SIZE";
    case DP_BREATH: return "AIR";
    case DP_BREATHE: return "BREATHE";
    case DP_BR_PHRASE: return "PHRASE";
    case DP_BR_VARIETY: return "VARIETY";
    case DP_BR_INHALE: return "INHALE";
    case DP_BR_ATONCE: return "AT ONCE";
    case DP_WIDTH: return "WIDTH";
    case DP_POWER: return "POWER";
    case DP_SHIMMER: return "SHIMMER";
    default: return "";
    }
}

static void hz_text(float f, char *b)
{
    if (f >= 1000.0f) {
        tfix(f / 1000.0f, 1, b);
        tcat(b, "K");
    } else {
        tint(ival(f), b);
    }
}

/* a scale degree as a Roman numeral, by its triad: IV major, vi minor, viio diminished, III+ augmented */
static void roman(int degree, char *b)
{
    static const char *const R[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    static const char *const r[7] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    int d = ((degree % 7) + 7) % 7, q = drone_triad_quality(ival(pget(DP_SCALE)), d);
    tcpy(b, q == 1 || q == 2 ? r[d] : R[d], 8);
    if (q == 2)
        tcat(b, "o");
    else if (q == 3)
        tcat(b, "+");
}

static void param_text(int id, float v, char *b)
{
    int i = ival(v);
    b[0] = 0;
    if (id >= DP_SEQ_DEG0 && id < DP_SEQ_DEG0 + DRONE_SEQ_STEPS) {
        roman(i, b);
        return;
    }
    if (id >= DP_SEQ_OCT0 && id < DP_SEQ_OCT0 + DRONE_SEQ_STEPS) {
        tcpy(b, i > 0 ? "+8" : i < 0 ? "-8" : "0", 4);
        return;
    }
    switch (dv_of(id)) {
    case DV_CHORD: tcpy(b, CHORD_N[i % DRONE_NUM_CHORDS], 16); return;
    case DV_OCT:
        if (i > 0)
            tcat(b, "+");
        tint(i, b + (i > 0));
        return;
    case DV_WAVE: tcpy(b, WAVE_N[i % DRONE_NUM_WAVES], 16); return;
    case DV_LPF: hz_text(30.0f * fm_exp2f(v * 9.4f), b); return;
    case DV_LOWS: hz_text(20.0f * fm_powf(25.0f, v), b); return;
    case DV_VOWEL_ON:
    case DV_FOLLOW: tcpy(b, i ? "ON" : "OFF", 8); return;
    case DV_VOWEL1:
    case DV_VOWEL2: tcpy(b, VOWEL_N[i % DRONE_NUM_VOWELS], 8); return;
    case -1: break;
    default: tint(ival(v * 100.0f), b); return;
    }
    switch (id) {
    case DP_KEY: tcpy(b, NOTE_N[i % 12], 8); return;
    case DP_SCALE: tcpy(b, SCALE_N[i % DRONE_NUM_SCALES], 16); return;
    case DP_LFO_SHAPE:
    case DP_LFO2_SHAPE:
    case DP_LFO3_SHAPE: tcpy(b, LFO_N[i % DRONE_NUM_LFO_SHAPES], 16); return;
    case DP_SEQ_ON: tcpy(b, i ? "RUN" : "STOP", 8); return;
    case DP_SEQ_BPM:
    case DP_SEQ_BEATS:
    case DP_SEQ_LEN: tint(i, b); return;
    case DP_LFO_SPEED:
    case DP_LFO2_SPEED:
    case DP_LFO3_SPEED: {
        float f = 0.02f * fm_exp2f(v * 9.0f);
        if (f < 1.0f) {
            tfix(1.0f / f, 1, b);
            tcat(b, "S");
        } else {
            tfix(f, 1, b);
            tcat(b, "HZ");
        }
        return;
    }
    case DP_TUNE_REF: tfix(v, 1, b); return;
    case DP_JUST: tcpy(b, i ? "JUST" : "EQUAL", 8); return;
    case DP_GLIDE:
    case DP_BR_PHRASE:
    case DP_BR_INHALE:
        tfix(v, 1, b);
        tcat(b, "S");
        return;
    case DP_REV_DECAY:
        tint(ival(2.0f * fm_powf(20.0f, v)), b);
        tcat(b, "S");
        return;
    case DP_VOICE_SIZE: {
        int32_t p = ival((fm_exp2f((v - 0.5f) * 0.9f) - 1.0f) * 100.0f);
        if (p > 0)
            tcat(b, "+");
        tint(p, b + (p > 0));
        tcat(b, "%");
        return;
    }
    case DP_POWER: tcpy(b, i ? "ON" : "OFF", 8); return;
    default: tint(ival(v * 100.0f), b); return;
    }
}

/* -------------------------------------------------------------- patches --- */
/* A sound as it is kept: its values, and its LFO routes (the amounts that are not 0, at most NROUTES) */
#define NROUTES 24
typedef struct {
    uint8_t lfo, id;
    int16_t amt;                         /* the amount x 30000 */
} route_t;
typedef struct {
    char name[NAME_LEN];
    float v[DP_COUNT];
    uint8_t nroutes, rsv[3];
    route_t r[NROUTES];
} patch_t;

#define SET_MAGIC 0x44524E31u            /* "DRN1": the current sound */
#define USER_MAGIC 0x44524E55u           /* "DRNU": the user presets */
typedef struct {
    uint32_t magic;
    uint16_t count, preset;              /* count: DP_COUNT when saved; preset: the list's index it came from */
    patch_t p;
    uint8_t max_layers;
    uint8_t rsv[3];
} settings_t;
typedef struct {
    uint32_t magic;
    uint16_t count, used;                /* used: bit per slot */
    patch_t slot[NUSER];
} user_t;

_Static_assert(sizeof(user_t) <= 3840u, "a store object holds 3840 bytes at most");

/* the same records as the first version saved them (DRONE_COUNT_V1 parameters, one LFO): read once, moved on */
typedef struct {
    char name[NAME_LEN];
    float v[DRONE_COUNT_V1];
    float m[DRONE_COUNT_V1];
} patch_v1_t;
typedef struct {
    uint32_t magic;
    uint16_t count, preset;
    patch_v1_t p;
    uint8_t max_layers;
    uint8_t rsv[3];
} settings_v1_t;
typedef struct {
    uint32_t magic;
    uint16_t count, used;
    patch_v1_t slot[NUSER];
} user_v1_t;
static uint32_t store_raw[3840u / 4u];   /* an object as it was saved, before it is checked */
static float tmp_v[DP_COUNT], tmp_m[DRONE_NUM_LFOS * DP_COUNT];

static settings_t set;
static user_t user;
static int dirty;                        /* the sound changed since it was loaded or saved */
static int unsaved;                      /* the sound changed since the settings were last written */
static char cur_name[NAME_LEN];
static int cur_preset;                   /* index in the preset list (factory then user) */
static int max_layers = DRONE_MAX_LAYERS;

static int nfactory(void) { return drone_preset_count(); }
static int npresets(void) { return nfactory() + NUSER; }
static int preset_exists(int i) { return i < nfactory() || (i < npresets() && (user.used >> (i - nfactory()) & 1u)); }

static void preset_name(int i, char *b)
{
    if (i < nfactory()) {
        tcpy(b, drone_preset_name(i), NAME_LEN);
    } else {
        tcpy(b, user.slot[i - nfactory()].name, NAME_LEN);
    }
}

/* the dense amounts (DRONE_NUM_LFOS x DP_COUNT) of a patch's routes, and back */
static void routes_expand(const patch_t *p, float *m)
{
    int i;
    for (i = 0; i < DRONE_NUM_LFOS * DP_COUNT; i++)
        m[i] = 0.0f;
    for (i = 0; i < p->nroutes && i < NROUTES; i++)
        if (p->r[i].lfo < DRONE_NUM_LFOS && p->r[i].id < DP_COUNT)
            m[p->r[i].lfo * DP_COUNT + p->r[i].id] = (float)p->r[i].amt / 30000.0f;
}

static void routes_pack(patch_t *p, const float *m)
{
    int l, i;
    p->nroutes = 0;
    for (l = 0; l < DRONE_NUM_LFOS; l++)
        for (i = 0; i < DP_COUNT; i++) {
            float a = m[l * DP_COUNT + i];
            if (a != 0.0f && p->nroutes < NROUTES) {
                route_t *r = &p->r[p->nroutes++];
                r->lfo = (uint8_t)l;
                r->id = (uint8_t)i;
                r->amt = (int16_t)(a * 30000.0f);
            }
        }
}

/* a sound into the engine: at once, or moved there over the glide time (a preset chosen while it plays) */
static void patch_apply(const patch_t *p, int morph)
{
    int i, l;
    float power = pget(DP_POWER);
    routes_expand(p, tmp_m);
    if (morph) {
        for (i = 0; i < DP_COUNT; i++)
            tmp_v[i] = p->v[i];
        tmp_v[DP_POWER] = power;
        drone_morph(eng, tmp_v, tmp_m, pget(DP_GLIDE));
    } else {
        for (i = 0; i < DP_COUNT; i++) {
            drone_set_param(eng, i, p->v[i]);
            for (l = 0; l < DRONE_NUM_LFOS; l++)
                drone_set_lfo_mod(eng, l, i, tmp_m[l * DP_COUNT + i]);
        }
        drone_set_param(eng, DP_POWER, power);   /* a preset never switches the drone on or off */
    }
    tcpy(cur_name, p->name, NAME_LEN);
}

static void patch_take(patch_t *p)
{
    int i, l;
    for (i = 0; i < DP_COUNT; i++) {
        p->v[i] = drone_get_param(eng, i);
        for (l = 0; l < DRONE_NUM_LFOS; l++)
            tmp_m[l * DP_COUNT + i] = drone_get_lfo_mod(eng, l, i);
    }
    routes_pack(p, tmp_m);
    tcpy(p->name, cur_name, NAME_LEN);
}

static void factory_patch(int i, patch_t *p)
{
    drone_preset_get(i, p->v, tmp_m);
    routes_pack(p, tmp_m);
    preset_name(i, p->name);
}

static patch_t load_tmp;
static void preset_load(int i, int morph)
{
    if (!preset_exists(i))
        return;
    if (i < nfactory()) {
        factory_patch(i, &load_tmp);
        patch_apply(&load_tmp, morph);
    } else {
        patch_apply(&user.slot[i - nfactory()], morph);
    }
    cur_preset = i;
    dirty = 0;
    unsaved = 1;
}

static int settings_save(void)
{
    set.magic = SET_MAGIC;
    set.count = DP_COUNT;
    set.preset = (uint16_t)cur_preset;
    set.max_layers = (uint8_t)max_layers;
    patch_take(&set.p);
    if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) != 0)
        return -1;
    unsaved = 0;
    return 0;
}

static void bytes_copy(void *d, const void *s, uint32_t n)
{
    uint8_t *dd = (uint8_t *)d;
    const uint8_t *ss = (const uint8_t *)s;
    while (n--)
        *dd++ = *ss++;
}

static void patch_from_v1(patch_t *d, const patch_v1_t *s)
{
    int i;
    tcpy(d->name, s->name, NAME_LEN);
    drone_migrate(s->v, DRONE_COUNT_V1, d->v, 0);
    for (i = 0; i < DRONE_NUM_LFOS * DP_COUNT; i++)
        tmp_m[i] = 0.0f;
    drone_migrate(s->m, DRONE_COUNT_V1, tmp_m, 1);   /* its one LFO becomes LFO 1 */
    routes_pack(d, tmp_m);
}

static void settings_load(void)
{
    int n = plat_store_load(OBJ_USER, store_raw, sizeof store_raw), i;
    const user_v1_t *u1 = (const user_v1_t *)store_raw;
    const settings_v1_t *s1 = (const settings_v1_t *)store_raw;
    uint8_t *z = (uint8_t *)&user;
    for (i = 0; i < (int)sizeof user; i++)
        z[i] = 0;
    if (n == (int)sizeof user && ((const user_t *)store_raw)->magic == USER_MAGIC &&
        ((const user_t *)store_raw)->count == DP_COUNT) {
        bytes_copy(&user, store_raw, sizeof user);
    } else if (n == (int)sizeof(user_v1_t) && u1->magic == USER_MAGIC && u1->count == DRONE_COUNT_V1) {
        user.used = u1->used;            /* the first version's user presets, moved on */
        for (i = 0; i < NUSER; i++)
            patch_from_v1(&user.slot[i], &u1->slot[i]);
    }
    user.magic = USER_MAGIC;
    user.count = DP_COUNT;

    n = plat_store_load(OBJ_SETTINGS, store_raw, sizeof store_raw);
    if (n == (int)sizeof(settings_v1_t) && s1->magic == SET_MAGIC && s1->count == DRONE_COUNT_V1) {
        set.magic = SET_MAGIC;           /* the first version's sound, moved on */
        set.count = DP_COUNT;
        set.preset = s1->preset;
        set.max_layers = s1->max_layers;
        patch_from_v1(&set.p, &s1->p);
        n = (int)sizeof set;
    } else if (n == (int)sizeof set) {
        bytes_copy(&set, store_raw, sizeof set);
    }
    if (n == (int)sizeof set && set.magic == SET_MAGIC && set.count == DP_COUNT) {
        patch_apply(&set.p, 0);
        drone_set_param(eng, DP_POWER, set.p.v[DP_POWER]);
        cur_preset = set.preset < npresets() ? set.preset : 0;
        if (set.max_layers >= 1 && set.max_layers <= DRONE_MAX_LAYERS)
            max_layers = set.max_layers;
        dirty = 0;
    } else {
        preset_load(1, 0);               /* Monks in a Cave */
        drone_set_param(eng, DP_POWER, 1.0f);
    }
    unsaved = 0;
}

/* ------------------------------------------------------------------ audio --- */
static void midi_in(void)                /* MIDI in: a note sets the key, CC 1 the vowel */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = pkt >> 24;
        if ((st & 0xF0u) == 0x90u && d2)
            drone_set_param(eng, DP_KEY, (float)(d1 % 12u));
        else if ((st & 0xF0u) == 0xB0u && d1 == 1u)
            drone_set_param(eng, VB(DV_VMIX), (float)d2 / 127.0f);
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    float gain = (float)master_q12 / 4096.0f * 8388607.0f;   /* MASTER, read once a block */
    if (!eng_ready || n > APP_BLOCK) {
        for (i = 0; i < 2u * n; i++)
            lr[i] = 0;
        return;
    }
    midi_in();
    drone_render(eng, bufL, bufR, (int)n);
    for (i = 0; i < n; i++) {
        gain_now += (gain - gain_now) * 0.004f;               /* ~5 ms: turning MASTER does not click */
        lr[2 * i] = (int32_t)(bufL[i] * gain_now);
        lr[2 * i + 1] = (int32_t)(bufR[i] * gain_now);
    }
}

void app_panic(void)
{
    if (eng)
        drone_set_param(eng, DP_POWER, 0.0f);
    gain_now = 0.0f;
}

void app_init(void)
{
    eng = drone_create_in(dsp_mem, sizeof dsp_mem, SR_FM1, SR_FM1);
    if (!eng)
        return;
    settings_load();
    drone_set_max_layers(eng, max_layers);
    drone_prepare(eng);                  /* both voices' wavetables, before the first sound */
    eng_ready = 1;
}

/* ---------------------------------------------------------------- colours --- */
#define K_BG RGB(14, 14, 18)
#define K_PANEL RGB(22, 22, 28)
#define K_GRID RGB(32, 32, 40)
#define K_LINE RGB(46, 46, 56)
#define K_DIM RGB(84, 84, 96)
#define K_GRAY RGB(150, 150, 160)
#define K_TEXT RGB(228, 228, 234)
#define K_A RGB(250, 168, 76)            /* voice A: amber */
#define K_B RGB(97, 214, 219)            /* voice B: teal */
#define K_LFO RGB(204, 133, 255)         /* LFO 1: violet */
#define K_LFO2 RGB(242, 124, 156)        /* LFO 2: rose */
#define K_LFO3 RGB(168, 214, 104)        /* LFO 3: green */
#define K_SEQ RGB(236, 198, 96)          /* the sequencer: gold */
#define K_FX RGB(255, 122, 92)
#define K_SCALE RGB(118, 222, 136)
#define K_HOME RGB(238, 238, 242)
#define K_GREEN RGB(90, 220, 110)
#define K_YELLOW RGB(240, 210, 70)
#define K_RED RGB(240, 70, 60)
static const uint16_t LFO_COL[DRONE_NUM_LFOS] = {K_LFO, K_LFO2, K_LFO3};

/* -------------------------------------------------------------- sections --- */
enum { SEC_HOME, SEC_VOICE, SEC_LFO, SEC_FX, SEC_SCALE, SEC_GLOBAL, SEC_SAVE, SEC_SEQ, NSEC };
#define CUR(x) (1000 + (x))              /* a knob spec: the current voice's parameter x */
typedef struct {
    const char *name;
    int16_t k[4];
} page_t;

static const page_t PG_HOME = {"HOME", {VA(DV_CHORD), VB(DV_CHORD), VB(DV_VMIX), DP_REVERB}};
static const page_t PG_VOICE[5] = {
    {"PITCH", {CUR(DV_CHORD), CUR(DV_OCT), CUR(DV_SPREAD), CUR(DV_FLUTTER)}},
    {"OSC", {CUR(DV_WAVE), CUR(DV_POS), CUR(DV_SWARM), CUR(DV_DETUNE)}},
    {"FILTER", {CUR(DV_LPF), CUR(DV_RES), CUR(DV_DRIVE), CUR(DV_VOL)}},
    {"VOWEL", {CUR(DV_VOWEL1), CUR(DV_VMIX), CUR(DV_VRES), CUR(DV_VOWEL2)}},
    {"VOICE", {CUR(DV_VOWEL_ON), CUR(DV_LOWS), DP_VOICE_SIZE, DP_BREATHE}},
};
static const page_t PG_FX[2] = {{"FX", {VA(DV_CHORUS), VB(DV_CHORUS), DP_REVERB, DP_REV_DECAY}},
                                {"SPACE", {VA(DV_STEREO), VB(DV_STEREO), DP_SHIMMER, DP_WIDTH}}};
static const page_t PG_SCALE = {"SCALE", {DP_KEY, DP_SCALE, DP_TUNE_REF, DP_JUST}};
/* SEQ: the step being edited, which voices follow, and the edited step's degree and octave */
#define SPEC_STEP (-10)
#define SPEC_FOLLOW (-11)
#define SPEC_DEG 2000
#define SPEC_OCT 2001
static const page_t PG_SEQ[2] = {{"STEPS", {SPEC_STEP, SPEC_DEG, SPEC_OCT, DP_SEQ_LEN}},
                                 {"TIME", {DP_SEQ_ON, DP_SEQ_BPM, DP_SEQ_BEATS, SPEC_FOLLOW}}};
/* the parameters an LFO may move, in the order MATRIX offers them */
static const int16_t DEST[] = {DP_VOICE_SIZE, DP_REVERB, DP_SHIMMER, DP_REV_DECAY, DP_WIDTH, DP_SPEED, DP_BREATH,
                               DP_BREATHE, DP_BR_PHRASE,
                               DP_LFO_SPEED, DP_LFO_DEPTH, DP_LFO2_SPEED, DP_LFO2_DEPTH, DP_LFO3_SPEED, DP_LFO3_DEPTH,
                               DP_SEQ_BPM,
                               VA(DV_POS), VA(DV_SWARM), VA(DV_DETUNE), VA(DV_FLUTTER), VA(DV_SPREAD), VA(DV_STEREO),
                               VA(DV_LPF), VA(DV_RES), VA(DV_DRIVE), VA(DV_VOL), VA(DV_CHORUS),
                               VB(DV_POS), VB(DV_SWARM), VB(DV_DETUNE), VB(DV_FLUTTER), VB(DV_SPREAD), VB(DV_STEREO),
                               VB(DV_LPF), VB(DV_RES), VB(DV_DRIVE), VB(DV_VOL), VB(DV_CHORUS), VB(DV_VMIX),
                               VB(DV_VRES), VB(DV_LOWS)};
#define NDEST ((int)(sizeof DEST / sizeof DEST[0]))

/* the GLOBAL list: parameters, then the CPU guard's ceiling (-1) and the load (-2, shown only) */
static const int16_t GLOBAL_ROWS[] = {DP_GLIDE, DP_SPEED, DP_WIDTH, DP_VOLUME, DP_VOICE_SIZE, DP_BREATH,
                                      DP_TUNE_REF, DP_JUST, VB(DV_LOWS), -1, -2};
#define NGLOBAL ((int)(sizeof GLOBAL_ROWS / sizeof GLOBAL_ROWS[0]))

static struct {
    int sec, part, vpage[2], fxpage;
    int lfo, lfopage;                    /* LFO: the LFO shown; page 0 the LFO, 1 BREATHE, 2 MATRIX */
    int mrow, mlfo, mdest;               /* MATRIX: the row; a new route's LFO and destination */
    int seqpage, sstep;                  /* SEQ: STEPS or TIME, the step being edited */
    int glob;                            /* GLOBAL: the row */
    int save_slot, save_cur;             /* SAVE: the slot, the cursor in the name */
    char save_name[NAME_LEN];
    int back;                            /* the section SAVE returns to */
    char msg[2][24];
    uint32_t msg_until;
    char flash[20];                      /* a stepped value just changed: big over the picture */
    uint32_t flash_until;
    int browse;                          /* PRESETS turned: the preset shown (-1 none) */
    uint32_t browse_at;
    uint32_t btn, keys;
    uint32_t lfo_down;                   /* LFO held since (0: not held) */
    int lfo_used;                        /* turned a knob while LFO was held */
    uint32_t enc_at[NE];
    float meter, meter_l, meter_r;
    int top, disp, deck;                 /* redraw flags */
    uint32_t top_at, disp_at, deck_at;
    uint32_t off_at;                     /* PLAY switched the drone off at: the settings saved once it is silent */
    int cpu, cpu_hi, cpu_lo;
    uint32_t cpu_at;
} ui;

static const page_t *cur_page(void)
{
    switch (ui.sec) {
    case SEC_VOICE: return &PG_VOICE[ui.vpage[ui.part]];
    case SEC_SEQ: return &PG_SEQ[ui.seqpage];
    case SEC_FX: return &PG_FX[ui.fxpage];
    case SEC_SCALE: return &PG_SCALE;
    default: return &PG_HOME;
    }
}

static int voice_pages(int part) { return part ? 5 : 3; }

static int knob_id(int i)                /* the parameter knob i turns on this page (-1: none) */
{
    int k;
    if (ui.sec == SEC_GLOBAL || ui.sec == SEC_SAVE)
        return -1;
    if (ui.sec == SEC_LFO)                /* the LFO shown: shape, speed, depth; and MOTION. MATRIX: its own knobs */
    {
        static const int16_t BREATHE_K[4] = {DP_BR_PHRASE, DP_BR_VARIETY, DP_BR_INHALE, DP_BR_ATONCE};
        return ui.lfopage == 2 ? -1 : ui.lfopage == 1 ? BREATHE_K[i] : i < 3 ? drone_lfo_param(ui.lfo, i) : DP_SPEED;
    }
    k = cur_page()->k[i];
    if (k == SPEC_DEG)
        return DP_SEQ_DEG0 + ui.sstep;
    if (k == SPEC_OCT)
        return DP_SEQ_OCT0 + ui.sstep;
    if (k >= 1000)
        return DP_VOICE_BASE + ui.part * DV_COUNT + (k - 1000);
    return k;                             /* (SPEC_STEP, SPEC_FOLLOW: below 0, drawn and turned apart) */
}

static int knob_spec(int i) { return ui.sec == SEC_SEQ ? PG_SEQ[ui.seqpage].k[i] : 0; }

static uint16_t sec_colour(void)
{
    switch (ui.sec) {
    case SEC_VOICE: return ui.part ? K_B : K_A;
    case SEC_LFO: return LFO_COL[ui.lfo];
    case SEC_FX: return K_FX;
    case SEC_SEQ: return K_SEQ;
    case SEC_SCALE: return K_SCALE;
    case SEC_SAVE: return K_YELLOW;
    case SEC_GLOBAL: return K_GRAY;
    default: return K_HOME;
    }
}

static uint16_t param_colour(int id)
{
    int v = voice_of(id);
    if (v == 0)
        return K_A;
    if (v == 1)
        return K_B;
    for (int l = 0; l < DRONE_NUM_LFOS; l++)
        for (int w = 0; w < 3; w++)
            if (drone_lfo_param(l, w) == id)
                return LFO_COL[l];
    if (id >= DP_SEQ_ON && id < DP_VOICE_BASE)
        return K_SEQ;
    return ui.sec == SEC_HOME ? K_HOME : sec_colour();
}

static void redraw_all(void) { ui.top = ui.disp = ui.deck = 1; }

/* The LFO section's tabs, one row as the screen shows them: LFO 1, 2, 3 (ui.lfo, page 0), BREATHE, MATRIX (pages 1,
 * 2). LFO again and SELECT both walk it (they walked the LFOs and the pages apart: two of the five tabs each). */
#define LFO_TABS (DRONE_NUM_LFOS + 2)
static int lfo_tab(void) { return ui.lfopage ? DRONE_NUM_LFOS - 1 + ui.lfopage : ui.lfo; }
static void lfo_tab_set(int t)
{
    t = (t % LFO_TABS + LFO_TABS) % LFO_TABS;
    if (t < DRONE_NUM_LFOS) {
        ui.lfo = t;
        ui.lfopage = 0;
    } else {
        ui.lfopage = t - DRONE_NUM_LFOS + 1;   /* (ui.lfo stays: the LFO a held LFO button assigns) */
    }
}

void app_say(const char *a, const char *b)
{
    char t[48];
    tcpy(ui.msg[0], a ? a : "", 24);
    tcpy(ui.msg[1], b ? b : "", 24);
    ui.msg_until = plat_ms() + 1300u;
    ui.top = 1;
    if (ann_on()) {
        t[0] = 0;
        tcat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            tcat(t, " ");
            tcat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void flash(const char *s)
{
    tcpy(ui.flash, s, sizeof ui.flash);
    ui.flash_until = plat_ms() + 700u;
    ui.disp = 1;
}

static void go(int sec)
{
    if (ui.sec != sec)
        ui.sec = sec;
    redraw_all();
}

/* ------------------------------------------------------------- editing --- */
static float accel(int enc, int det, uint32_t now)
{
    uint32_t dt = now - ui.enc_at[enc];
    float a = (float)(det < 0 ? -det : det);
    ui.enc_at[enc] = now;
    if (dt < 35u)
        a *= 4.0f;
    else if (dt < 90u)
        a *= 2.0f;
    return det < 0 ? -a : a;
}

static void edited(void)
{
    if (!dirty) {
        dirty = 1;
        ui.top = 1;
    }
    unsaved = 1;
    ui.deck = ui.disp = 1;
}

static void param_turn(int id, int det, float a)
{
    float lo, hi, v = pget(id), old = v;
    char t[20];
    drone_param_range(id, &lo, &hi);
    if (stepped(id)) {
        v += (float)det;
        if (id == DP_KEY)                 /* the key wraps round */
            v = (float)(((ival(v) % 12) + 12) % 12);
    } else {
        float step = id == DP_TUNE_REF ? 0.1f : (hi - lo) * 0.01f;
        v += a * step;
    }
    v = v < lo ? lo : v > hi ? hi : v;
    if (v == old)
        return;
    drone_set_param(eng, id, v);
    edited();
    if (stepped(id)) {
        param_text(id, v, t);
        flash(t);
    }
}

static void mod_turn(int id, float a)
{
    float m = drone_get_lfo_mod(eng, ui.lfo, id) + a * 0.02f;
    m = m < -1.0f ? -1.0f : m > 1.0f ? 1.0f : m;
    if (m > -0.015f && m < 0.015f)
        m = 0.0f;
    drone_set_lfo_mod(eng, ui.lfo, id, m);
    edited();
}

static void octave_shift(int d)
{
    int v;
    for (v = 0; v < 2; v++) {
        int id = DP_VOICE_BASE + v * DV_COUNT + DV_OCT;
        float o = pget(id) + (float)d;
        if (o >= -2.0f && o <= 2.0f)
            drone_set_param(eng, id, o);
    }
    edited();
    app_say("OCTAVE", d < 0 ? "DOWN" : "UP");
}

static void save_enter(void)
{
    int i;
    ui.back = ui.sec == SEC_SAVE ? ui.back : ui.sec;
    ui.save_slot = cur_preset >= nfactory() ? cur_preset - nfactory() : 0;
    if (cur_preset < nfactory())          /* a factory sound: the first free slot */
        for (i = 0; i < NUSER; i++)
            if (!(user.used >> i & 1u)) {
                ui.save_slot = i;
                break;
            }
    tcpy(ui.save_name, cur_name, NAME_LEN);
    for (i = 0; ui.save_name[i]; i++)     /* the screen's faces: capitals */
        if (ui.save_name[i] >= 'a' && ui.save_name[i] <= 'z')
            ui.save_name[i] = (char)(ui.save_name[i] - 32);
    ui.save_cur = 0;
    go(SEC_SAVE);
}

static void save_commit(void)
{
    patch_t *p = &user.slot[ui.save_slot];
    int ok;
    tcpy(cur_name, ui.save_name, NAME_LEN);
    patch_take(p);
    user.used |= 1u << ui.save_slot;
    user.magic = USER_MAGIC;
    user.count = DP_COUNT;
    ok = plat_store_save(OBJ_USER, &user, sizeof user) == 0;
    cur_preset = nfactory() + ui.save_slot;
    ok = ok && settings_save() == 0;
    dirty = 0;
    go(ui.back);
    app_say(ok ? "SAVED" : "SAVE", ok ? cur_name : "FAILED");
}

static const char LETTERS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

static void save_turn(int k, int det)
{
    int n = (int)sizeof LETTERS - 1, i, len;
    if (k == 0) {
        ui.save_slot = ((ui.save_slot + det) % NUSER + NUSER) % NUSER;
    } else if (k == 1) {
        ui.save_cur = ui.save_cur + det < 0 ? 0 : ui.save_cur + det > NAME_LEN - 2 ? NAME_LEN - 2 : ui.save_cur + det;
    } else if (k == 2) {
        len = tlen(ui.save_name);
        while (len <= ui.save_cur)        /* the cursor past the end: spaces up to it */
            ui.save_name[len++] = ' ';
        ui.save_name[len] = 0;
        for (i = 0; i < n && LETTERS[i] != ui.save_name[ui.save_cur]; i++) {
        }
        i = ((i + det) % n + n) % n;
        ui.save_name[ui.save_cur] = LETTERS[i];
        len = tlen(ui.save_name);         /* trailing spaces dropped */
        while (len > 0 && ui.save_name[len - 1] == ' ')
            ui.save_name[--len] = 0;
    }
    ui.disp = ui.deck = 1;
}

static void global_turn(int det, float a)
{
    int r = GLOBAL_ROWS[ui.glob];
    if (r == -1) {
        max_layers += det;
        max_layers = max_layers < 1 ? 1 : max_layers > DRONE_MAX_LAYERS ? DRONE_MAX_LAYERS : max_layers;
        drone_set_max_layers(eng, max_layers);
        unsaved = 1;
        ui.disp = ui.deck = 1;
    } else if (r >= 0) {
        param_turn(r, det, a);
    }
}

/* MATRIX: every route (an LFO and a parameter with an amount), LFO by LFO */
#define NMR 32
static int mr_lfo[NMR], mr_id[NMR], mr_n;
static void matrix_scan(void)
{
    int l, i;
    mr_n = 0;
    for (l = 0; l < DRONE_NUM_LFOS; l++)
        for (i = 0; i < DP_COUNT; i++)
            if (drone_get_lfo_mod(eng, l, i) != 0.0f && mr_n < NMR) {
                mr_lfo[mr_n] = l;
                mr_id[mr_n++] = i;
            }
}

static void matrix_find(int l, int id)   /* the cursor onto a route */
{
    int i;
    matrix_scan();
    for (i = 0; i < mr_n; i++)
        if (mr_lfo[i] == l && mr_id[i] == id)
            ui.mrow = i;
    if (ui.mrow > mr_n)
        ui.mrow = mr_n;
}

static int dest_index(int id)
{
    int i;
    for (i = 0; i < NDEST; i++)
        if (DEST[i] == id)
            return i;
    return 0;
}

/* K1 the row, K2 its LFO, K3 its destination, K4 its amount (0 removes it); the last row makes a new one */
static void matrix_turn(int k, int det, float a)
{
    matrix_scan();
    if (k == 0) {
        ui.mrow = clamp(ui.mrow + det, 0, mr_n);
    } else if (ui.mrow < mr_n) {
        int l = mr_lfo[ui.mrow], id = mr_id[ui.mrow], nl = l, nid = id, guard;
        float amt = drone_get_lfo_mod(eng, l, id);
        if (k == 1) {
            nl = ((l + det) % DRONE_NUM_LFOS + DRONE_NUM_LFOS) % DRONE_NUM_LFOS;
        } else if (k == 2) {
            int di = dest_index(id);
            for (guard = 0; guard < NDEST; guard++) {   /* the next destination this LFO does not move yet */
                di = ((di + (det > 0 ? 1 : -1)) % NDEST + NDEST) % NDEST;
                if (drone_get_lfo_mod(eng, l, DEST[di]) == 0.0f)
                    break;
            }
            nid = DEST[di];
        } else {
            amt += a * 0.02f;
            amt = amt < -1.0f ? -1.0f : amt > 1.0f ? 1.0f : amt;
            if (amt > -0.015f && amt < 0.015f)
                amt = 0.0f;
        }
        if ((nl != l || nid != id) && drone_get_lfo_mod(eng, nl, nid) == 0.0f) {
            drone_set_lfo_mod(eng, l, id, 0.0f);
            drone_set_lfo_mod(eng, nl, nid, amt);
        } else if (k == 3) {
            drone_set_lfo_mod(eng, l, id, amt);
        }
        matrix_find(nl, nid);
    } else {                              /* + NEW */
        if (k == 1)
            ui.mlfo = ((ui.mlfo + det) % DRONE_NUM_LFOS + DRONE_NUM_LFOS) % DRONE_NUM_LFOS;
        else if (k == 2)
            ui.mdest = ((ui.mdest + det) % NDEST + NDEST) % NDEST;
        else if (drone_get_lfo_mod(eng, ui.mlfo, DEST[ui.mdest]) == 0.0f) {
            drone_set_lfo_mod(eng, ui.mlfo, DEST[ui.mdest], det > 0 ? 0.1f : -0.1f);
            matrix_find(ui.mlfo, DEST[ui.mdest]);
        }
    }
    edited();
}

/* SEQ TIME, K4: which voices follow the chords (none, A, B, both) */
static void follow_turn(int det)
{
    int f = (pget(VA(DV_FOLLOW)) > 0.5f ? 1 : 0) | (pget(VB(DV_FOLLOW)) > 0.5f ? 2 : 0);
    static const char *const W[4] = {"NONE", "A", "B", "A + B"};
    f = ((f + det) % 4 + 4) % 4;
    drone_set_param(eng, VA(DV_FOLLOW), (float)(f & 1));
    drone_set_param(eng, VB(DV_FOLLOW), (float)(f >> 1));
    edited();
    flash(W[f]);
}

/* the chord's notes and the scale, as pitch-class bits */
static uint32_t chord_pcs(int voice)
{
    int st[8], n, i, key = ival(drone_get_effective(eng, DP_KEY));
    uint32_t b = 0;
    n = drone_voice_semitones(eng, voice, st);
    for (i = 0; i < n; i++)
        b |= 1u << (((key + st[i]) % 12 + 12) % 12);
    return b;
}

static uint32_t scale_pcs(void)
{
    int st[8], n, i, key = ival(drone_get_effective(eng, DP_KEY));
    uint32_t b = 0;
    n = drone_chord_semitones(ival(drone_get_effective(eng, DP_SCALE)), 11, st);   /* the ninth: 1 3 5 7 9 */
    for (i = 0; i < n; i++)
        b |= 1u << ((key + st[i]) % 12);
    n = drone_chord_semitones(ival(drone_get_effective(eng, DP_SCALE)), 12, st);   /* quartal: 1 4 7 10 */
    for (i = 0; i < n; i++)
        b |= 1u << ((key + st[i]) % 12);
    return b;
}

static void leds(void)
{
    static const int SEC_BTN[NSEC] = {B_HOME, B_EDIT, B_LFO, B_FX, B_SEL, B_GLO, B_SAVE, B_SEQ};
    uint32_t lit = 1u << SEC_BTN[ui.sec], dim, keys = 0, dkeys = 0, chord, scale, k;
    if (pget(DP_POWER) > 0.5f)
        lit |= (1u << B_PLAY) | LED_PLAY_GREEN;
    if (pget(VB(DV_VOWEL_ON)) > 0.5f)
        lit |= 1u << B_ARP;
    if (dirty)
        lit |= 1u << B_SAVE;
    if (pget(DP_SEQ_ON) > 0.5f)
        lit |= 1u << B_REC;
    if (ui.sec == SEC_VOICE && ui.part == 1 && ui.vpage[1] >= 3)
        lit |= 1u << B_ENV;
    dim = (1u << B_HOME) | (1u << B_EDIT) | (1u << B_ENV) | (1u << B_LFO) | (1u << B_FX) | (1u << B_SEL) |
          (1u << B_GLO) | (1u << B_SAVE) | (1u << B_PLAY) | (1u << B_ARP) | (1u << B_OCTDN) | (1u << B_OCTUP) |
          (1u << B_SEQ) | (1u << B_REC);
    chord = chord_pcs(0) | chord_pcs(1);
    scale = scale_pcs();
    for (k = 0; k < NKEYS; k++) {
        uint32_t pc = (53u + k) % 12u;    /* key 0 is F3 */
        if (chord >> pc & 1u)
            keys |= 1u << k;
        else if (scale >> pc & 1u)
            dkeys |= 1u << k;
    }
    plat_lights(lit | ui.btn, keys | ui.keys, dim & ~lit, dkeys, 1);
}

static void input(void)
{
    uint32_t btn = plat_buttons(), keys = plat_keys(), now = plat_ms(), k, pressed, released;
    int32_t e;
    pressed = btn & ~ui.btn;
    released = ui.btn & ~btn;

    for (k = 0; k < NKEYS; k++)           /* a key: the drone's key */
        if ((keys >> k & 1u) && !(ui.keys >> k & 1u)) {
            int pc = (int)((53u + k) % 12u);
            drone_set_param(eng, DP_KEY, (float)pc);
            edited();
            flash(NOTE_N[pc]);
        }

    if (pressed >> B_LFO & 1u) {
        ui.lfo_down = now ? now : 1u;
        ui.lfo_used = 0;
        ui.deck = ui.top = 1;
    }
    if (released >> B_LFO & 1u) {
        if (!ui.lfo_used) {               /* LFO opens the LFO shown; again: the next tab (as SELECT turns) */
            if (ui.sec == SEC_LFO) {
                lfo_tab_set(lfo_tab() + 1);
                redraw_all();
            } else {
                ui.lfopage = 0;
                go(SEC_LFO);
            }
        }
        ui.lfo_down = 0;
        ui.deck = ui.top = 1;
    }
    if (pressed >> B_HOME & 1u)
        go(SEC_HOME);
    if (pressed >> B_EDIT & 1u) {
        if (ui.sec == SEC_VOICE)
            ui.part ^= 1;
        go(SEC_VOICE);
    }
    if (pressed >> B_ENV & 1u) {
        ui.part = 1;
        ui.vpage[1] = 3;
        go(SEC_VOICE);
    }
    if (pressed >> B_FX & 1u) {
        if (ui.sec == SEC_FX)            /* FX again: the other page */
            ui.fxpage ^= 1;
        go(SEC_FX);
    }
    if (pressed >> B_SEL & 1u)
        go(SEC_SCALE);
    if (pressed >> B_SEQ & 1u) {
        if (ui.sec == SEC_SEQ)            /* SEQ again: the other page */
            ui.seqpage ^= 1;
        go(SEC_SEQ);
    }
    if (pressed >> B_REC & 1u) {          /* REC: the sequencer runs or stops */
        int on = pget(DP_SEQ_ON) < 0.5f;
        drone_set_param(eng, DP_SEQ_ON, on ? 1.0f : 0.0f);
        edited();
        app_say("SEQUENCER", on ? "RUN" : "STOP");
    }
    if (pressed >> B_GLO & 1u)
        go(SEC_GLOBAL);
    if (pressed >> B_SAVE & 1u) {
        if (ui.sec == SEC_SAVE)
            save_commit();
        else
            save_enter();
    }
    if (pressed >> B_PLAY & 1u) {
        int on = pget(DP_POWER) < 0.5f;
        drone_set_param(eng, DP_POWER, on ? 1.0f : 0.0f);
        ui.off_at = on ? 0 : now;
        unsaved = 1;
        app_say("DRONE", on ? "ON" : "OFF");
    }
    if (pressed >> B_ARP & 1u) {
        int on = pget(VB(DV_VOWEL_ON)) < 0.5f;
        drone_set_param(eng, VB(DV_VOWEL_ON), on ? 1.0f : 0.0f);
        edited();
        app_say("VOWEL", on ? "ON" : "OFF");
    }
    if (pressed >> B_OCTDN & 1u)
        octave_shift(-1);
    if (pressed >> B_OCTUP & 1u)
        octave_shift(1);

    for (k = 0; k < NE; k++) {
        float a;
        if ((e = plat_enc((int)k)) == 0)
            continue;
        a = accel((int)k, (int)e, now);
        if (k == EN_PRESET) {
            int i = ui.browse >= 0 ? ui.browse : cur_preset, n = npresets(), guard;
            int step = e > 0 ? 1 : -1, s;
            for (s = 0; s < (e < 0 ? -e : e); s++)
                for (guard = 0, i = (i + step + n) % n; !preset_exists(i) && guard < n; guard++)
                    i = (i + step + n) % n;
            ui.browse = i;
            ui.browse_at = now;
            ui.disp = 1;
        } else if (k == EN_SELECT) {
            if (ui.sec == SEC_VOICE) {
                int n = voice_pages(ui.part);
                ui.vpage[ui.part] = ((ui.vpage[ui.part] + (int)e) % n + n) % n;
                redraw_all();
            } else if (ui.sec == SEC_GLOBAL) {
                ui.glob = clamp(ui.glob + (int)e, 0, NGLOBAL - 1);
                ui.disp = ui.deck = 1;
            } else if (ui.sec == SEC_FX) {
                ui.fxpage = ((ui.fxpage + (int)e) % 2 + 2) % 2;
                redraw_all();
            } else if (ui.sec == SEC_LFO) {
                lfo_tab_set(lfo_tab() + (int)e);
                redraw_all();
            } else if (ui.sec == SEC_SEQ) {
                ui.seqpage = ((ui.seqpage + (int)e) % 2 + 2) % 2;
                redraw_all();
            } else if (ui.sec == SEC_SAVE) {
                save_turn(0, (int)e);
            }
        } else if (k == EN_ALGO) {
            if (ui.sec == SEC_VOICE)
                param_turn(DP_VOICE_BASE + ui.part * DV_COUNT + DV_WAVE, (int)e, a);
            else if (ui.sec == SEC_LFO)
                param_turn(drone_lfo_param(ui.lfo, 0), (int)e, a);
            else if (ui.sec == SEC_SEQ) {     /* the step being edited */
                char t[8];
                ui.sstep = clamp(ui.sstep + (int)e, 0, DRONE_SEQ_STEPS - 1);
                roman(ival(pget(DP_SEQ_DEG0 + ui.sstep)), t);
                flash(t);
                ui.deck = 1;
            }
            else if (ui.sec == SEC_SCALE)
                param_turn(DP_SCALE, (int)e, a);
            else if (ui.sec == SEC_HOME)
                param_turn(DP_KEY, (int)e, a);
        } else {                          /* KNOB 1-4 */
            int i = (int)(k - EN_K1), id = knob_id(i);
            if (ui.sec == SEC_SAVE)
                save_turn(i, (int)e);
            else if (ui.sec == SEC_GLOBAL)
                global_turn((int)e, a);
            else if (ui.sec == SEC_LFO && ui.lfopage == 2)
                matrix_turn(i, (int)e, a);
            else if (knob_spec(i) == SPEC_STEP) {
                char t[8];
                ui.sstep = clamp(ui.sstep + (int)e, 0, DRONE_SEQ_STEPS - 1);
                roman(ival(pget(DP_SEQ_DEG0 + ui.sstep)), t);
                flash(t);
                ui.deck = 1;
            } else if (knob_spec(i) == SPEC_FOLLOW)
                follow_turn((int)e);
            else if (id >= 0 && ui.lfo_down) {
                ui.lfo_used = 1;
                mod_turn(id, a);
            } else if (id >= 0) {
                param_turn(id, (int)e, a);
            }
        }
    }

    if (btn != ui.btn || keys != ui.keys)
        ui.top = 1;
    ui.btn = btn;
    ui.keys = keys;
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------- drawing --- */
#define TOP_H 50
#define DISP_Y 50
#define DISP_H 100
#define DECK_Y 150
#define DECK_H 90
#define ARC_N 91

static float arc_c[ARC_N], arc_s[ARC_N];

static void disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    int32_t dy;
    for (dy = -r; dy <= r; dy++) {
        int32_t hw = (int32_t)fm_sqrtf((float)(r * r - dy * dy) + 0.5f);
        cv_rect(cx - hw, cy + dy, 2 * hw + 1, 1, c);
    }
}

static void arc(int32_t cx, int32_t cy, float r, float from, float to, uint16_t c, int thick)
{
    int i0 = (int)(from * (ARC_N - 1) + 0.5f), i1 = (int)(to * (ARC_N - 1) + 0.5f), i, t;
    i0 = clamp(i0, 0, ARC_N - 1);
    i1 = clamp(i1, 0, ARC_N - 1);
    for (i = i0; i <= i1; i++)
        for (t = 0; t < thick; t++) {
            float rr = r + (float)t - (float)(thick - 1) * 0.5f;
            cv_pset(cx + (int32_t)fm_floorf(arc_c[i] * rr + 0.5f), cy + (int32_t)fm_floorf(arc_s[i] * rr + 0.5f), c);
        }
}

static void text_c(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(cx - text_w(f, s) / 2, y, f, s, c);
}

static void pill(int32_t x, int32_t y, int32_t w, const char *s, int on, uint16_t c)
{
    uint16_t bg = on ? c : K_PANEL;
    cv_rect(x + 2, y, w - 4, 17, bg);
    cv_rect(x + 1, y + 1, 1, 15, bg);
    cv_rect(x, y + 2, 1, 13, bg);
    cv_rect(x + w - 2, y + 1, 1, 15, bg);
    cv_rect(x + w - 1, y + 2, 1, 13, bg);
    text_c(x + w / 2, y + 2, &FONT_XS, s, on ? K_BG : K_GRAY);
}

static void pills(const char *const *names, int n, int on, uint16_t c)
{
    int32_t w[8], total = 0, x, i, gap = n > 4 ? 3 : 4;
    for (i = 0; i < n; i++) {
        w[i] = text_w(&FONT_XS, names[i]) + (n > 4 ? 8 : 14);
        total += w[i];
    }
    total += gap * (n - 1);
    x = (240 - total) / 2;
    if (x < 4)
        x = 4;
    for (i = 0; i < n; i++) {
        pill(x, 31, w[i], names[i], i == on, c);
        x += w[i] + gap;
    }
}

static void draw_top(void)
{
    uint16_t c = sec_colour();
    uint32_t now = plat_ms(), i;
    char t[32];
    int32_t x;
    float db;
    cv_begin(240, TOP_H, K_BG);
    if (now < ui.msg_until) {
        x = cv_text(8, 6, &FONT_B, ui.msg[0], K_TEXT);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], c);
    } else {
        static const char *const TITLE[NSEC] = {"HOME", "VOICE", "LFO", "FX", "SCALE", "GLOBAL", "SAVE", "SEQUENCER"};
        tcpy(t, TITLE[ui.sec], sizeof t);
        if (ui.sec == SEC_VOICE)
            tcat(t, ui.part ? " B" : " A");
        if (ui.sec == SEC_LFO)
            tcpy(t, ui.lfopage == 2 ? "MATRIX" : ui.lfopage ? "BREATHE" : ui.lfo == 0 ? "LFO 1" : ui.lfo == 1 ? "LFO 2" : "LFO 3",
                 sizeof t);
        x = cv_text(8, 6, &FONT_B, t, c);
        if (ui.lfo_down && ui.sec != SEC_LFO)
            cv_text(x + 8, 9, &FONT_XS, ui.lfo == 0 ? "LFO 1 AMOUNT" : ui.lfo == 1 ? "LFO 2 AMOUNT" : "LFO 3 AMOUNT",
                    LFO_COL[ui.lfo]);
        else if (dirty)
            cv_text(x + 8, 9, &FONT_XS, "EDITED", K_DIM);
        if (pget(DP_POWER) < 0.5f)
            cv_text(x + (dirty ? 60 : 8), 9, &FONT_XS, "OFF", K_RED);
    }
    /* the output meter: green, yellow, red segments; the caret is MASTER */
    db = 20.0f * fm_log2f(ui.meter > 1e-5f ? ui.meter : 1e-5f) * 0.30103f;
    for (i = 0; i < 10u; i++) {
        float th = -42.0f + 4.2f * (float)i;
        uint16_t sc = i < 6u ? K_GREEN : i < 8u ? K_YELLOW : K_RED;
        cv_rect(178 + (int32_t)i * 5, 9, 4, 9, db > th ? sc : K_LINE);
    }
    x = 178 + (int32_t)(plat_master() * 49u / 4096u);
    cv_rect(x - 1, 20, 3, 2, K_TEXT);
    cv_rect(x, 22, 1, 2, K_TEXT);

    if (ui.sec == SEC_VOICE) {
        static const char *const NAMES[5] = {"PITCH", "OSC", "FILTER", "VOWEL", "VOICE"};
        pills(NAMES, voice_pages(ui.part), ui.vpage[ui.part], c);
    } else if (ui.sec == SEC_LFO) {
        static const char *const NAMES[LFO_TABS] = {"LFO1", "LFO2", "LFO3", "BREATHE", "MATRIX"};
        pills(NAMES, LFO_TABS, lfo_tab(), c);
    } else if (ui.sec == SEC_SEQ) {
        static const char *const NAMES[2] = {"STEPS", "TIME"};
        pills(NAMES, 2, ui.seqpage, c);
    } else if (ui.sec == SEC_HOME) {
        text_c(120, 33, &FONT_XS, cur_name, K_GRAY);
    } else if (ui.sec == SEC_FX) {
        static const char *const NAMES[2] = {"CHORUS + REVERB", "SPACE"};
        pills(NAMES, 2, ui.fxpage, c);
    } else if (ui.sec == SEC_SCALE) {
        static const char *const NAMES[2] = {"EQUAL", "JUST"};
        pills(NAMES, 2, pget(DP_JUST) > 0.5f, c);
    }
    cv_blit(0, 0);
}

/* --- the picture ----------------------------------------------------------- */
static float wave_buf[64];
static float osc_m[32], osc_g[32], osc_c[32];

static void panel_bg(void)
{
    int32_t x, y;
    cv_rect(4, 2, 232, DISP_H - 4, K_PANEL);
    for (x = 24; x < 236; x += 24)
        cv_rect(x, 3, 1, DISP_H - 6, K_GRID);
    for (y = 22; y < DISP_H - 2; y += 20)
        cv_rect(5, y, 230, 1, K_GRID);
}

/* the notes both swarms play: a strip of keys, a bar per oscillator */
static void note_strip(int32_t y, int32_t h, int only)
{
    int32_t m, v, i;
    uint32_t sc = scale_pcs();
    int key = ival(drone_get_effective(eng, DP_KEY));
    cv_rect(8, y, 224, h, K_BG);
    for (m = 24; m <= 96; m++) {
        int32_t x = 10 + (m - 24) * 220 / 72, pc = m % 12;
        if (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10)
            cv_rect(x - 1, y + 1, 2, h - 2, K_PANEL);
        if (pc == key)
            cv_rect(x, y + 1, 1, h - 2, K_LINE);
        else if (sc >> pc & 1u)
            cv_pset(x, y + h - 3, K_DIM);
    }
    for (v = 0; v < 2; v++) {
        int32_t y0 = only >= 0 ? y + 2 : v == 0 ? y + 2 : y + h / 2 + 1;
        int32_t hh = only >= 0 ? h - 4 : h / 2 - 3;
        if (only >= 0 && v != only)
            continue;
        drone_get_osc_state(eng, v, osc_m, osc_g, osc_c);
        for (i = 0; i < DRONE_OSC_PER_VOICE; i++) {
            float g = osc_g[i] > 1.0f ? 1.0f : osc_g[i];
            int32_t x, bh;
            if (g < 0.02f)
                continue;
            x = 10 + (int32_t)((osc_m[i] + osc_c[i] / 100.0f - 24.0f) * 220.0f / 72.0f);
            bh = (int32_t)(g * (float)hh);
            cv_rect(x, y0 + hh - bh, 2, bh, v ? K_B : K_A);
        }
    }
}

static void chord_line(char *b, int voice)
{
    int st[8], n, i, key = ival(drone_get_effective(eng, DP_KEY));
    n = drone_chord_semitones(ival(drone_get_effective(eng, DP_SCALE)),
                              ival(drone_get_effective(eng, DP_VOICE_BASE + voice * DV_COUNT + DV_CHORD)), st);
    b[0] = 0;
    for (i = 0; i < n; i++) {
        if (i)
            tcat(b, " ");
        tcat(b, NOTE_N[(key + st[i]) % 12]);
    }
}

static void pic_home(void)
{
    char t[32];
    int key = ival(drone_get_effective(eng, DP_KEY)), sc = ival(drone_get_effective(eng, DP_SCALE));
    tcpy(t, NOTE_N[key], sizeof t);
    tcat(t, " ");
    tcat(t, SCALE_N[sc]);
    text_c(120, 6, &FONT_L, t, K_TEXT);
    cv_text(10, 42, &FONT_XS, "A", K_A);
    cv_text(22, 42, &FONT_XS, CHORD_N[ival(drone_get_effective(eng, VA(DV_CHORD)))], K_A);
    chord_line(t, 0);
    cv_text(10, 54, &FONT_XS, t, K_A);
    t[0] = 0;
    tcat(t, CHORD_N[ival(drone_get_effective(eng, VB(DV_CHORD)))]);
    cv_text(230 - text_w(&FONT_XS, t) - 12, 42, &FONT_XS, t, K_B);
    cv_text(222, 42, &FONT_XS, "B", K_B);
    chord_line(t, 1);
    cv_text(230 - text_w(&FONT_XS, t), 54, &FONT_XS, t, K_B);
    note_strip(70, 26, -1);
}

static void wave_line(float pos, int32_t x0, int32_t y0, int32_t w, int32_t amp, uint16_t c, int fill)
{
    int32_t i, px = 0, py = 0;
    float peak = 1e-3f;
    drone_get_voice_wave(eng, ui.part, pos, wave_buf, 48);
    for (i = 0; i < 48; i++)
        if (fm_fabsf(wave_buf[i]) > peak)
            peak = fm_fabsf(wave_buf[i]);
    for (i = 0; i < 48; i++) {
        int32_t x = x0 + i * w / 47, y = y0 - (int32_t)(wave_buf[i] / peak * (float)amp);
        if (fill)
            cv_rect(x, y < y0 ? y : y0, w / 47 + 1, y < y0 ? y0 - y : y - y0, RGB(40, 60, 64));
        if (i)
            cv_line(px, py, x, y, c);
        px = x;
        py = y;
    }
}

static void pic_osc(void)
{
    int f;
    float pos = drone_get_effective(eng, DP_VOICE_BASE + ui.part * DV_COUNT + DV_POS);
    uint16_t c = ui.part ? K_B : K_A;
    char t[16];
    for (f = 15; f >= 0; f -= 3)        /* the table's frames, stacked back to front */
        wave_line((float)f / 15.0f, 22 + f * 3, 74 - f * 3, 150, 16, K_LINE, 0);
    f = (int)(pos * 15.0f + 0.5f);
    wave_line(pos, 22 + f * 3, 74 - f * 3, 150, 16, c, 1);
    param_text(DP_VOICE_BASE + ui.part * DV_COUNT + DV_WAVE,
               drone_get_effective(eng, DP_VOICE_BASE + ui.part * DV_COUNT + DV_WAVE), t);
    cv_text(10, 6, &FONT_XS, t, c);
}

static void pic_pitch(void)
{
    char t[40];
    uint16_t c = ui.part ? K_B : K_A;
    tcpy(t, CHORD_N[ival(drone_get_effective(eng, DP_VOICE_BASE + ui.part * DV_COUNT + DV_CHORD))], sizeof t);
    text_c(120, 6, &FONT_M, t, c);
    chord_line(t, ui.part);
    text_c(120, 34, &FONT_S, t, K_GRAY);
    note_strip(58, 36, ui.part);
}

static void pic_filter(void)
{
    int base = DP_VOICE_BASE + ui.part * DV_COUNT, i;
    float fc = 30.0f * fm_exp2f(drone_get_effective(eng, base + DV_LPF) * 9.4f);
    float res = drone_get_effective(eng, base + DV_RES), q2 = 0.7f + res * res * 11.0f;
    uint16_t c = ui.part ? K_B : K_A;
    int32_t px = 0, py = 0;
    char t[16];
    for (i = 0; i < 112; i++) {
        float f = 30.0f * fm_exp2f((float)i / 111.0f * 9.3f), x = f / fc, x2 = x * x;
        float d1 = (1.0f - x2) * (1.0f - x2) + x2 / 0.36f, d2 = (1.0f - x2) * (1.0f - x2) + x2 / (q2 * q2);
        float db = -10.0f * fm_log2f(d1 * d2) * 0.30103f + 20.0f * fm_log2f(1.0f / (1.0f + res * res * 1.5f)) * 0.30103f;
        int32_t xx = 8 + i * 2, yy = 30 - (int32_t)(db * 1.3f);
        yy = clamp(yy, 4, DISP_H - 4);
        cv_rect(xx, yy, 2, DISP_H - 4 - yy, RGB(36, 36, 44));
        if (i)
            cv_line(px, py, xx, yy, c);
        px = xx;
        py = yy;
    }
    hz_text(fc, t);
    tcat(t, " HZ");
    cv_text(10, 6, &FONT_XS, t, c);
}

static void pic_vowel(void)
{
    float hz[5], amp[5], q[5], f0, root = 200.0f, mix;
    int i, k;
    int32_t px = 0, py = 0, x;
    int on = drone_get_effective(eng, VB(DV_VOWEL_ON)) > 0.5f;
    drone_get_formants(eng, 1, hz, amp, q);
    drone_get_osc_state(eng, 1, osc_m, osc_g, osc_c);
    for (i = 0; i < DRONE_OSC_PER_VOICE; i++)
        if (osc_g[i] > 0.05f && osc_m[i] < root)
            root = osc_m[i];
    f0 = pget(DP_TUNE_REF) * fm_exp2f((root - 69.0f) / 12.0f);
    for (i = 0; i < 112; i++) {         /* the formants' curve over 50 Hz .. 6 kHz */
        float f = 50.0f * fm_exp2f((float)i / 111.0f * 6.9f), s = 0.0f, db;
        int32_t yy;
        for (k = 0; k < 5; k++) {
            float r = f / hz[k] - hz[k] / f;
            if (hz[k] > 0.0f)
                s += amp[k] / fm_sqrtf(1.0f + q[k] * q[k] * r * r);
        }
        db = 20.0f * fm_log2f(s > 1e-4f ? s : 1e-4f) * 0.30103f;
        yy = 60 - (int32_t)((db + 42.0f) * 1.25f);
        yy = clamp(yy, 6, 60);
        x = 8 + i * 2;
        if (on && i)
            cv_line(px, py, x, yy, K_B);
        px = x;
        py = yy;
    }
    if (root < 200.0f)                   /* B's overtones, as tall as the formants let them through */
        for (k = 1; f0 * (float)k < 6000.0f; k++) {
            float f = f0 * (float)k, s = 0.0f, db;
            int32_t yy;
            if (f < 50.0f)
                continue;
            for (i = 0; i < 5; i++) {
                float r = f / hz[i] - hz[i] / f;
                s += amp[i] / fm_sqrtf(1.0f + q[i] * q[i] * r * r);
            }
            db = 20.0f * fm_log2f(s > 1e-4f ? s : 1e-4f) * 0.30103f;
            yy = on ? clamp(60 - (int32_t)((db + 42.0f) * 1.25f), 6, 60) : 40;
            x = 8 + (int32_t)(fm_log2f(f / 50.0f) / 6.9f * 222.0f);
            cv_rect(x, yy, 1, 61 - yy, on ? RGB(60, 130, 134) : K_LINE);
        }
    /* the morph: vowel 1, the mix, vowel 2 */
    mix = drone_get_effective(eng, VB(DV_VMIX));
    cv_rect(8, 66, 26, 26, on ? K_B : K_LINE);
    text_c(21, 71, &FONT_B, VOWEL_N[ival(drone_get_effective(eng, VB(DV_VOWEL1)))], K_BG);
    cv_rect(206, 66, 26, 26, on ? K_B : K_LINE);
    text_c(219, 71, &FONT_B, VOWEL_N[ival(drone_get_effective(eng, VB(DV_VOWEL2)))], K_BG);
    cv_rect(42, 78, 156, 1, K_LINE);
    x = 42 + (int32_t)(mix * 156.0f);
    for (i = 0; i < 7; i++)
        cv_rect(x - i, 78 - 6 + i, 2 * i + 1, 1, K_TEXT), cv_rect(x - i, 78 + 6 - i, 2 * i + 1, 1, K_TEXT);
    if (!on)
        text_c(120, 24, &FONT_B, "VOWEL OFF", K_DIM);
}

/* the LFO: one cycle of its shape at its depth, a dot where it is; RANDOM draws the cycle as it goes */
static float lfo_trace[DRONE_NUM_LFOS][96];
static int lfo_last[DRONE_NUM_LFOS] = {-1, -1, -1};
static float lfo_lastv[DRONE_NUM_LFOS];

static void lfo_record(void)
{
    int l;
    for (l = 0; l < DRONE_NUM_LFOS; l++) {
        float ph = drone_get_lfo_phase_n(eng, l), v = drone_get_lfo_n(eng, l);
        int b = (int)(ph * 96.0f), s, steps;
        if (b > 95)
            b = 95;
        if (lfo_last[l] >= 0 && b != lfo_last[l]) {
            steps = b - lfo_last[l];
            if (steps < 0)
                steps += 96;
            if (steps < 48)
                for (s = 1; s <= steps; s++)
                    lfo_trace[l][(lfo_last[l] + s) % 96] = lfo_lastv[l] + (v - lfo_lastv[l]) * (float)s / (float)steps;
        }
        lfo_trace[l][b] = v;
        lfo_last[l] = b;
        lfo_lastv[l] = v;
    }
}

static void pic_lfo(void)
{
    int L = ui.lfo, shape = ival(pget(drone_lfo_param(L, 0))), i, n = 0;
    float depth = pget(drone_lfo_param(L, 2)), ph = drone_get_lfo_phase_n(eng, L), v = drone_get_lfo_n(eng, L);
    float d = depth > 0.04f ? depth : 0.04f;
    int32_t px = 0, py = 0, x, y;
    char t[24];
    cv_rect(8, 50, 224, 1, K_LINE);
    for (i = 0; i < 96; i++) {
        float s = shape >= DRONE_LFO_RANDOM_FIRST ? lfo_trace[L][i] : drone_lfo_shape(shape, (float)i / 95.0f);
        x = 10 + i * 220 / 95;
        y = 50 - (int32_t)(s * d * 38.0f);
        if (i && !(shape >= DRONE_LFO_RANDOM_FIRST && (float)i / 95.0f > ph && (float)i / 95.0f < ph + 0.06f))
            cv_line(px, py, x, y, LFO_COL[L]);
        px = x;
        py = y;
    }
    x = 10 + (int32_t)(ph * 220.0f);
    cv_rect(x, 6, 1, DISP_H - 12, K_LINE);
    y = 50 - (int32_t)(v * d * 38.0f);
    disc(x, y, 3, K_TEXT);
    for (i = 0; i < DP_COUNT; i++)       /* how many knobs the LFO moves */
        if (drone_get_lfo_mod(eng, L, i) != 0.0f)
            n++;
    tint(n, t);
    tcat(t, n == 1 ? " KNOB" : " KNOBS");
    cv_text(10, 6, &FONT_XS, t, K_GRAY);
    cv_text(10, DISP_H - 18, &FONT_XS, "HOLD LFO + TURN A KNOB", K_DIM);
}

/* a parameter's short name for MATRIX: the voice first where it has one */
static void dest_name(int id, char *b)
{
    b[0] = 0;
    if (voice_of(id) >= 0)
        tcat(b, voice_of(id) ? "B " : "A ");
    tcat(b, id == DP_SPEED ? "MOTION" : param_label(id));
    if (id == VB(DV_VMIX))
        tcpy(b, "B VOWEL MIX", 16);
    else if (id == VB(DV_VRES))
        tcpy(b, "B VOWEL RES", 16);
    else if (id >= DP_LFO_SPEED && id <= DP_LFO_DEPTH)
        tcpy(b, id == DP_LFO_SPEED ? "LFO1 SPEED" : "LFO1 DEPTH", 16);
    else if (id >= DP_LFO2_SHAPE && id <= DP_LFO3_DEPTH) {
        tcpy(b, id <= DP_LFO2_DEPTH ? "LFO2 " : "LFO3 ", 16);
        tcat(b, param_label(id));
    }
}

/* BREATHE: voice B's singers, a row each, the last seconds scrolling: sung (height), breathing in (a low red line);
 * every singer the chord type and CHOIR can use has its row (they change only when those are turned), grey while
 * that singer is between notes */
#define BR_COLS 110
static int8_t br_hist[DRONE_OSC_PER_VOICE][BR_COLS];   /* -1 breathing in, 0..100 sung; +101: not heard then */
static uint32_t br_at;
static void br_record(void)              /* a column every 100 ms, whatever is on the screen */
{
    float br[DRONE_OSC_PER_VOICE];
    int i, k;
    uint32_t now = plat_ms();
    if (now - br_at < 100u)
        return;
    br_at = now;
    drone_get_osc_breath(eng, 1, br);
    drone_get_osc_state(eng, 1, osc_m, osc_g, osc_c);
    for (k = 0; k < DRONE_OSC_PER_VOICE; k++) {
        int v = br[k] < 0.0f ? -1 : (int)(br[k] * 25.0f);   /* 0..25 */
        for (i = 0; i < BR_COLS - 1; i++)
            br_hist[k][i] = br_hist[k][i + 1];
        br_hist[k][BR_COLS - 1] = (int8_t)(osc_g[k] > 0.01f ? v : v + 64);   /* (64 up: not heard) */
    }
}

static void pic_breathe(void)
{
    int i, c, rows, idx[DRONE_OSC_PER_VOICE];
    rows = drone_breath_slots(eng, 1, idx);
    if (rows > 15)
        rows = 15;                       /* (a row 6 pixels high at least) */
    for (i = 0; i < rows; i++) {
        int32_t y = 4 + i * (DISP_H - 8) / rows, h = (DISP_H - 8) / rows - 1;
        for (c = 0; c < BR_COLS; c++) {
            int v = br_hist[idx[i]][c], heard = v < 40;
            int32_t x = 10 + c * 2;
            if (!heard)
                v -= 64;
            if (v < 0)
                cv_rect(x, y + h - 1, 2, 1, heard ? K_FX : K_LINE);
            else if (v > 0)
                cv_rect(x, y + h - v * h / 25, 2, v * h / 25, !heard ? K_LINE : v > 24 ? K_B : RGB(50, 110, 114));
        }
    }
    if (pget(DP_BREATHE) <= 0.0f)
        text_c(120, DISP_H / 2 - 8, &FONT_B, "BREATHE IS OFF: VOICE B", K_GRAY);
}

static void pic_matrix(void)
{
    int first, i;
    char t[24];
    matrix_scan();
    if (ui.mrow > mr_n)
        ui.mrow = mr_n;
    first = ui.mrow - 2;
    if (first > mr_n + 1 - 5)
        first = mr_n + 1 - 5;
    if (first < 0)
        first = 0;
    for (i = 0; i < 5 && first + i <= mr_n; i++) {
        int row = first + i, on = row == ui.mrow;
        int32_t y = 4 + i * 19;
        cv_rect(8, y, 224, 17, on ? RGB(44, 44, 54) : K_PANEL);
        if (row < mr_n) {
            int l = mr_lfo[row], id = mr_id[row];
            float a = drone_get_lfo_mod(eng, l, id);
            int32_t w = (int32_t)(fm_fabsf(a) * 30.0f);
            cv_rect(12, y + 4, 9, 9, LFO_COL[l]);
            dest_name(id, t);
            cv_text(26, y + 1, &FONT_XS, t, on ? K_TEXT : K_GRAY);
            cv_rect(140, y + 8, 61, 1, K_LINE);
            cv_rect(170, y + 4, 1, 9, K_DIM);
            cv_rect(a >= 0.0f ? 171 : 170 - w, y + 6, w, 5, LFO_COL[l]);
            tint(ival(a * 100.0f), t);
            cv_text(226 - text_w(&FONT_XS, t), y + 1, &FONT_XS, t, on ? K_TEXT : K_DIM);
        } else {
            tcpy(t, "+ NEW  ", sizeof t);
            cv_rect(12, y + 4, 9, 9, LFO_COL[ui.mlfo]);
            cv_text(26, y + 1, &FONT_XS, t, on ? K_TEXT : K_DIM);
            dest_name(DEST[ui.mdest], t);
            cv_text(70, y + 1, &FONT_XS, t, on ? LFO_COL[ui.mlfo] : K_DIM);
        }
    }
    if (!mr_n)
        text_c(120, DISP_H - 18, &FONT_XS, "K2 LFO  K3 WHERE  K4 HOW MUCH", K_DIM);
}

/* SEQ: the steps, each its chord as a numeral; the one playing lit, the one edited framed */
static void pic_seq(void)
{
    int len = ival(pget(DP_SEQ_LEN)), now = drone_get_seq_step(eng), i;
    char t[24];
    for (i = 0; i < DRONE_SEQ_STEPS; i++) {
        int32_t x = 6 + i * 29, in = i < len, oct = ival(pget(DP_SEQ_OCT0 + i));
        uint16_t c = !in ? K_LINE : i == now ? K_SEQ : K_GRAY;
        cv_rect(x, 20, 27, 52, i == now ? RGB(52, 46, 30) : K_PANEL);
        if (i == ui.sstep) {
            cv_rect(x, 20, 27, 1, K_TEXT);
            cv_rect(x, 71, 27, 1, K_TEXT);
            cv_rect(x, 20, 1, 52, K_TEXT);
            cv_rect(x + 26, 20, 1, 52, K_TEXT);
        }
        roman(ival(pget(DP_SEQ_DEG0 + i)), t);
        text_c(x + 14, 30, &FONT_B, t, c);
        if (oct)
            text_c(x + 14, 52, &FONT_XS, oct > 0 ? "+8" : "-8", in ? K_GRAY : K_LINE);
        if (i == now)
            cv_rect(x + 2, 74, (int32_t)(drone_get_seq_progress(eng) * 23.0f), 2, K_SEQ);
    }
    tcpy(t, pget(DP_SEQ_ON) > 0.5f ? "RUN  " : "STOP  ", sizeof t);
    tint(ival(pget(DP_SEQ_BPM)), t + tlen(t));
    tcat(t, " BPM");
    cv_text(8, 3, &FONT_XS, t, pget(DP_SEQ_ON) > 0.5f ? K_SEQ : K_DIM);
    cv_text(8, DISP_H - 18, &FONT_XS, "REC: RUN / STOP   ALGO: STEP", K_DIM);
}

static void pic_fx(void)
{
    float decay = 2.0f * fm_powf(20.0f, pget(DP_REV_DECAY)), rv = pget(DP_REVERB);
    int i;
    int32_t px = 0, py = 0;
    for (i = 0; i < 112; i++) {          /* the reverb's tail over 20 s */
        float t = (float)i / 111.0f * 20.0f, db = -60.0f * t / decay;
        int32_t x = 8 + i * 2, y = 12 - (int32_t)(db * 0.9f * (0.3f + 0.7f * rv));
        y = clamp(y, 8, 64);
        cv_rect(x, y, 2, 66 - y, RGB(56, 36, 34));
        if (i)
            cv_line(px, py, x, y, K_FX);
        px = x;
        py = y;
    }
    /* the output, left and right */
    cv_rect(10, 74, (int32_t)(ui.meter_l * 220.0f), 7, K_A);
    cv_rect(10, 85, (int32_t)(ui.meter_r * 220.0f), 7, K_B);
}

/* SPACE: where every oscillator sits, left to right, low to high, as loud as it sounds */
static float osc_p[32];
static void pic_space(void)
{
    int v, i;
    cv_rect(120, 6, 1, DISP_H - 12, K_LINE);
    cv_text(10, 6, &FONT_XS, "L", K_DIM);
    cv_text(224, 6, &FONT_XS, "R", K_DIM);
    for (v = 0; v < 2; v++) {
        drone_get_osc_state(eng, v, osc_m, osc_g, osc_c);
        drone_get_osc_pan(eng, v, osc_p);
        for (i = 0; i < DRONE_OSC_PER_VOICE; i++) {
            float g = osc_g[i] > 1.0f ? 1.0f : osc_g[i];
            int32_t x, y;
            if (g < 0.03f)
                continue;
            x = 120 + (int32_t)(osc_p[i] * 104.0f);
            y = DISP_H - 10 - (int32_t)((osc_m[i] - 24.0f) * (float)(DISP_H - 20) / 72.0f);
            disc(x, y, 1 + (int32_t)(g * 3.0f), v ? K_B : K_A);
        }
    }
    {                                    /* the shimmer: octaves rising above */
        float sh = pget(DP_SHIMMER);
        int k;
        for (k = 1; k <= 3; k++)
            if (sh > 0.25f * (float)k - 0.2f)
                cv_rect(120 - 30 * k, 10 + 6 * (3 - k), 60 * k, 1, RGB(120, 96, 150));
    }
}

static void pic_scale(void)
{
    static const int WHITE[7] = {0, 2, 4, 5, 7, 9, 11}, BLACK[5] = {1, 3, 6, 8, 10};
    static const int BX[5] = {1, 2, 4, 5, 6};          /* the white key each black one follows */
    uint32_t sc = scale_pcs(), ca = chord_pcs(0), cb = chord_pcs(1);
    int key = ival(pget(DP_KEY)), i;
    for (i = 0; i < 7; i++) {
        int pc = WHITE[i];
        int32_t x = 15 + i * 30;
        cv_rect(x, 10, 28, 80, sc >> pc & 1u ? RGB(205, 205, 210) : RGB(90, 90, 98));
        if (pc == key)
            cv_rect(x + 4, 70, 20, 4, K_SCALE);
        if (ca >> pc & 1u)
            disc(x + 9, 82, 3, K_A);
        if (cb >> pc & 1u)
            disc(x + 19, 82, 3, K_B);
    }
    for (i = 0; i < 5; i++) {
        int pc = BLACK[i];
        int32_t x = 15 + BX[i] * 30 - 9;
        cv_rect(x, 10, 18, 48, sc >> pc & 1u ? RGB(70, 70, 80) : RGB(24, 24, 30));
        if (pc == key)
            cv_rect(x + 3, 42, 12, 3, K_SCALE);
        if (ca >> pc & 1u)
            disc(x + 5, 52, 2, K_A);
        if (cb >> pc & 1u)
            disc(x + 13, 52, 2, K_B);
    }
}

static void global_value(int r, char *t)
{
    if (r == -1)
        tint(max_layers, t);
    else if (r == -2) {
        tint(ui.cpu, t);
        tcat(t, "%");
    } else
        param_text(r, pget(r), t);
}

static const char *global_label(int r)
{
    if (r == -1)
        return "SWARM LAYERS";
    if (r == -2)
        return "CPU";
    if (r == VB(DV_LOWS))
        return "LOWS (VOICE B)";
    if (r == DP_SPEED)
        return "MOTION SPEED";
    if (r == DP_VOICE_SIZE)
        return "VOICE SIZE";
    return param_label(r);
}

static void pic_global(void)
{
    int first = ui.glob - 2, i;
    char t[24];
    if (first > NGLOBAL - 5)
        first = NGLOBAL - 5;
    if (first < 0)
        first = 0;
    for (i = 0; i < 5 && first + i < NGLOBAL; i++) {
        int r = GLOBAL_ROWS[first + i], on = first + i == ui.glob;
        int32_t y = 4 + i * 19;
        float lo = 0.0f, hi = 1.0f, v = 0.0f;
        if (r >= 0) {
            drone_param_range(r, &lo, &hi);
            v = (pget(r) - lo) / (hi - lo);
        } else if (r == -1) {
            v = (float)max_layers / (float)DRONE_MAX_LAYERS;
        } else {
            v = (float)ui.cpu / 100.0f;
        }
        cv_rect(8, y, 224, 17, on ? RGB(44, 44, 54) : K_PANEL);
        cv_rect(8, y + 15, (int32_t)(v * 224.0f), 2, on ? K_TEXT : K_DIM);
        cv_text(14, y + 1, &FONT_XS, global_label(r), on ? K_TEXT : K_GRAY);
        global_value(r, t);
        cv_text(226 - text_w(&FONT_XS, t), y + 1, &FONT_XS, t, on ? K_TEXT : K_GRAY);
    }
}

static void pic_save(void)
{
    char t[40];
    int32_t x = 120 - text_w(&FONT_M, "MMMMMMMMMMMM") / 2, i;
    tcpy(t, "SLOT ", sizeof t);
    tint(ui.save_slot + 1, t + 5);
    cv_text(10, 6, &FONT_B, t, K_YELLOW);
    if (user.used >> ui.save_slot & 1u) {
        tcpy(t, "REPLACES ", sizeof t);
        tcat(t, user.slot[ui.save_slot].name);
    } else {
        tcpy(t, "EMPTY SLOT", sizeof t);
    }
    cv_text(10, 24, &FONT_XS, t, K_GRAY);
    /* the name, a box at the cursor */
    {
        int32_t cx = x;
        for (i = 0; i < NAME_LEN - 1; i++) {
            char ch[2];
            ch[0] = ui.save_name[i] ? ui.save_name[i] : ' ';
            ch[1] = 0;
            if (i == ui.save_cur)
                cv_rect(cx - 1, 44, 15, 28, RGB(60, 56, 30));
            if (ui.save_name[i])
                cv_text(cx, 46, &FONT_M, ch, K_TEXT);
            cx += 14;
            if (!ui.save_name[i] && i > ui.save_cur)
                break;
        }
    }
    text_c(120, DISP_H - 18, &FONT_XS, "PRESS SAVE AGAIN TO SAVE", K_YELLOW);
}

static void draw_disp(void)
{
    uint32_t now = plat_ms();
    cv_begin(240, DISP_H, K_BG);
    panel_bg();
    switch (ui.sec) {
    case SEC_HOME: pic_home(); break;
    case SEC_VOICE:
        switch (ui.vpage[ui.part]) {
        case 0: pic_pitch(); break;
        case 1: pic_osc(); break;
        case 2: pic_filter(); break;
        default: pic_vowel(); break;
        }
        break;
    case SEC_LFO:
        if (ui.lfopage == 2)
            pic_matrix();
        else if (ui.lfopage == 1)
            pic_breathe();
        else
            pic_lfo();
        break;
    case SEC_SEQ: pic_seq(); break;
    case SEC_FX:
        if (ui.fxpage)
            pic_space();
        else
            pic_fx();
        break;
    case SEC_SCALE: pic_scale(); break;
    case SEC_GLOBAL: pic_global(); break;
    case SEC_SAVE: pic_save(); break;
    default: break;
    }
    if (ui.browse >= 0) {                /* PRESETS turned: the preset's name, loaded when the knob rests */
        char t[24], n[NAME_LEN];
        cv_rect(14, 18, 212, 64, RGB(30, 30, 38));
        cv_rect(14, 18, 212, 2, K_TEXT);
        tcpy(t, ui.browse < nfactory() ? "PRESET " : "USER ", sizeof t);
        tint(ui.browse < nfactory() ? ui.browse + 1 : ui.browse - nfactory() + 1, t + tlen(t));
        text_c(120, 26, &FONT_XS, t, K_GRAY);
        preset_name(ui.browse, n);
        text_c(120, 44, &FONT_M, n, K_TEXT);
    } else if (now < ui.flash_until) {   /* a stepped value just changed */
        int32_t w = text_w(&FONT_L, ui.flash) + 24;
        cv_rect(120 - w / 2, 28, w, 42, RGB(30, 30, 38));
        text_c(120, 33, &FONT_L, ui.flash, sec_colour());
    }
    cv_blit(0, DISP_Y);
}

/* --- the knobs ------------------------------------------------------------- */
static void knob(int32_t cx, int32_t cy, int id, int focus)
{
    float lo, hi, v, nv, m, ev;
    uint16_t c = param_colour(id);
    char t[20];
    int32_t px, py, a;
    drone_param_range(id, &lo, &hi);
    v = pget(id);
    nv = (v - lo) / (hi - lo);
    m = drone_get_lfo_mod(eng, ui.lfo, id);
    arc(cx, cy, 19.0f, 0.0f, 1.0f, K_LINE, 3);
    if (nv > 0.005f)
        arc(cx, cy, 19.0f, 0.0f, nv, c, 3);
    {                                     /* each LFO's range, a ring of its colour; where they are now */
        int l, any = 0;
        if (focus)
            arc(cx, cy, 23.0f + 2.5f * (float)ui.lfo, 0.0f, 1.0f, RGB(56, 40, 74), 1);
        for (l = 0; l < DRONE_NUM_LFOS; l++) {
            float ml = drone_get_lfo_mod(eng, l, id), r0 = nv - fm_fabsf(ml) * 0.5f, r1 = nv + fm_fabsf(ml) * 0.5f;
            if (ml == 0.0f)
                continue;
            any = 1;
            arc(cx, cy, 23.0f + 2.5f * (float)l, r0 < 0.0f ? 0.0f : r0, r1 > 1.0f ? 1.0f : r1, LFO_COL[l], 2);
        }
        if (any) {
            ev = (drone_get_effective(eng, id) - lo) / (hi - lo);
            a = clamp((int32_t)(ev * (ARC_N - 1) + 0.5f), 0, ARC_N - 1);
            disc(cx + (int32_t)(arc_c[a] * 19.0f), cy + (int32_t)(arc_s[a] * 19.0f), 2, K_TEXT);
        }
    }
    disc(cx, cy, 14, RGB(40, 40, 48));
    disc(cx, cy, 12, RGB(28, 28, 34));
    a = clamp((int32_t)(nv * (ARC_N - 1) + 0.5f), 0, ARC_N - 1);
    px = cx + (int32_t)(arc_c[a] * 12.0f);
    py = cy + (int32_t)(arc_s[a] * 12.0f);
    cv_line(cx + (int32_t)(arc_c[a] * 3.0f), cy + (int32_t)(arc_s[a] * 3.0f), px, py, K_TEXT);
    text_c(cx, 50, &FONT_XS, param_label(id), K_TEXT);
    if (focus && m != 0.0f) {
        tint(ival(m * 100.0f), t);
        tcat(t, "%");
    } else {
        param_text(id, v, t);
    }
    {                                     /* a long value (FIFTH+8VA) in the small face, kept on the screen */
        const felucca_font_t *f = text_w(&FONT_S, t) > 56 ? &FONT_XS : &FONT_S;
        int32_t w = text_w(f, t), x = cx - w / 2;
        x = x < 1 ? 1 : x + w > 239 ? 239 - w : x;
        cv_text(x, f == &FONT_S ? 66 : 68, f, t, focus ? LFO_COL[ui.lfo] : c);
    }
}

static void draw_deck(void)
{
    int i;
    char t[32];
    cv_begin(240, DECK_H, K_BG);
    if (ui.sec == SEC_GLOBAL) {           /* the row SELECT picked, big: any knob changes it */
        int r = GLOBAL_ROWS[ui.glob];
        text_c(120, 8, &FONT_XS, global_label(r), K_GRAY);
        global_value(r, t);
        text_c(120, 24, &FONT_L, t, K_TEXT);
        text_c(120, 70, &FONT_XS, r == -2 ? "THE AUDIO LOAD" : "SELECT: ROW   KNOBS: VALUE", K_DIM);
    } else if (ui.sec == SEC_SAVE) {
        static const char *const L[3] = {"SLOT", "CURSOR", "LETTER"};
        for (i = 0; i < 3; i++) {
            if (i == 0)
                tint(ui.save_slot + 1, t);
            else if (i == 1)
                tint(ui.save_cur + 1, t);
            else {
                t[0] = ui.save_name[ui.save_cur] && ui.save_name[ui.save_cur] != ' ' ? ui.save_name[ui.save_cur] : '_';
                t[1] = 0;
            }
            text_c(30 + i * 60, 14, &FONT_M, t, K_YELLOW);
            text_c(30 + i * 60, 50, &FONT_XS, L[i], K_TEXT);
        }
        text_c(210, 50, &FONT_XS, "K1-K3", K_DIM);
    } else if (ui.sec == SEC_LFO && ui.lfopage == 2) {   /* MATRIX: the row and what it does */
        static const char *const L[4] = {"ROW", "LFO", "WHERE", "AMOUNT"};
        int l = ui.mlfo, id = DEST[ui.mdest];
        float a = 0.0f;
        matrix_scan();
        if (ui.mrow < mr_n) {
            l = mr_lfo[ui.mrow];
            id = mr_id[ui.mrow];
            a = drone_get_lfo_mod(eng, l, id);
        }
        for (i = 0; i < 4; i++) {
            if (i == 0) {
                if (ui.mrow < mr_n) {
                    tint(ui.mrow + 1, t);
                } else {
                    tcpy(t, "NEW", sizeof t);
                }
            } else if (i == 1) {
                tcpy(t, "LFO ", sizeof t);
                tint(l + 1, t + 4);
            } else if (i == 2) {
                dest_name(id, t);
            } else {
                tint(ival(a * 100.0f), t);
                tcat(t, "%");
            }
            {
                const felucca_font_t *f = text_w(&FONT_B, t) > 56 ? &FONT_XS : &FONT_B;
                text_c(30 + i * 60, 22, f, t, i == 1 || i == 3 ? LFO_COL[l] : K_TEXT);
            }
            text_c(30 + i * 60, 50, &FONT_XS, L[i], K_GRAY);
        }
    } else {
        for (i = 0; i < 4; i++) {
            int id = knob_id(i), sp = knob_spec(i);
            if (id >= 0) {
                knob(30 + i * 60, 24, id, ui.lfo_down != 0);
            } else if (sp == SPEC_STEP || sp == SPEC_FOLLOW) {
                if (sp == SPEC_STEP) {
                    tint(ui.sstep + 1, t);
                } else {
                    int f = (pget(VA(DV_FOLLOW)) > 0.5f ? 1 : 0) | (pget(VB(DV_FOLLOW)) > 0.5f ? 2 : 0);
                    static const char *const W[4] = {"NONE", "A", "B", "A + B"};
                    tcpy(t, W[f], sizeof t);
                }
                arc(30 + i * 60, 24, 19.0f, 0.0f, 1.0f, K_LINE, 3);
                disc(30 + i * 60, 24, 14, RGB(40, 40, 48));
                text_c(30 + i * 60, 16, &FONT_B, t, K_SEQ);
                text_c(30 + i * 60, 50, &FONT_XS, sp == SPEC_STEP ? "STEP" : "FOLLOW", K_TEXT);
            }
        }
    }
    cv_blit(0, DECK_Y);
}

static int page_moves(void)              /* a knob on this page that the LFO moves */
{
    int i, l;
    for (i = 0; i < 4; i++) {
        int id = knob_id(i);
        for (l = 0; id >= 0 && l < DRONE_NUM_LFOS; l++)
            if (drone_get_lfo_mod(eng, l, id) != 0.0f && pget(drone_lfo_param(l, 2)) > 0.0f)
                return 1;
    }
    return 0;
}

static int disp_animates(void)
{
    if (ui.sec == SEC_HOME || ui.sec == SEC_LFO || ui.sec == SEC_FX || ui.sec == SEC_SEQ)
        return 1;
    if (ui.sec == SEC_VOICE)
        return ui.vpage[ui.part] != 2 || page_moves();
    return 0;
}

void app_ui_init(void)
{
    int i;
    for (i = 0; i < ARC_N; i++) {
        float a = (135.0f + 270.0f * (float)i / (float)(ARC_N - 1)) * 0.0174532925f;
        arc_c[i] = fm_cosf(a);
        arc_s[i] = fm_sinf(a);
    }
    ui.browse = -1;
    lcd_fill(0, 0, 240, 240, K_BG);
    redraw_all();
    if (!eng)
        app_say("NO ENGINE", "MEMORY");
}

static void speak(void)
{
    if (ann_on() && ann_where())
        ann_say(APP_NAME, 0, ANN_NOW);
    ann_tick(plat_ms());
}

/* the CPU guard: fewer swarm layers while the render is near its budget, back up when there is room */
static void cpu_guard(uint32_t now)
{
    int layers = drone_get_max_layers(eng);
    if (now - ui.cpu_at < 500u)
        return;
    ui.cpu_at = now;
    ui.cpu = (int)plat_cpu_pct();
    if (ui.cpu > 88) {
        ui.cpu_lo = 0;
        if (++ui.cpu_hi >= 2 && layers > 2) {
            drone_set_max_layers(eng, layers - 1);
            ui.cpu_hi = 0;
        }
    } else if (ui.cpu < 65 && layers < max_layers) {
        ui.cpu_hi = 0;
        if (++ui.cpu_lo >= 8) {
            drone_set_max_layers(eng, layers + 1);
            ui.cpu_lo = 0;
        }
    } else {
        ui.cpu_hi = ui.cpu_lo = 0;
    }
    if (drone_get_max_layers(eng) > max_layers)
        drone_set_max_layers(eng, max_layers);
    if (ui.sec == SEC_GLOBAL)
        ui.disp = 1;
}

/* ------------------------------------------------------------------- link --- */
/* The Mac app over USB MIDI, in SysEx frames F0 7D 44 53 cmd .. F7 ("DS"; every byte 7 bits):
 *   HELLO  01                                     the Mac is there: answered with INFO; the FM-1 then tells it
 *                                                  its KEY, SCALE and OCT turns (SET)
 *   INFO   02 ver count(2) nuser used(2) preset(2) names(nuser x 16)   the FM-1's user slots
 *   SET    03 id(2) value(2)                       a parameter, 14 bits over its range (both ways; POWER never)
 *   MOD    04 lfo id(2) amount(2)                  an LFO route, 14 bits over -1..1
 *   PATCH  05 flags slot count(2) name(16) values(count x 2) nroutes routes(nroutes x 5: lfo id(2) amount(2))
 *            flags 1: play it (over the glide time), 2: keep it in user slot `slot`
 *   STORED 06 slot ok                              a PATCH kept (then INFO again)
 * two-byte numbers: the high 7 bits first */
#define LK_VER 1
enum { LK_HELLO = 1, LK_INFO = 2, LK_SET = 3, LK_MOD = 4, LK_PATCH = 5, LK_STORED = 6 };
static const int16_t LINK_OUT[] = {DP_KEY, DP_SCALE, VA(DV_OCT), VB(DV_OCT)};   /* the FM-1's turns the Mac follows */
#define NLINK_OUT ((int)(sizeof LINK_OUT / sizeof LINK_OUT[0]))
static struct {
    int on;                              /* a HELLO came in this USB session */
    uint32_t session;                    /* plat_usb_session at the HELLO */
    int last[NLINK_OUT];                 /* what the Mac knows of LINK_OUT */
    uint32_t from_at;                    /* the last frame from the Mac (ms) */
} lk;
#define LKP load_tmp                     /* a PATCH as it comes (preset_load's, free between loads) */

static int lk_on(void) { return lk.on && lk.session == plat_usb_session(); }
static uint32_t lk_q(int id, float v)    /* a value as 14 bits over its range */
{
    float lo, hi, u;
    drone_param_range(id, &lo, &hi);
    u = hi > lo ? (v - lo) / (hi - lo) : 0.0f;
    u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
    return (uint32_t)(u * 16383.0f + 0.5f);
}
static float lk_v(int id, uint32_t q)
{
    float lo, hi, v;
    drone_param_range(id, &lo, &hi);
    v = lo + (float)q / 16383.0f * (hi - lo);
    return stepped(id) ? (float)ival(v) : v;
}
static uint32_t lk_14(const uint8_t *b) { return ((uint32_t)(b[0] & 0x7Fu) << 7) | (b[1] & 0x7Fu); }
static void lk_put14(uint8_t *b, uint32_t x)
{
    b[0] = (uint8_t)(x >> 7 & 0x7Fu);
    b[1] = (uint8_t)(x & 0x7Fu);
}
static void lk_send(const uint8_t *body, uint32_t n)   /* body: cmd .. (the head and F0 / F7 around it) */
{
    static uint8_t f[4 + 2 + NUSER * NAME_LEN + 16];
    uint32_t i;
    if (n + 5u > sizeof f)
        return;
    f[0] = 0xF0;
    f[1] = 0x7D;
    f[2] = 0x44;
    f[3] = 0x53;
    for (i = 0; i < n; i++)
        f[4 + i] = body[i] & 0x7Fu;
    f[4 + n] = 0xF7;
    (void)plat_sysex_send(f, n + 5u);
}
static void lk_info(void)
{
    uint8_t b[10 + NUSER * NAME_LEN];
    int i, k;
    b[0] = LK_INFO;
    b[1] = LK_VER;
    lk_put14(b + 2, DP_COUNT);
    b[4] = NUSER;
    lk_put14(b + 5, user.used);
    lk_put14(b + 7, (uint32_t)cur_preset);
    for (i = 0; i < NUSER; i++)
        for (k = 0; k < NAME_LEN; k++) {
            char c = (user.used >> i & 1u) ? user.slot[i].name[k] : 0;
            b[9 + i * NAME_LEN + k] = (uint8_t)(c > 0 && c < 127 ? c : 0);
        }
    lk_send(b, 9u + NUSER * NAME_LEN);
}
static void lk_set_out(int id, float v)
{
    uint8_t b[5];
    b[0] = LK_SET;
    lk_put14(b + 1, (uint32_t)id);
    lk_put14(b + 3, lk_q(id, v));
    lk_send(b, 5u);
}
static void lk_mark(void)                /* what the Mac knows now: nothing to tell it */
{
    int i;
    for (i = 0; i < NLINK_OUT; i++)
        lk.last[i] = ival(pget(LINK_OUT[i]));
}

/* a PATCH frame (p: from its cmd) into lk.p; 0 = it does not fit this build */
static int lk_patch(const uint8_t *p, uint32_t n)
{
    uint32_t count, i, nr, at;
    if (n < 21u)
        return 0;
    count = lk_14(p + 3);
    if (count != DP_COUNT || n < 21u + 2u * count + 1u)
        return 0;
    for (i = 0; i < NAME_LEN; i++) {
        uint8_t c = p[5 + i];
        LKP.name[i] = (char)(c >= 32u && c < 127u ? c : 0);
    }
    LKP.name[NAME_LEN - 1] = 0;
    for (i = 0; i < count; i++)
        LKP.v[i] = lk_v((int)i, lk_14(p + 21 + 2 * i));
    at = 21u + 2u * count;
    nr = p[at++];
    LKP.nroutes = 0;
    for (i = 0; i < nr && at + 5u <= n; i++, at += 5u) {
        uint32_t l = p[at], id = lk_14(p + at + 1);
        float a = (float)lk_14(p + at + 3) / 16383.0f * 2.0f - 1.0f;
        if (l < DRONE_NUM_LFOS && id < DP_COUNT && LKP.nroutes < NROUTES && (a > 0.004f || a < -0.004f)) {
            route_t *r = &LKP.r[LKP.nroutes++];
            r->lfo = (uint8_t)l;
            r->id = (uint8_t)id;
            r->amt = (int16_t)(a * 30000.0f);
        }
    }
    return 1;
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    uint32_t id;
    if (n < 4u || p[0] != 0x7Du || p[1] != 0x44u || p[2] != 0x53u)
        return 0;
    p += 3;
    n -= 3u;
    lk.from_at = plat_ms();
    switch (p[0]) {
    case LK_HELLO:
        if (!lk_on())
            app_say("MAC", "CONNECTED");
        lk.on = 1;
        lk.session = plat_usb_session();
        lk_mark();
        lk_info();
        break;
    case LK_SET:
        if (n < 5u)
            break;
        id = lk_14(p + 1);
        if (id >= DP_COUNT || id == DP_POWER)
            break;
        drone_set_param(eng, (int)id, lk_v((int)id, lk_14(p + 3)));
        lk_mark();                       /* (the Mac's own: not told back) */
        edited();
        break;
    case LK_MOD:
        if (n < 6u)
            break;
        id = lk_14(p + 2);
        if (p[1] >= DRONE_NUM_LFOS || id >= DP_COUNT)
            break;
        {
            float a = (float)lk_14(p + 4) / 16383.0f * 2.0f - 1.0f;
            drone_set_lfo_mod(eng, p[1], (int)id, a > 0.004f || a < -0.004f ? a : 0.0f);
        }
        edited();
        break;
    case LK_PATCH: {
        int flags = p[1], slot = p[2], kept = 0;
        if (!lk_patch(p, n))
            break;
        if ((flags & 2) && slot < NUSER) {
            user.slot[slot] = LKP;
            user.used |= 1u << slot;
            user.magic = USER_MAGIC;
            user.count = DP_COUNT;
            kept = plat_store_save(OBJ_USER, &user, sizeof user) == 0;
            {
                uint8_t b[3] = {LK_STORED, (uint8_t)slot, (uint8_t)kept};
                lk_send(b, 3u);
            }
            lk_info();
        }
        if (flags & 1) {
            patch_apply(&LKP, 1);       /* over the glide time */
            if (kept)
                cur_preset = nfactory() + slot;
            dirty = !kept;
            unsaved = 1;
            lk_mark();
            redraw_all();
        }
        app_say(kept ? "SAVED FROM MAC" : "FROM THE MAC", LKP.name);
        break;
    }
    default:
        break;
    }
    return 1;
}

static void link_frame(void)             /* the FM-1's own KEY, SCALE and OCT turns to the Mac */
{
    int i;
    if (!lk_on())
        return;
    for (i = 0; i < NLINK_OUT; i++) {
        int v = ival(pget(LINK_OUT[i]));
        if (v != lk.last[i]) {
            lk.last[i] = v;
            lk_set_out(LINK_OUT[i], (float)v);
        }
    }
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    static uint32_t last_master;
    float p;
    if (!eng)
        return;
    input();
    speak();
    drone_idle(eng, 2);                  /* a voice's wavetable, rebuilt after its WAVE changed */
    lfo_record();
    br_record();
    cpu_guard(now);
    link_frame();

    /* PRESETS rests: the preset loads */
    if (ui.browse >= 0 && now - ui.browse_at > 400u) {
        preset_load(ui.browse, 1);   /* it moves there over the glide time */
        ui.browse = -1;
        redraw_all();
        app_say("PRESET", cur_name);
    }
    /* the drone switched off and silent: its sound kept (a flash write mutes the audio for a moment) */
    if (ui.off_at && now - ui.off_at > 3000u) {
        ui.off_at = 0;
        if (unsaved)
            settings_save();
    }
    /* the meter */
    p = drone_get_peak(eng);
    ui.meter = p > ui.meter ? p : ui.meter * 0.85f;
    ui.meter_l += ((p > ui.meter_l ? p : 0.0f) - ui.meter_l) * 0.2f;
    ui.meter_r = ui.meter_l;
    if (plat_master() / 64u != last_master) {
        last_master = plat_master() / 64u;
        ui.top = 1;
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.top = 1;
    }
    if (ui.flash_until && now >= ui.flash_until) {
        ui.flash_until = 0;
        ui.disp = 1;
    }
    leds();

    /* one strip a frame at most: the knobs first (they answer the hand), then the picture, then the header */
    if (ui.deck || (page_moves() && now - ui.deck_at > 66u)) {
        ui.deck = 0;
        ui.deck_at = now;
        draw_deck();
    } else if (ui.disp || (disp_animates() && now - ui.disp_at > 50u)) {
        ui.disp = 0;
        ui.disp_at = now;
        draw_disp();
    } else if (ui.top || now - ui.top_at > 80u) {
        ui.top = 0;
        ui.top_at = now;
        draw_top();
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "key"))
        *got = ival(pget(DP_KEY));
    else if (!strcmp(what, "scale"))
        *got = ival(pget(DP_SCALE));
    else if (!strcmp(what, "power"))
        *got = ival(pget(DP_POWER));
    else if (!strcmp(what, "sec"))
        *got = ui.sec;
    else if (!strcmp(what, "part"))
        *got = ui.part;
    else if (!strcmp(what, "page"))
        *got = ui.vpage[ui.part];
    else if (!strcmp(what, "preset"))
        *got = cur_preset;
    else if (!strcmp(what, "dirty"))
        *got = dirty;
    else if (!strcmp(what, "layers"))
        *got = drone_get_max_layers(eng);
    else if (!strcmp(what, "wave_b"))
        *got = ival(pget(VB(DV_WAVE)));
    else if (!strcmp(what, "oct_a"))
        *got = ival(pget(VA(DV_OCT)));
    else if (!strcmp(what, "vowel"))
        *got = ival(pget(VB(DV_VOWEL_ON)));
    else if (!strcmp(what, "mod_lpf_a"))     /* LFO amount on voice A's LPF, in % */
        *got = ival(drone_get_mod(eng, VA(DV_LPF)) * 100.0f);
    else if (!strcmp(what, "chorus_a"))
        *got = ival(pget(VA(DV_CHORUS)) * 100.0f);
    else if (!strcmp(what, "lfo"))
        *got = ui.lfo;
    else if (!strcmp(what, "breathe"))
        *got = ival(pget(DP_BREATHE) * 100.0f);
    else if (!strcmp(what, "lfopage"))
        *got = ui.lfopage;
    else if (!strcmp(what, "seqpage"))
        *got = ui.seqpage;
    else if (!strcmp(what, "sstep"))
        *got = ui.sstep;
    else if (!strcmp(what, "seq_on"))
        *got = ival(pget(DP_SEQ_ON));
    else if (!strcmp(what, "seq_step"))
        *got = drone_get_seq_step(eng);
    else if (!strcmp(what, "routes")) {
        matrix_scan();
        *got = mr_n;
    } else if (!strcmp(what, "deg2"))
        *got = ival(pget(DP_SEQ_DEG0 + 1));
    else if (!strcmp(what, "follow_a"))
        *got = ival(pget(VA(DV_FOLLOW)));
    else if (!strcmp(what, "fxpage"))
        *got = ui.fxpage;
    else if (!strcmp(what, "stereo_b"))
        *got = ival(pget(VB(DV_STEREO)) * 100.0f);
    else if (!strcmp(what, "link"))
        *got = lk_on();
    else if (!strcmp(what, "glide10"))
        *got = ival(pget(DP_GLIDE) * 10.0f);
    else if (!strcmp(what, "user_used"))
        *got = (int)user.used;
    else
        return 0;
    return 1;
}
#endif
