// Drone Synth DSP core.
//
// Signal flow per voice:
//   30 wavetable oscillators (5 chord tones x 6 swarm layers)
//     -> 3 buses (left / centre / right "singers")
//     -> vowel bank per bus (5 parallel zero-delay band-passes, voice B)
//     -> stereo -> 24 dB low-pass -> drive -> volume -> chorus
// Both voices -> reverb -> master volume -> limiter.

#include "dronedsp.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define TS 2048
#define TS_MASK (TS - 1)
#define PH_SHIFT 21
#define PH_FRAC_MASK ((1u << PH_SHIFT) - 1u)
#define PH_FRAC_SCALE (1.0f / (float)(1u << PH_SHIFT))
#define NT DRONE_NUM_WAVES
#define NL 10
#define NF 16
#define MAXH 512
#define NTONES 5
#define NUNI 6
#define NOSC (NTONES * NUNI)
#define NBUS 3
#define NFORM DRONE_NUM_FORMANTS
#define CTRL 32
#define RV_N 8
#define PI_F 3.14159265358979f
#define TWO_PI_F 6.28318530717959f

// ---------------------------------------------------------------------------
// Musical tables

static const int SCALES[DRONE_NUM_SCALES][7] = {
    {0, 2, 4, 5, 7, 9, 11}, // major
    {0, 2, 3, 5, 7, 8, 10}, // minor
    {0, 2, 3, 5, 7, 9, 10}, // dorian
    {0, 1, 3, 5, 7, 8, 10}, // phrygian
    {0, 2, 4, 6, 7, 9, 11}, // lydian
    {0, 2, 4, 5, 7, 9, 10}, // mixolydian
    {0, 2, 3, 5, 7, 8, 11}, // harmonic minor
    {0, 1, 4, 5, 7, 8, 11}, // bhairav
    {0, 1, 4, 5, 7, 8, 10}, // hijaz
    {0, 1, 3, 6, 7, 8, 11}, // todi
};

// Chords as scale degrees (0 = root, 7 = octave).
static const int CHORD_N[DRONE_NUM_CHORDS] = {1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 4};
static const int CHORD_DEG[DRONE_NUM_CHORDS][NTONES] = {
    {0, 0, 0, 0, 0}, // unison
    {0, 7, 0, 0, 0}, // octave
    {0, 4, 0, 0, 0}, // fifth
    {0, 4, 7, 0, 0}, // fifth + octave
    {0, 2, 4, 0, 0}, // triad
    {0, 1, 4, 0, 0}, // sus2
    {0, 3, 4, 0, 0}, // sus4
    {0, 2, 4, 5, 0}, // 6th
    {0, 2, 4, 6, 0}, // 7th
    {0, 3, 4, 6, 0}, // sus7
    {0, 2, 4, 8, 0}, // add9
    {0, 2, 4, 6, 8}, // 9th
    {0, 3, 6, 9, 0}, // quartal
};

static const float JUST[12] = {
    1.0f, 16.0f / 15.0f, 9.0f / 8.0f, 6.0f / 5.0f, 5.0f / 4.0f, 4.0f / 3.0f,
    45.0f / 32.0f, 3.0f / 2.0f, 8.0f / 5.0f, 5.0f / 3.0f, 9.0f / 5.0f, 15.0f / 8.0f,
};

// Bass-voice formants: A E I O U, then EU (ø), UU (y), AO (ɔ), M (hum).
static const float VOW_F[DRONE_NUM_VOWELS][NFORM] = {
    {600, 1040, 2250, 2450, 2750},
    {400, 1620, 2400, 2800, 3100},
    {250, 1750, 2600, 3050, 3340},
    {400, 750, 2400, 2600, 2900},
    {350, 600, 2400, 2675, 2950},
    {380, 1400, 2300, 2700, 3000},
    {260, 1600, 2100, 2800, 3200},
    {500, 800, 2400, 2600, 2900},
    {250, 1100, 2100, 2800, 3300},
};
static const float VOW_DB[DRONE_NUM_VOWELS][NFORM] = {
    {0, -7, -9, -9, -20},
    {0, -12, -9, -12, -18},
    {0, -30, -16, -22, -28},
    {0, -11, -21, -20, -40},
    {0, -20, -32, -28, -36},
    {0, -14, -18, -20, -32},
    {0, -22, -20, -24, -32},
    {0, -8, -20, -20, -36},
    {0, -26, -30, -34, -40},
};
static const float VOW_BW[DRONE_NUM_VOWELS][NFORM] = {
    {60, 70, 110, 120, 130},
    {40, 80, 100, 120, 120},
    {60, 90, 100, 120, 120},
    {40, 80, 100, 120, 120},
    {40, 80, 100, 120, 120},
    {50, 80, 100, 120, 120},
    {50, 80, 100, 120, 120},
    {50, 80, 100, 120, 120},
    {60, 100, 120, 130, 140},
};

// Swarm layer patterns.
static const float DET_U[NUNI] = {0.0f, 1.0f, -1.0f, 0.5f, -0.5f, 0.25f};
static const float W_U[NUNI] = {0.0f, -1.0f, 1.0f, 2.0f, -2.0f, 1.5f};
static const float W_T[NTONES] = {0.0f, 1.0f, 0.0f, 1.0f, 1.5f};
static const int BUS_U[NUNI] = {1, 0, 2, 0, 2, 1};
static const float BUS_SIZE[NBUS] = {0.95f, 1.0f, 1.06f};

// ---------------------------------------------------------------------------
// Helpers

static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

static inline uint32_t xs32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}
static inline float frand(uint32_t *s) { return (float)(xs32(s) >> 8) * (1.0f / 16777216.0f); }

// Read a circular buffer `d` samples behind write index `w` (linear interpolation).
// Integer index + separate fraction: exact no matter how long the engine runs.
// (A float read position like (float)w - d loses its fraction once w passes 2^24,
// which made the chorus and reverb whine after a few minutes.)
static inline float read_frac(const float *b, int mask, int w, float d)
{
    int di = (int)d;
    float f = d - (float)di;
    int i = w - di;
    float a = b[i & mask];
    return a + f * (b[(i - 1) & mask] - a);
}
static inline float frands(uint32_t *s) { return frand(s) * 2.0f - 1.0f; }

// Smooth random movement in roughly -1..1.
typedef struct {
    float v, v2, target, timer;
} Wander;

static inline float wander_tick(Wander *w, uint32_t *rng, float dt, float rate)
{
    w->timer -= dt * rate;
    if (w->timer <= 0.0f) {
        w->target = frands(rng);
        w->timer = 0.5f + frand(rng);
    }
    float c = dt * rate * 3.0f;
    if (c > 1.0f) c = 1.0f;
    w->v += (w->target - w->v) * c;
    w->v2 += (w->v - w->v2) * c;
    return w->v2 * 1.6f;
}

// ---------------------------------------------------------------------------
// Wavetables: NT tables x NL band-limited levels x NF frames x (TS + 1) samples

static float *gT = NULL;
static float gSin[TS];
#define TBL(t, l, f) (gT + ((((size_t)(t)*NL + (size_t)(l)) * NF + (size_t)(f)) * (TS + 1)))

static void gen_coefs(int table, float p, float *c, float *s)
{
    memset(c, 0, sizeof(float) * (MAXH + 1));
    memset(s, 0, sizeof(float) * (MAXH + 1));
    switch (table) {
    case 0: { // CLASSIC: sine -> triangle -> saw -> square -> narrow pulse
        float x = p * 4.0f;
        int seg = (int)x;
        if (seg > 3) seg = 3;
        float fr = x - (float)seg;
        if (seg < 3) {
            for (int k = 1; k <= MAXH; k++) {
                int odd = k & 1;
                float key[4];
                key[0] = (k == 1) ? 0.7f : 0.0f;
                key[1] = odd ? ((((k - 1) / 2) & 1) ? -0.81f : 0.81f) / (float)(k * k) : 0.0f;
                key[2] = (odd ? 0.6366f : -0.6366f) / (float)k;
                key[3] = odd ? 0.6366f / (float)k : 0.0f;
                s[k] = lerpf(key[seg], key[seg + 1], fr);
            }
        } else {
            float d = 0.5f - 0.42f * fr;
            for (int k = 1; k <= MAXH; k++) {
                float a = TWO_PI_F * (float)k * d;
                c[k] = sinf(a) / (PI_F * (float)k);
                s[k] = (1.0f - cosf(a)) / (PI_F * (float)k);
            }
        }
        break;
    }
    case 1: { // ORGAN: drawbar-like partials fading in
        static const int P[13] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32};
        float a = 1.0f + p * 12.0f;
        for (int j = 0; j < 13; j++) {
            float g = clampf(a - (float)j, 0.0f, 1.0f) / sqrtf(1.0f + 0.6f * (float)j);
            s[P[j]] = (j & 1) ? -g : g;
        }
        break;
    }
    case 2: { // VOX: glottal buzz, soft/breathy -> pressed. Every harmonic is
              // present (no spectral zeros) so a formant always finds an overtone.
        float kc = 1.5f * exp2f(p * 6.0f);
        for (int k = 1; k <= MAXH; k++) {
            float r = (float)k / kc;
            float a = 1.0f / ((float)k * sqrtf(1.0f + r * r));
            float ph = -atanf(r);
            c[k] = a * sinf(ph);
            s[k] = a * cosf(ph);
        }
        break;
    }
    case 3: { // REED: harmonium -> buzzing tanpura
        float cen = 3.0f + 13.0f * p, amp = 1.5f + 5.0f * p, wid = 1.5f + 3.5f * p;
        for (int k = 1; k <= MAXH; k++) {
            float d = ((float)k - cen) / wid;
            float a = (1.0f + amp * expf(-d * d)) / (float)k;
            if (!(k & 1)) a *= 0.7f;
            s[k] = a;
        }
        break;
    }
    default: { // GLASS: sparse partial sets
        static const int A[] = {1, 2, 4, 8, 16, 32};
        static const int B[] = {1, 3, 9, 27, 2, 6, 18};
        static const int C[] = {1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31};
        float x = p * 3.0f;
        float wa = clampf(1.0f - x, 0.0f, 1.0f);
        float wb = clampf(1.0f - fabsf(x - 1.0f), 0.0f, 1.0f);
        float wc = clampf(1.0f - fabsf(x - 2.0f), 0.0f, 1.0f);
        float wd = clampf(x - 2.0f, 0.0f, 1.0f);
        for (unsigned i = 0; i < sizeof(A) / sizeof(int); i++) s[A[i]] += wa / sqrtf((float)A[i]);
        for (unsigned i = 0; i < sizeof(B) / sizeof(int); i++) s[B[i]] += wb / sqrtf((float)B[i]);
        for (unsigned i = 0; i < sizeof(C) / sizeof(int); i++) s[C[i]] += wc / sqrtf((float)C[i]);
        for (int k = 1; k <= 41; k += 2) s[k] += wd / sqrtf((float)k);
        break;
    }
    }
}

static void build_tables(void)
{
    if (gT) return;
    float *tbl = (float *)malloc(sizeof(float) * (size_t)NT * NL * NF * (TS + 1));
    for (int i = 0; i < TS; i++) gSin[i] = (float)sin(2.0 * M_PI * (double)i / (double)TS);
    gT = tbl;

    float c[MAXH + 1], s[MAXH + 1];
    float buf[TS];
    for (int t = 0; t < NT; t++) {
        for (int f = 0; f < NF; f++) {
            gen_coefs(t, (float)f / (float)(NF - 1), c, s);
            double e = 0.0;
            for (int k = 1; k <= MAXH; k++) e += 0.5 * ((double)c[k] * c[k] + (double)s[k] * s[k]);
            float scale = e > 1e-12 ? 0.3f / (float)sqrt(e) : 0.0f;
            memset(buf, 0, sizeof(buf));
            for (int L = NL - 1; L >= 0; L--) {
                int hi = MAXH >> L;
                int lo = (L == NL - 1) ? 1 : (MAXH >> (L + 1)) + 1;
                for (int k = lo; k <= hi; k++) {
                    float ck = c[k] * scale, sk = s[k] * scale;
                    if (ck == 0.0f && sk == 0.0f) continue;
                    for (int n = 0; n < TS; n++) {
                        int idx = (k * n) & TS_MASK;
                        buf[n] += sk * gSin[idx] + ck * gSin[(idx + TS / 4) & TS_MASK];
                    }
                }
                float *dst = TBL(t, L, f);
                memcpy(dst, buf, sizeof(buf));
                dst[TS] = buf[0];
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Building blocks

typedef struct {
    uint32_t phase, inc;
    int active, key, semis, shift, level;
    float env, glideRand, att;
    float gPrev, dispGain, dispCents, dispMidi;
    Wander w1, w2, w3;
    float vibPh, vibRate;
    uint32_t rng;
} Osc;

typedef struct {
    float ic1, ic2, a1, a2, a3, gain;
} Svf;

typedef struct {
    float *b[2];
    int mask, w;
    float ph[3];
    float dPrev[3];
} Chorus;

typedef struct {
    float *buf[RV_N];
    int mask, w;
    float len[RV_N];
    float g[RV_N];
    float lp[RV_N];
    float *ap[2][4];
    int apLen[2][4], apIdx[2][4];
    float *pre[2];
    int preLen, preIdx;
    float modPh[4], modInc[4], modDepth;
    float damp, outGain;
} Reverb;

typedef struct {
    Osc osc[NOSC];
    int choir;
    int table, tableNext;
    float tableX;
    float norm, act;
    // vowel
    float vLogF[2][NFORM], vDb[2][NFORM], vLogBw[2][NFORM];
    int vInit;
    Svf form[NBUS][NFORM];
    float bodyLp[NBUS][2], bodyCoef;
    Wander busW[NBUS];
    float vowelMix;
    float dispF[NFORM], dispA[NFORM], dispQ[NFORM];
    uint32_t rng;
    // filter / drive / volume
    Svf lp[2][2];
    float lpGain, drvG, drvComp, volPrev, chMixPrev;
    Chorus ch;
} Voice;

struct DroneEngine {
    double sr;
    float p[DP_COUNT], mod[DP_COUNT], eff[DP_COUNT], sm[DP_COUNT];
    int smInit;
    double lfoPhase;
    float lfoVal, driftA, driftB;
    uint32_t rng;
    Voice voice[2];
    Reverb rev;
    float masterPrev, power;
    float dcX[2], dcY[2], limEnv;
    float peak;
};

// ---------------------------------------------------------------------------
// Parameter metadata

void drone_param_range(int id, float *lo, float *hi)
{
    float a = 0.0f, b = 1.0f;
    if (id < DP_VOICE_BASE) {
        switch (id) {
        case DP_KEY: b = 11.0f; break;
        case DP_SCALE: b = (float)(DRONE_NUM_SCALES - 1); break;
        case DP_LFO_SHAPE: b = (float)(DRONE_NUM_LFO_SHAPES - 1); break;
        case DP_TUNE_REF: a = 400.0f; b = 480.0f; break;
        case DP_GLIDE: a = 0.05f; b = 12.0f; break;
        default: break;
        }
    } else {
        switch ((id - DP_VOICE_BASE) % DV_COUNT) {
        case DV_CHORD: b = (float)(DRONE_NUM_CHORDS - 1); break;
        case DV_OCT: a = -2.0f; b = 2.0f; break;
        case DV_WAVE: b = (float)(DRONE_NUM_WAVES - 1); break;
        case DV_VOWEL1:
        case DV_VOWEL2: b = (float)(DRONE_NUM_VOWELS - 1); break;
        default: break;
        }
    }
    if (lo) *lo = a;
    if (hi) *hi = b;
}

int drone_param_stepped(int id)
{
    if (id < DP_VOICE_BASE) return id == DP_KEY || id == DP_SCALE || id == DP_LFO_SHAPE || id == DP_JUST || id == DP_POWER;
    int v = (id - DP_VOICE_BASE) % DV_COUNT;
    return v == DV_CHORD || v == DV_OCT || v == DV_WAVE || v == DV_VOWEL_ON || v == DV_VOWEL1 || v == DV_VOWEL2;
}

int drone_chord_semitones(int scale, int chord, int *out)
{
    if (scale < 0 || scale >= DRONE_NUM_SCALES || chord < 0 || chord >= DRONE_NUM_CHORDS) return 0;
    int n = CHORD_N[chord];
    for (int t = 0; t < n; t++) {
        int d = CHORD_DEG[chord][t];
        out[t] = SCALES[scale][d % 7] + 12 * (d / 7);
    }
    return n;
}

// ---------------------------------------------------------------------------
// Allocation

static int next_pow2(int n)
{
    int p = 1;
    while (p < n) p <<= 1;
    return p;
}

static void free_buffers(DroneEngine *e)
{
    for (int v = 0; v < 2; v++)
        for (int c = 0; c < 2; c++) {
            free(e->voice[v].ch.b[c]);
            e->voice[v].ch.b[c] = NULL;
        }
    Reverb *r = &e->rev;
    for (int i = 0; i < RV_N; i++) {
        free(r->buf[i]);
        r->buf[i] = NULL;
    }
    for (int c = 0; c < 2; c++) {
        for (int a = 0; a < 4; a++) {
            free(r->ap[c][a]);
            r->ap[c][a] = NULL;
        }
        free(r->pre[c]);
        r->pre[c] = NULL;
    }
}

static void init_dsp(DroneEngine *e, double sr)
{
    static const float RV_LEN[RV_N] = {0.0431f, 0.0537f, 0.0671f, 0.0797f, 0.0971f, 0.1139f, 0.1319f, 0.1493f};
    static const float AP_LEN[2][4] = {{0.0047f, 0.0036f, 0.0127f, 0.0093f}, {0.0051f, 0.0033f, 0.0119f, 0.0101f}};
    static const float MOD_HZ[4] = {0.11f, 0.17f, 0.23f, 0.31f};

    e->sr = sr;
    e->smInit = 0;
    e->lfoPhase = 0.0;
    e->lfoVal = 0.0f;
    e->driftA = e->driftB = 0.0f;
    e->masterPrev = 0.0f;
    e->power = 0.0f;
    e->dcX[0] = e->dcX[1] = e->dcY[0] = e->dcY[1] = 0.0f;
    e->limEnv = 0.0f;
    e->peak = 0.0f;

    for (int vi = 0; vi < 2; vi++) {
        Voice *v = &e->voice[vi];
        memset(v, 0, sizeof(Voice));
        v->choir = vi == 1;
        v->tableX = 1.0f;
        v->table = v->tableNext = -1;
        v->norm = 1.0f;
        v->rng = 0x9E3779B9u * (uint32_t)(vi + 1);
        for (int i = 0; i < NOSC; i++) {
            Osc *o = &v->osc[i];
            o->rng = 0x1234567u + 7919u * (uint32_t)(i + 1) + 104729u * (uint32_t)vi;
            xs32(&o->rng);
            o->phase = xs32(&o->rng);
            o->glideRand = 0.6f + frand(&o->rng);
            o->vibRate = 4.6f + 1.6f * frand(&o->rng);
            o->vibPh = frand(&o->rng) * TWO_PI_F;
            o->att = 1.0f;
            o->w1.target = frands(&o->rng);
            o->w2.target = frands(&o->rng);
            o->w3.target = frands(&o->rng);
            o->w2.v = o->w2.v2 = frands(&o->rng) * 0.5f;
        }
        int n = next_pow2((int)(0.05 * sr) + 8);
        v->ch.mask = n - 1;
        v->ch.w = 0;
        for (int c = 0; c < 2; c++) v->ch.b[c] = (float *)calloc((size_t)n, sizeof(float));
        v->ch.ph[0] = 0.0f;
        v->ch.ph[1] = 2.1f;
        v->ch.ph[2] = 4.2f;
        v->ch.dPrev[0] = 0.011f * (float)sr;
        v->ch.dPrev[1] = 0.013f * (float)sr;
        v->ch.dPrev[2] = 0.017f * (float)sr;
    }

    Reverb *r = &e->rev;
    memset(r, 0, sizeof(Reverb));
    int n = next_pow2((int)(0.16 * sr) + 64);
    r->mask = n - 1;
    for (int i = 0; i < RV_N; i++) {
        r->buf[i] = (float *)calloc((size_t)n, sizeof(float));
        r->len[i] = RV_LEN[i] * (float)sr;
    }
    for (int c = 0; c < 2; c++) {
        for (int a = 0; a < 4; a++) {
            r->apLen[c][a] = (int)(AP_LEN[c][a] * sr) | 1;
            r->ap[c][a] = (float *)calloc((size_t)r->apLen[c][a], sizeof(float));
        }
        r->preLen = (int)(0.02 * sr) + 1;
        r->pre[c] = (float *)calloc((size_t)r->preLen, sizeof(float));
    }
    for (int i = 0; i < 4; i++) {
        r->modPh[i] = 1.3f * (float)i;
        r->modInc[i] = TWO_PI_F * MOD_HZ[i] / (float)sr;
    }
    r->modDepth = 0.0007f * (float)sr;
    r->damp = 1.0f - expf(-TWO_PI_F * 5500.0f / (float)sr);
    r->outGain = 0.1f;
}

DroneEngine *drone_create(double sampleRate)
{
    build_tables();
    DroneEngine *e = (DroneEngine *)calloc(1, sizeof(DroneEngine));
    e->rng = 0xC0FFEEu;
    for (int i = 0; i < DP_COUNT; i++) {
        float lo, hi;
        drone_param_range(i, &lo, &hi);
        e->p[i] = lo;
    }
    e->p[DP_TUNE_REF] = 440.0f;
    e->p[DP_GLIDE] = 3.0f;
    e->p[DP_VOICE_SIZE] = 0.5f;
    e->p[DP_WIDTH] = 0.7f;
    e->p[DP_VOLUME] = 0.7f;
    e->p[DP_SPEED] = 0.5f;
    init_dsp(e, sampleRate);
    return e;
}

void drone_destroy(DroneEngine *e)
{
    if (!e) return;
    free_buffers(e);
    free(e);
}

void drone_set_sample_rate(DroneEngine *e, double sampleRate)
{
    if (sampleRate == e->sr) return;
    free_buffers(e);
    init_dsp(e, sampleRate);
}

void drone_set_param(DroneEngine *e, int id, float value)
{
    if (id < 0 || id >= DP_COUNT) return;
    float lo, hi;
    drone_param_range(id, &lo, &hi);
    e->p[id] = clampf(value, lo, hi);
}

float drone_get_param(const DroneEngine *e, int id) { return (id < 0 || id >= DP_COUNT) ? 0.0f : e->p[id]; }

void drone_set_mod(DroneEngine *e, int id, float amount)
{
    if (id < 0 || id >= DP_COUNT) return;
    e->mod[id] = clampf(amount, -1.0f, 1.0f);
}

float drone_get_mod(const DroneEngine *e, int id) { return (id < 0 || id >= DP_COUNT) ? 0.0f : e->mod[id]; }
float drone_get_effective(const DroneEngine *e, int id) { return (id < 0 || id >= DP_COUNT) ? 0.0f : e->eff[id]; }
float drone_get_lfo(const DroneEngine *e) { return e->lfoVal; }

float drone_get_peak(DroneEngine *e)
{
    float p = e->peak;
    e->peak = 0.0f;
    return p;
}

void drone_get_wave(int table, float pos, float *out, int n)
{
    build_tables();
    table = table < 0 ? 0 : (table >= NT ? NT - 1 : table);
    float fp = clampf(pos, 0.0f, 1.0f) * (float)(NF - 1);
    int fa = (int)fp;
    if (fa > NF - 2) fa = NF - 2;
    float fr = fp - (float)fa;
    const float *a = TBL(table, 2, fa), *b = TBL(table, 2, fa + 1);
    for (int i = 0; i < n; i++) {
        int idx = (int)((float)i * (float)TS / (float)n) & TS_MASK;
        out[i] = lerpf(a[idx], b[idx], fr);
    }
}

int drone_get_osc_state(const DroneEngine *e, int voice, float *midi, float *gain, float *cents)
{
    const Voice *v = &e->voice[voice & 1];
    for (int i = 0; i < NOSC; i++) {
        midi[i] = v->osc[i].dispMidi;
        gain[i] = v->osc[i].dispGain;
        cents[i] = v->osc[i].dispCents;
    }
    return NOSC;
}

void drone_get_formants(const DroneEngine *e, int voice, float *hz, float *amp, float *q)
{
    const Voice *v = &e->voice[voice & 1];
    for (int f = 0; f < NFORM; f++) {
        hz[f] = v->dispF[f];
        amp[f] = v->dispA[f];
        q[f] = v->dispQ[f];
    }
}

// ---------------------------------------------------------------------------
// Control rate

static void lfo_tick(DroneEngine *e, float dt)
{
    float hz = 0.02f * exp2f(e->p[DP_LFO_SPEED] * 9.0f);
    e->lfoPhase += (double)(hz * dt);
    if (e->lfoPhase >= 1.0) {
        e->lfoPhase -= floor(e->lfoPhase);
        e->driftA = e->driftB;
        e->driftB = frands(&e->rng);
    }
    float ph = (float)e->lfoPhase;
    int shape = (int)lroundf(e->p[DP_LFO_SHAPE]);
    if (shape == 3) { // drift: smooth random
        float u = 0.5f - 0.5f * cosf(PI_F * ph);
        e->lfoVal = lerpf(e->driftA, e->driftB, u);
    } else {
        e->lfoVal = drone_lfo_shape(shape, ph);
    }
}

float drone_lfo_shape(int shape, float ph)
{
    switch (shape) {
    case 0:
        return sinf(TWO_PI_F * ph);
    case 1: { // breath: quicker in, slower out
        float u = ph < 0.4f ? 0.5f - 0.5f * cosf(PI_F * ph / 0.4f) : 0.5f + 0.5f * cosf(PI_F * (ph - 0.4f) / 0.6f);
        return 2.0f * u - 1.0f;
    }
    case 2: // shruti box bellows: steady pressure with a dip at each turn
        return 2.0f * sqrtf(fabsf(sinf(PI_F * ph))) - 1.0f;
    default:
        return 0.0f;
    }
}

float drone_get_lfo_phase(const DroneEngine *e) { return (float)e->lfoPhase; }

static void params_tick(DroneEngine *e, float dt)
{
    float depth = e->p[DP_LFO_DEPTH];
    float coef = 1.0f - expf(-dt / 0.03f);
    for (int id = 0; id < DP_COUNT; id++) {
        float lo, hi;
        drone_param_range(id, &lo, &hi);
        float x = e->p[id];
        float m = e->mod[id];
        if (m != 0.0f) x += e->lfoVal * depth * m * 0.5f * (hi - lo);
        x = clampf(x, lo, hi);
        if (drone_param_stepped(id)) {
            x = roundf(x);
            e->eff[id] = x;
            e->sm[id] = x;
        } else {
            e->eff[id] = x;
            if (!e->smInit) e->sm[id] = x;
            else e->sm[id] += (x - e->sm[id]) * coef;
        }
    }
    e->smInit = 1;
}

static inline void svf_set(Svf *f, float hz, float q, float sr)
{
    float g = tanf(PI_F * clampf(hz, 10.0f, 0.45f * sr) / sr);
    float k = 1.0f / q;
    f->a1 = 1.0f / (1.0f + g * (g + k));
    f->a2 = g * f->a1;
    f->a3 = g * f->a2;
}

// ---------------------------------------------------------------------------
// Voice

static void voice_render(DroneEngine *e, Voice *v, int vi, int n, float dt, float *outL, float *outR)
{
    const int base = DP_VOICE_BASE + vi * DV_COUNT;
    const float *S = e->sm + base;
    const float *E = e->eff + base;
    const float sr = (float)e->sr;
    const float invN = 1.0f / (float)n;

    float bus[NBUS][CTRL];
    memset(bus, 0, sizeof(bus));

    // ---- notes ------------------------------------------------------------
    int key = (int)e->eff[DP_KEY];
    int scale = (int)e->eff[DP_SCALE];
    int chord = (int)E[DV_CHORD];
    int oct = (int)E[DV_OCT];
    int just = e->eff[DP_JUST] > 0.5f;
    int ntones = CHORD_N[chord];
    float spread = S[DV_SPREAD], swarm = S[DV_SWARM], fl = S[DV_FLUTTER];
    float detCents = S[DV_DETUNE] * S[DV_DETUNE] * 50.0f;
    float rateMul = 0.25f * exp2f(e->sm[DP_SPEED] * 4.0f);
    float glide = e->p[DP_GLIDE];
    float tune = e->p[DP_TUNE_REF];
    float layers = swarm * (float)(NUNI - 1);

    // wavetable crossfade
    int wantTable = (int)E[DV_WAVE];
    if (v->table < 0) v->table = v->tableNext = wantTable;
    if (v->tableX >= 1.0f && wantTable != v->table) {
        v->tableNext = wantTable;
        v->tableX = 0.0f;
    }
    float x0 = v->tableX, x1 = x0;
    if (x0 < 1.0f) {
        x1 = x0 + dt / 0.15f;
        if (x1 > 1.0f) x1 = 1.0f;
    }

    float gt[NOSC];
    float sumsq = 0.0f;
    for (int t = 0; t < NTONES; t++) {
        int wantActive = t < ntones;
        int semis = 0;
        if (wantActive) {
            int d = CHORD_DEG[chord][t];
            semis = SCALES[scale][d % 7] + 12 * (d / 7);
        }
        for (int u = 0; u < NUNI; u++) {
            int i = t * NUNI + u;
            Osc *o = &v->osc[i];
            int shift = 0;
            if (wantActive) {
                float w = W_U[u] + (u == 0 ? W_T[t] : 0.3f * W_T[t]);
                shift = oct + (int)lroundf(spread * w);
                int midi = 36 + key + semis + 12 * shift;
                while (midi > 100) {
                    midi -= 12;
                    shift--;
                }
                while (midi < 24) {
                    midi += 12;
                    shift++;
                }
            }
            int match = o->active && wantActive && o->key == key && o->semis == semis && o->shift == shift;
            float rate = dt / (0.5f * glide * o->glideRand);
            int assign = 0;
            if (!o->active) {
                assign = wantActive;
            } else if (!match) {
                o->env -= rate;
                if (o->env <= 0.0f) {
                    o->env = 0.0f;
                    if (wantActive) assign = 1;
                    else o->active = 0;
                }
            } else if (o->env < 1.0f) {
                o->env += rate;
                if (o->env > 1.0f) o->env = 1.0f;
            }
            if (assign) {
                o->active = 1;
                o->env = 0.0f;
                o->key = key;
                o->semis = semis;
                o->shift = shift;
                int ss = shift - oct;
                o->att = ss > 0 ? powf(0.7f, (float)ss) : powf(0.9f, (float)(-ss));
                o->level = -1;
            }
            float ug = (u == 0) ? 1.0f : 0.85f * clampf(layers - (float)(u - 1), 0.0f, 1.0f);
            float en = o->env * o->env * (3.0f - 2.0f * o->env);
            float g = o->active ? en * ug * o->att : 0.0f;
            gt[i] = g;
            sumsq += g * g;
        }
    }
    float normT = 1.0f / sqrtf(sumsq > 1.0f ? sumsq : 1.0f);
    v->norm += (normT - v->norm) * clampf(dt * 20.0f, 0.0f, 1.0f);
    v->act = sumsq > 1.0f ? 1.0f : sumsq;

    // ---- oscillators ------------------------------------------------------
    float posBase = S[DV_POS];
    for (int i = 0; i < NOSC; i++) {
        Osc *o = &v->osc[i];
        int t = i / NUNI, u = i % NUNI;
        float w1 = wander_tick(&o->w1, &o->rng, dt, 0.6f * rateMul);
        float w2 = wander_tick(&o->w2, &o->rng, dt, 0.15f * rateMul);
        float w3 = wander_tick(&o->w3, &o->rng, dt, 0.3f * rateMul);
        float g1 = gt[i] * v->norm;
        o->dispGain = gt[i];
        if (!o->active || (g1 < 1e-5f && o->gPrev < 1e-5f)) {
            o->phase += o->inc * (uint32_t)n;
            o->gPrev = g1;
            continue;
        }
        float sgn = (t & 1) ? -1.0f : 1.0f;
        float cents;
        if (v->choir) {
            o->vibPh += TWO_PI_F * o->vibRate * dt;
            if (o->vibPh > TWO_PI_F) o->vibPh -= TWO_PI_F;
            cents = detCents * (0.35f * DET_U[u] * sgn + 0.9f * w2) + fl * fl * 22.0f * w1 +
                    fl * 6.0f * sinf(o->vibPh) * (0.6f + 0.4f * w3);
        } else {
            cents = detCents * DET_U[u] * sgn * (1.0f + 0.11f * (float)t) + fl * fl * 22.0f * w1;
        }
        float rel = just ? JUST[o->semis % 12] * (float)(1 << (o->semis / 12)) : exp2f((float)o->semis / 12.0f);
        float hz = tune * exp2f((float)(36 + o->key - 69) / 12.0f) * rel * ldexpf(1.0f, o->shift);
        if (o->level < 0) {
            float maxH = 0.5f * sr / (hz * 1.15f);
            int L = 0;
            while (L < NL - 1 && (float)(MAXH >> L) > maxH) L++;
            o->level = L;
        }
        o->dispMidi = (float)(36 + o->key + o->semis + 12 * o->shift);
        o->dispCents = cents;
        hz *= exp2f(cents * (1.0f / 1200.0f));
        o->inc = (uint32_t)((double)hz / e->sr * 4294967296.0);

        float fp = clampf(posBase + fl * 0.22f * w3, 0.0f, 1.0f) * (float)(NF - 1);
        int fa = (int)fp;
        if (fa > NF - 2) fa = NF - 2;
        float fr = fp - (float)fa;

        float *dst = bus[(t + BUS_U[u]) % NBUS];
        uint32_t ph = o->phase, inc = o->inc;
        float g = o->gPrev, gStep = (g1 - o->gPrev) * invN;
        const float *a = TBL(v->table, o->level, fa);
        const float *b = a + (TS + 1);
        if (x0 >= 1.0f) {
            for (int s = 0; s < n; s++) {
                uint32_t idx = ph >> PH_SHIFT;
                float f = (float)(ph & PH_FRAC_MASK) * PH_FRAC_SCALE;
                float ya = a[idx] + f * (a[idx + 1] - a[idx]);
                float yb = b[idx] + f * (b[idx + 1] - b[idx]);
                dst[s] += (ya + fr * (yb - ya)) * g;
                g += gStep;
                ph += inc;
            }
        } else {
            const float *c = TBL(v->tableNext, o->level, fa);
            const float *d = c + (TS + 1);
            float x = x0, xStep = (x1 - x0) * invN;
            for (int s = 0; s < n; s++) {
                uint32_t idx = ph >> PH_SHIFT;
                float f = (float)(ph & PH_FRAC_MASK) * PH_FRAC_SCALE;
                float ya = a[idx] + f * (a[idx + 1] - a[idx]);
                float yb = b[idx] + f * (b[idx + 1] - b[idx]);
                float yc = c[idx] + f * (c[idx + 1] - c[idx]);
                float yd = d[idx] + f * (d[idx + 1] - d[idx]);
                float y1 = ya + fr * (yb - ya), y2 = yc + fr * (yd - yc);
                dst[s] += (y1 + x * (y2 - y1)) * g;
                g += gStep;
                x += xStep;
                ph += inc;
            }
        }
        o->phase = ph;
        o->gPrev = g1;
    }
    v->tableX = x1;
    if (x1 >= 1.0f) v->table = v->tableNext;

    // ---- vowel bank -------------------------------------------------------
    float vmTarget = E[DV_VOWEL_ON] > 0.5f ? 1.0f : 0.0f;
    float vm0 = v->vowelMix, vm1 = vm0;
    if (vm1 < vmTarget) {
        vm1 += dt / 0.2f;
        if (vm1 > 1.0f) vm1 = 1.0f;
    } else if (vm1 > vmTarget) {
        vm1 -= dt / 0.2f;
        if (vm1 < 0.0f) vm1 = 0.0f;
    }
    v->vowelMix = vm1;
    {
        int a = (int)E[DV_VOWEL1], b = (int)E[DV_VOWEL2];
        float c = v->vInit ? clampf(dt / 0.07f, 0.0f, 1.0f) : 1.0f;
        v->vInit = 1;
        for (int f = 0; f < NFORM; f++) {
            v->vLogF[0][f] += (logf(VOW_F[a][f]) - v->vLogF[0][f]) * c;
            v->vLogF[1][f] += (logf(VOW_F[b][f]) - v->vLogF[1][f]) * c;
            v->vDb[0][f] += (VOW_DB[a][f] - v->vDb[0][f]) * c;
            v->vDb[1][f] += (VOW_DB[b][f] - v->vDb[1][f]) * c;
            v->vLogBw[0][f] += (logf(VOW_BW[a][f]) - v->vLogBw[0][f]) * c;
            v->vLogBw[1][f] += (logf(VOW_BW[b][f]) - v->vLogBw[1][f]) * c;
        }
    }
    float mix = S[DV_VMIX];
    float size = exp2f((e->sm[DP_VOICE_SIZE] - 0.5f) * 0.9f);
    float bwScale = 2.2f * exp2f(-S[DV_VRES] * 3.8f);
    if (vm0 > 0.0f || vm1 > 0.0f) {
        float breath = e->sm[DP_BREATH] * 0.05f * v->act;
        // LOWS: everything below the crossover skips the vowel bank and is
        // added back untouched ("reintroduce the lows").
        v->bodyCoef = 1.0f - expf(-TWO_PI_F * 20.0f * powf(25.0f, S[DV_LOWS]) / sr);
        for (int b = 0; b < NBUS; b++) {
            float hum = 1.0f + 0.03f * fl * wander_tick(&v->busW[b], &v->rng, dt, 0.25f * rateMul);
            float sz = size * BUS_SIZE[b] * hum;
            float fg[NFORM];
            for (int f = 0; f < NFORM; f++) {
                float hz = clampf(expf(lerpf(v->vLogF[0][f], v->vLogF[1][f], mix)) * sz, 40.0f, 0.45f * sr);
                float bw = expf(lerpf(v->vLogBw[0][f], v->vLogBw[1][f], mix)) * bwScale;
                float q = clampf(hz / bw, 0.7f, 90.0f);
                float amp = powf(10.0f, lerpf(v->vDb[0][f], v->vDb[1][f], mix) * 0.05f) * powf(q * 0.1f, 0.25f);
                svf_set(&v->form[b][f], hz, q, sr);
                // normalised band-pass (k * v1), alternating sign avoids notches between formants
                fg[f] = amp / q * ((f & 1) ? -1.0f : 1.0f);
                if (b == 1) {
                    v->dispF[f] = hz;
                    v->dispA[f] = amp;
                    v->dispQ[f] = q;
                }
            }
            float *x = bus[b];
            float m = vm0, mStep = (vm1 - vm0) * invN;
            float b1 = v->bodyLp[b][0], b2 = v->bodyLp[b][1], bc = v->bodyCoef;
            Svf *F = v->form[b];
            for (int s = 0; s < n; s++) {
                float in = x[s];
                b1 += (in - b1) * bc;
                b2 += (b1 - b2) * bc;
                float xin = in - b2 + frands(&v->rng) * breath;
                float y = 0.0f;
                for (int f = 0; f < NFORM; f++) {
                    Svf *q = &F[f];
                    float v3 = xin - q->ic2;
                    float v1 = q->a1 * q->ic1 + q->a2 * v3;
                    float v2 = q->ic2 + q->a2 * q->ic1 + q->a3 * v3;
                    q->ic1 = 2.0f * v1 - q->ic1;
                    q->ic2 = 2.0f * v2 - q->ic2;
                    y += fg[f] * v1;
                }
                x[s] = in + m * (b2 + y * 3.2f - in);
                m += mStep;
            }
            v->bodyLp[b][0] = b1;
            v->bodyLp[b][1] = b2;
        }
    } else {
        for (int f = 0; f < NFORM; f++) {
            float hz = expf(lerpf(v->vLogF[0][f], v->vLogF[1][f], mix)) * size;
            float bw = expf(lerpf(v->vLogBw[0][f], v->vLogBw[1][f], mix)) * bwScale;
            v->dispF[f] = hz;
            v->dispQ[f] = clampf(hz / bw, 0.7f, 90.0f);
            v->dispA[f] = powf(10.0f, lerpf(v->vDb[0][f], v->vDb[1][f], mix) * 0.05f);
        }
    }

    // ---- stereo, low-pass, drive, volume ----------------------------------
    float width = e->sm[DP_WIDTH];
    float thL = 0.25f * PI_F * (1.0f - width), thR = 0.25f * PI_F * (1.0f + width);
    float pl0 = cosf(thL), pr0 = sinf(thL), pl2 = cosf(thR), pr2 = sinf(thR);
    float sl[CTRL], srr[CTRL];
    for (int s = 0; s < n; s++) {
        sl[s] = bus[0][s] * pl0 + bus[1][s] * 0.7071f + bus[2][s] * pl2;
        srr[s] = bus[0][s] * pr0 + bus[1][s] * 0.7071f + bus[2][s] * pr2;
    }

    float fc = 30.0f * exp2f(S[DV_LPF] * 9.4f);
    float res = S[DV_RES];
    float q2 = 0.7f + res * res * 11.0f;
    for (int c = 0; c < 2; c++) {
        svf_set(&v->lp[c][0], fc, 0.6f, sr);
        svf_set(&v->lp[c][1], fc, q2, sr);
    }
    v->lpGain = 1.0f / (1.0f + res * res * 1.5f);
    float d = S[DV_DRIVE];
    v->drvG = 1.0f + d * d * 24.0f;
    v->drvComp = 1.0f / sqrtf(v->drvG);
    float vol1 = S[DV_VOL] * S[DV_VOL] * 2.0f;
    float pre = v->lpGain * v->drvG, comp = v->drvComp;
    for (int c = 0; c < 2; c++) {
        float *x = c ? srr : sl;
        Svf *f1 = &v->lp[c][0], *f2 = &v->lp[c][1];
        float vol = v->volPrev, volStep = (vol1 - v->volPrev) * invN;
        for (int s = 0; s < n; s++) {
            float v3 = x[s] - f1->ic2;
            float v1 = f1->a1 * f1->ic1 + f1->a2 * v3;
            float v2 = f1->ic2 + f1->a2 * f1->ic1 + f1->a3 * v3;
            f1->ic1 = 2.0f * v1 - f1->ic1;
            f1->ic2 = 2.0f * v2 - f1->ic2;
            v3 = v2 - f2->ic2;
            v1 = f2->a1 * f2->ic1 + f2->a2 * v3;
            v2 = f2->ic2 + f2->a2 * f2->ic1 + f2->a3 * v3;
            f2->ic1 = 2.0f * v1 - f2->ic1;
            f2->ic2 = 2.0f * v2 - f2->ic2;
            x[s] = tanhf(v2 * pre) * comp * vol;
            vol += volStep;
        }
    }
    v->volPrev = vol1;

    // ---- chorus -----------------------------------------------------------
    Chorus *ch = &v->ch;
    static const float CH_HZ[3] = {0.19f, 0.33f, 0.53f};
    static const float CH_BASE[3] = {0.011f, 0.013f, 0.017f};
    static const float CH_DEPTH[3] = {0.0035f, 0.0035f, 0.004f};
    float dNew[3], dStep[3], dCur[3];
    for (int k = 0; k < 3; k++) {
        ch->ph[k] += TWO_PI_F * CH_HZ[k] * dt;
        if (ch->ph[k] > TWO_PI_F) ch->ph[k] -= TWO_PI_F;
        dNew[k] = (CH_BASE[k] + CH_DEPTH[k] * sinf(ch->ph[k])) * sr;
        dCur[k] = ch->dPrev[k];
        dStep[k] = (dNew[k] - dCur[k]) * invN;
        ch->dPrev[k] = dNew[k];
    }
    float cm1 = S[DV_CHORUS];
    float cm = v->chMixPrev, cmStep = (cm1 - cm) * invN;
    v->chMixPrev = cm1;
    int mask = ch->mask;
    for (int s = 0; s < n; s++) {
        float l = sl[s], r = srr[s];
        ch->b[0][ch->w & mask] = l;
        ch->b[1][ch->w & mask] = r;
        float tap[3];
        for (int k = 0; k < 3; k++) {
            tap[k] = read_frac(ch->b[k == 1 ? 1 : 0], mask, ch->w, dCur[k]);
            dCur[k] += dStep[k];
        }
        // extra tap reads the right channel for width
        float tapR = read_frac(ch->b[1], mask, ch->w, (dCur[2] - dStep[2]) * 1.07f);
        float wetL = 0.62f * tap[0] + 0.38f * tapR;
        float wetR = 0.62f * tap[1] + 0.38f * tap[2];
        ch->w = (ch->w + 1) & mask;
        float dry = 1.0f - 0.35f * cm;
        outL[s] += l * dry + wetL * cm * 0.9f;
        outR[s] += r * dry + wetR * cm * 0.9f;
        cm += cmStep;
    }
}

// ---------------------------------------------------------------------------
// Reverb: 8-line feedback delay network with input diffusion

static void reverb_tick(Reverb *r, float decayParam, float sr)
{
    float rt60 = 2.0f * powf(20.0f, decayParam); // 2 .. 40 s
    float gsum = 0.0f;
    for (int i = 0; i < RV_N; i++) {
        r->g[i] = powf(10.0f, -3.0f * (r->len[i] / sr) / rt60);
        gsum += r->g[i] * r->g[i];
    }
    float g2 = gsum / (float)RV_N;
    r->outGain = 0.42f * sqrtf(1.0f - g2 > 1e-5f ? 1.0f - g2 : 1e-5f);
}

static void reverb_process(Reverb *r, const float *inL, const float *inR, float *outL, float *outR, int n)
{
    const int mask = r->mask;
    for (int s = 0; s < n; s++) {
        float x[2];
        x[0] = r->pre[0][r->preIdx];
        x[1] = r->pre[1][r->preIdx];
        r->pre[0][r->preIdx] = inL[s];
        r->pre[1][r->preIdx] = inR[s];
        if (++r->preIdx >= r->preLen) r->preIdx = 0;

        for (int c = 0; c < 2; c++) {
            float y = x[c];
            for (int a = 0; a < 4; a++) {
                float *b = r->ap[c][a];
                int i = r->apIdx[c][a];
                float d = b[i];
                float o = d - 0.6f * y;
                b[i] = y + 0.6f * o;
                if (++i >= r->apLen[c][a]) i = 0;
                r->apIdx[c][a] = i;
                y = o;
            }
            x[c] = y;
        }

        float d[RV_N];
        float sum = 0.0f;
        for (int i = 0; i < RV_N; i++) {
            float len = r->len[i];
            if (i < 4) {
                r->modPh[i] += r->modInc[i];
                if (r->modPh[i] > TWO_PI_F) r->modPh[i] -= TWO_PI_F;
                len += r->modDepth * sinf(r->modPh[i]);
            }
            float v = read_frac(r->buf[i], mask, r->w, len);
            r->lp[i] += (v - r->lp[i]) * r->damp;
            d[i] = r->lp[i];
            sum += d[i];
        }
        sum *= 2.0f / (float)RV_N;
        for (int i = 0; i < RV_N; i++) r->buf[i][r->w & mask] = (d[i] - sum) * r->g[i] + x[i & 1] * 0.5f;
        r->w = (r->w + 1) & mask;

        outL[s] = (d[0] - d[2] + d[4] - d[6]) * r->outGain;
        outR[s] = (d[1] - d[3] + d[5] - d[7]) * r->outGain;
    }
}

// ---------------------------------------------------------------------------
// Render

void drone_render(DroneEngine *e, float *left, float *right, int frames)
{
#if defined(__aarch64__)
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    __asm__ volatile("msr fpcr, %0" : : "r"(fpcr | (1ull << 24)));
#endif
    const float sr = (float)e->sr;
    const float dcR = 1.0f - TWO_PI_F * 12.0f / sr;
    const float limAtt = 1.0f - expf(-1.0f / (0.0008f * sr));
    const float limRel = 1.0f - expf(-1.0f / (0.25f * sr));

    int done = 0;
    while (done < frames) {
        int n = frames - done;
        if (n > CTRL) n = CTRL;
        float dt = (float)n / sr;

        lfo_tick(e, dt);
        params_tick(e, dt);

        float ml[CTRL], mr[CTRL], wl[CTRL], wr[CTRL];
        memset(ml, 0, sizeof(ml));
        memset(mr, 0, sizeof(mr));
        voice_render(e, &e->voice[0], 0, n, dt, ml, mr);
        voice_render(e, &e->voice[1], 1, n, dt, ml, mr);

        reverb_tick(&e->rev, e->sm[DP_REV_DECAY], sr);
        reverb_process(&e->rev, ml, mr, wl, wr, n);

        float rv = e->sm[DP_REVERB];
        float dryG = cosf(rv * 0.4f * PI_F), wetG = sinf(rv * 0.5f * PI_F) * 1.3f;

        // power fades in over ~1.5 s, out over ~2.5 s
        float pt = e->p[DP_POWER] > 0.5f ? 1.0f : 0.0f;
        if (e->power < pt) {
            e->power += dt / 1.5f;
            if (e->power > 1.0f) e->power = 1.0f;
        } else if (e->power > pt) {
            e->power -= dt / 2.5f;
            if (e->power < 0.0f) e->power = 0.0f;
        }
        float vol = e->sm[DP_VOLUME];
        float m1 = vol * vol * 1.5f * e->power * e->power;
        float m = e->masterPrev, mStep = (m1 - m) / (float)n;
        e->masterPrev = m1;

        float pk = e->peak;
        for (int s = 0; s < n; s++) {
            float x[2];
            x[0] = (ml[s] * dryG + wl[s] * wetG) * m;
            x[1] = (mr[s] * dryG + wr[s] * wetG) * m;
            m += mStep;
            for (int c = 0; c < 2; c++) {
                float y = x[c] - e->dcX[c] + dcR * e->dcY[c];
                e->dcX[c] = x[c];
                e->dcY[c] = y;
                x[c] = y;
            }
            float a = fabsf(x[0]) > fabsf(x[1]) ? fabsf(x[0]) : fabsf(x[1]);
            e->limEnv += (a - e->limEnv) * (a > e->limEnv ? limAtt : limRel);
            float g = e->limEnv > 0.85f ? 0.85f / e->limEnv : 1.0f;
            float l = clampf(x[0] * g, -0.98f, 0.98f), r = clampf(x[1] * g, -0.98f, 0.98f);
            left[done + s] = l;
            right[done + s] = r;
            float al = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
            if (al > pk) pk = al;
        }
        e->peak = pk;
        done += n;
    }
#if defined(__aarch64__)
    __asm__ volatile("msr fpcr, %0" : : "r"(fpcr));
#endif
}
