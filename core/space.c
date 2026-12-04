// SPDX-License-Identifier: MPL-2.0
// Ison's input reverb (ison_space.h): the input through a low cut and a pre-delay, two diffusers a side, then an
// eight-line feedback delay network (a Hadamard mix, a damping low-pass in every loop, each line's length moving
// slowly), and a tilt for COLOR at the end. The models change the room's size, its decay range, its diffusion and
// movement, and add their own stage: an octave (and fifth) shifter in the loop (SHIMMER), long allpasses before it
// (BLOOM), a swell on each new note (SWELL), the tail played backwards (REVERSE).
#include "ison_space.h"

#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NL 8
#define NAP 4
#define TWO_PI 6.28318530718f

typedef struct {
    float *b;
    uint32_t mask, w;
} Ring;

static float ring_read(const Ring *r, float delay) // delay in samples (>= 1), linear between two
{
    float pos = (float)r->w - delay;
    while (pos < 0.0f) pos += (float)(r->mask + 1u);
    uint32_t i = (uint32_t)pos;
    float f = pos - (float)i;
    float a = r->b[i & r->mask], b = r->b[(i + 1u) & r->mask];
    return a + (b - a) * f;
}
static float ring_tap(const Ring *r, uint32_t delay) { return r->b[(r->w - delay) & r->mask]; }
static void ring_push(Ring *r, float x)
{
    r->b[r->w & r->mask] = x;
    r->w++;
}

struct IsonSpace {
    float maxSr, sr;
    float p[SP_COUNT];
    int model;          // the model playing now (p[SP_MODEL] once the fade to it is done)
    float fade;         // the reverb's level while models change: 1 playing, down to 0, cleared, back up
    int fadeDir;
    float gIn, gDry, gWet;
    float hpL, hpR, hpIn[2];
    Ring pre[2];
    Ring ap[2][NAP];
    Ring bloom[2][NAP];
    Ring line[NL];
    float lp[NL], modPh[NL];
    Ring sh;
    float shD[2][2];    // two pitch shifters (an octave, a fifth), two heads each: their delays
    Ring rv[2];
    float rvPh;
    float envFast, envMid, swell;
    int below, refractory;
    float shLp1, shLp2, shHp, shHpIn;
    float tiltL, tiltR;
    float inPeak, wetPeak;
    float hold;         // 0..1: HOLD faded in
    float lim;          // the limiter's gain now
};

static const char *const MODEL_N[SPACE_NUM_MODELS] = {"ROOM", "HALL", "CHURCH", "PLATE", "SHIMMER", "SHIMMER 5TH",
                                                      "ETHEREAL", "BLOOM", "SWELL", "REVERSE"};
static const char *const PARAM_N[SPACE_NUM_MODELS] = {"SIZE", "SIZE", "SIZE", "LOW CUT", "SHIMMER", "SHIMMER",
                                                      "MOD RATE", "BLOOM", "SENSITIVITY", "LENGTH"};
// each model: its room's size, its tail's range (seconds, TIME 0 .. 1), diffusion, movement, an extra pre-delay (ms)
static const float SIZE_[SPACE_NUM_MODELS] = {0.35f, 0.85f, 1.45f, 0.6f, 1.0f, 1.0f, 1.1f, 1.0f, 0.9f, 0.8f};
static const float T_LO[SPACE_NUM_MODELS] = {0.3f, 1.0f, 3.0f, 0.8f, 3.0f, 3.0f, 5.0f, 4.0f, 1.0f, 0.5f};
static const float T_HI[SPACE_NUM_MODELS] = {2.5f, 8.0f, 16.0f, 8.0f, 20.0f, 20.0f, 18.0f, 14.0f, 6.0f, 4.0f};
static const float DIFF[SPACE_NUM_MODELS] = {0.62f, 0.7f, 0.72f, 0.78f, 0.7f, 0.7f, 0.75f, 0.7f, 0.7f, 0.65f};
static const float MOVE[SPACE_NUM_MODELS] = {0.4f, 0.7f, 0.8f, 0.6f, 1.0f, 1.0f, 2.2f, 1.2f, 0.8f, 0.7f};
static const float PRE_MS[SPACE_NUM_MODELS] = {0.0f, 8.0f, 35.0f, 0.0f, 10.0f, 10.0f, 15.0f, 0.0f, 0.0f, 0.0f};

// the shimmer's pattern over the lines: one both outputs hear (+,-,+,- would cancel in their taps)
static const float SH_SIGN[NL] = {1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f};
// how loud a held note comes back from each model at TIME 0 and TIME 1 (dB, measured), so that every model and TIME
// gives it back about 3 dB under the note: a long tail builds up, and without this a loud flute pushed the sum over
// full scale
static const float HELD_DB0[SPACE_NUM_MODELS] = {-3.5f, -0.9f, -1.5f, -2.3f, 3.5f, 3.7f, 2.8f, 2.1f, -2.0f, -5.6f};
static const float HELD_DB1[SPACE_NUM_MODELS] = {1.9f, 8.0f, 4.1f, 5.9f, 9.9f, 9.9f, 7.1f, 6.1f, 4.1f, -0.3f};
static const float LINE_MS[NL] = {31.3f, 37.9f, 41.3f, 47.1f, 53.9f, 61.7f, 67.3f, 79.1f};
static const float AP_MS[2][NAP] = {{4.77f, 3.59f, 12.73f, 9.31f}, {4.31f, 3.83f, 11.97f, 9.83f}};
static const float BLOOM_MS[2][NAP] = {{89.3f, 131.7f, 173.1f, 211.9f}, {97.1f, 127.3f, 181.9f, 205.3f}};
#define MAX_SCALE 2.1f   // the largest room: CHURCH at SIZE 1 (1.45 x 1.4), and room to move

const char *space_model_name(int m) { return m >= 0 && m < SPACE_NUM_MODELS ? MODEL_N[m] : "?"; }
const char *space_param_name(int m) { return m >= 0 && m < SPACE_NUM_MODELS ? PARAM_N[m] : "?"; }

void space_range(int id, float *lo, float *hi)
{
    *lo = 0.0f;
    *hi = id == SP_MODEL ? (float)(SPACE_NUM_MODELS - 1) : 1.0f;
}
int space_stepped(int id) { return id == SP_ON || id == SP_MODEL || id == SP_HOLD; }

void space_defaults(float *v)
{
    for (int i = 0; i < SP_COUNT; i++) v[i] = 0.5f;
    v[SP_ON] = 1.0f;
    v[SP_MODEL] = (float)SPACE_HALL;
    v[SP_PREDELAY] = 0.08f;
    v[SP_MOD] = 0.35f;
    v[SP_MIX] = 0.4f;
    v[SP_HOLD] = 0.0f;
}

float space_time_seconds(int m, float t)
{
    if (m < 0 || m >= SPACE_NUM_MODELS) m = SPACE_HALL;
    return T_LO[m] * powf(T_HI[m] / T_LO[m], t);
}
float space_predelay_ms(int m, float p)
{
    if (m == SPACE_SWELL) return 50.0f * powf(60.0f, p); // the swell's rise: 50 ms .. 3 s
    return 500.0f * p * p;
}

static uint32_t pow2_above(float n)
{
    uint32_t s = 1;
    while ((float)s < n + 4.0f) s <<= 1;
    return s;
}

static int ring_alloc(Ring *r, float samples)
{
    uint32_t n = pow2_above(samples);
    r->b = (float *)calloc(n, sizeof(float));
    r->mask = n - 1u;
    r->w = 0;
    return r->b != 0;
}

void space_clear(IsonSpace *s)
{
    Ring *all[] = {&s->pre[0], &s->pre[1], &s->sh, &s->rv[0], &s->rv[1]};
    for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++) memset(all[i]->b, 0, (all[i]->mask + 1u) * sizeof(float));
    for (int c = 0; c < 2; c++)
        for (int k = 0; k < NAP; k++) {
            memset(s->ap[c][k].b, 0, (s->ap[c][k].mask + 1u) * sizeof(float));
            memset(s->bloom[c][k].b, 0, (s->bloom[c][k].mask + 1u) * sizeof(float));
        }
    for (int i = 0; i < NL; i++) {
        memset(s->line[i].b, 0, (s->line[i].mask + 1u) * sizeof(float));
        s->lp[i] = 0.0f;
    }
    s->hpL = s->hpR = s->hpIn[0] = s->hpIn[1] = 0.0f;
    s->tiltL = s->tiltR = 0.0f;
    s->shLp1 = s->shLp2 = s->shHp = s->shHpIn = 0.0f;
}

void space_set_rate(IsonSpace *s, float rate)
{
    s->sr = rate > s->maxSr ? s->maxSr : rate;
    space_clear(s);
}

IsonSpace *space_create(float maxRate, float rate)
{
    IsonSpace *s = (IsonSpace *)calloc(1, sizeof(IsonSpace));
    if (!s) return 0;
    if (rate > maxRate) maxRate = rate;
    s->maxSr = maxRate;
    s->sr = rate;
    float ms = maxRate / 1000.0f;
    int ok = 1;
    for (int c = 0; c < 2; c++) {
        ok &= ring_alloc(&s->pre[c], 560.0f * ms);
        ok &= ring_alloc(&s->rv[c], 4100.0f * ms);
        for (int k = 0; k < NAP; k++) {
            ok &= ring_alloc(&s->ap[c][k], AP_MS[c][k] * sqrtf(MAX_SCALE) * ms);
            ok &= ring_alloc(&s->bloom[c][k], BLOOM_MS[c][k] * 1.5f * ms);
        }
    }
    for (int i = 0; i < NL; i++) {
        ok &= ring_alloc(&s->line[i], (LINE_MS[i] * MAX_SCALE + 8.0f) * ms);
        s->modPh[i] = (float)i / NL;
    }
    ok &= ring_alloc(&s->sh, 260.0f * ms);
    if (!ok) {
        space_destroy(s);
        return 0;
    }
    space_defaults(s->p);
    s->model = (int)s->p[SP_MODEL];
    s->fade = 1.0f;
    s->lim = 1.0f;
    for (int k = 0; k < 2; k++) {
        s->shD[k][0] = 0.0f;
        s->shD[k][1] = 0.5f;
    }
    return s;
}

void space_destroy(IsonSpace *s)
{
    if (!s) return;
    for (int c = 0; c < 2; c++) {
        free(s->pre[c].b);
        free(s->rv[c].b);
        for (int k = 0; k < NAP; k++) {
            free(s->ap[c][k].b);
            free(s->bloom[c][k].b);
        }
    }
    for (int i = 0; i < NL; i++) free(s->line[i].b);
    free(s->sh.b);
    free(s);
}

void space_set(IsonSpace *s, int id, float v)
{
    if (id < 0 || id >= SP_COUNT) return;
    float lo, hi;
    space_range(id, &lo, &hi);
    v = v < lo ? lo : v > hi ? hi : v;
    if (space_stepped(id)) v = floorf(v + 0.5f);
    s->p[id] = v;
}
float space_get(const IsonSpace *s, int id) { return id >= 0 && id < SP_COUNT ? s->p[id] : 0.0f; }
float space_input_peak(IsonSpace *s)
{
    float p = s->inPeak;
    s->inPeak = 0.0f;
    return p;
}
float space_wet_peak(IsonSpace *s)
{
    float p = s->wetPeak;
    s->wetPeak = 0.0f;
    return p;
}

static float allpass(Ring *r, float x, uint32_t d, float g)
{
    float y = ring_tap(r, d);
    float v = x + g * y;
    ring_push(r, v);
    return y - g * v;
}


void space_process(IsonSpace *s, const float *inL, const float *inR, float *outL, float *outR, int n)
{
    if (!inR) inR = inL;
    const float sr = s->sr, ms = sr / 1000.0f;
    // the model: a change fades the reverb out, empties it, and fades the new one in (no click, no old tail in a new room)
    int want = (int)s->p[SP_MODEL];
    if (want != s->model && s->fadeDir == 0) s->fadeDir = -1;
    const int m = s->model;
    const float param = s->p[SP_PARAM];
    float scale = SIZE_[m];
    if (m <= SPACE_CHURCH) scale *= 0.6f + 0.8f * param; // ROOM, HALL, CHURCH: SIZE
    const float rt = space_time_seconds(m, s->p[SP_TIME]);
    // SHIMMER: the share of each pass round the room that goes up an octave, so that at 100 the tail climbs about
    // several octaves over its length (TIME): a pass lasts the lines' mean length
    const float passT = 52.0f * scale / 1000.0f;
    const float shAmt = (m == SPACE_SHIMMER || m == SPACE_SHIMMER5) ? sqrtf(fminf(0.5f, param * 8.0f * passT / rt)) : 0.0f;
    const float diff = DIFF[m];
    // the lines, their feedback (RT60) and their damping (COLOR: 1.5 .. 24 kHz)
    float len[NL], g[NL];
    for (int i = 0; i < NL; i++) {
        len[i] = LINE_MS[i] * scale * ms;
        g[i] = powf(10.0f, -3.0f * (len[i] / sr) / rt);
    }
    const float color = s->p[SP_COLOR];
    const float dampHz = 1500.0f * powf(2.0f, color * 4.0f) * ((m == SPACE_SHIMMER || m == SPACE_SHIMMER5) ? 1.0f + param : 1.0f);
    float damp = 1.0f - expf(-TWO_PI * dampHz / sr);
    // movement: depth up to 2.5 ms (ETHEREAL twice that); rate 0.2 .. 1.2 Hz (ETHEREAL: its MOD RATE, 0.1 .. 7 Hz)
    const float depth = s->p[SP_MOD] * 2.5f * ms * (m == SPACE_ETHEREAL ? 2.0f : 1.0f) * MOVE[m] / 1.0f;
    const float rate = m == SPACE_ETHEREAL ? 0.1f * powf(70.0f, param) : 0.2f + 1.0f * s->p[SP_MOD];
    // low cut: 80 Hz (PLATE: its LOW CUT, 20 .. 1000 Hz)
    const float hpHz = m == SPACE_PLATE ? 20.0f * powf(50.0f, param) : 80.0f;
    const float hpA = expf(-TWO_PI * hpHz / sr);
    const uint32_t preD = (uint32_t)((PRE_MS[m] + (m == SPACE_SWELL ? 0.0f : space_predelay_ms(m, s->p[SP_PREDELAY]))) * ms) + 1u;
    uint32_t apD[2][NAP], blD[2][NAP];
    for (int c = 0; c < 2; c++)
        for (int k = 0; k < NAP; k++) {
            apD[c][k] = (uint32_t)(AP_MS[c][k] * sqrtf(scale) * ms) + 1u;
            blD[c][k] = (uint32_t)(BLOOM_MS[c][k] * (0.5f + param) * ms) + 1u;
        }
    const float bloomG = 0.45f + 0.35f * param;
    // shimmer: how much of the tail comes back an octave (and a fifth) up
    const float shLpA = 1.0f - expf(-TWO_PI * 0.2f * sr / sr);   // (a fifth of the rate: an octave up stays under half of it)
    const float shHpA = expf(-TWO_PI * 180.0f / sr);
    const float shW = 120.0f * ms;
    // tilt (COLOR) on the reverb: -10 .. +10 dB around 900 Hz
    const float tilt = (color - 0.5f) * 2.0f;
    const float gHi = powf(10.0f, tilt * 0.5f), gLo = powf(10.0f, -tilt * 0.5f);
    const float tiltA = 1.0f - expf(-TWO_PI * 900.0f / sr);
    // swell: a note after a silence, or a new attack inside a phrase, fades in from nothing over PRE-DELAY's time.
    // SENSITIVITY: the level a note must reach (-30 dB .. -66 dB), and how far an attack must rise above the dip just
    // before it (x3 .. x1.6: a tongued note's dip)
    const float swellStep = 1.0f / (space_predelay_ms(m, s->p[SP_PREDELAY]) * ms);
    const float thr = powf(10.0f, (-30.0f - 36.0f * param) / 20.0f), thrLow = thr * 0.5f;
    const float attackK = 3.0f - 1.4f * param;
    const float fastA = 1.0f - expf(-1.0f / (0.002f * sr)), fastR = 1.0f - expf(-1.0f / (0.03f * sr));
    const float midA = 1.0f - expf(-1.0f / (0.1f * sr)); // the dip: the lowest of the last ~100 ms
    const int refractory = (int)(0.15f * sr);
    // reverse: windows of LENGTH (0.25 .. 2 s)
    const float rvW = (0.25f + 1.75f * param) * sr;
    // gains, smoothed: GAIN (0.5 = 0 dB, 1 = +12 dB), MIX (0.5: both whole), the reverb on or off, HOLD
    const float on = s->p[SP_ON] > 0.5f ? 1.0f : 0.0f;
    const float gainT = 4.0f * s->p[SP_GAIN] * s->p[SP_GAIN];
    const float mix = s->p[SP_MIX];
    const float dryT = on ? fminf(1.0f, 2.0f * (1.0f - mix)) : 1.0f;
    const float heldDb = HELD_DB0[m] + (HELD_DB1[m] - HELD_DB0[m]) * s->p[SP_TIME];
    const float wetT = fminf(1.0f, 2.0f * mix) * 0.55f * powf(10.0f, (-3.0f - heldDb) / 20.0f);
    const float holdT = s->p[SP_HOLD] > 0.5f ? 1.0f : 0.0f;
    const float sm = 1.0f - expf(-1.0f / (0.02f * sr));
    const float modStep = rate / sr;
    float inPeak = s->inPeak, wetPeak = s->wetPeak;
    // the sum's limiter: it turns the level down at once where a peak would pass 0.9 and lets it back in 150 ms,
    // a gain that moves, never a bent waveform (a bent one makes overtones: they rang like a shimmer)
    const float limRel = 1.0f - expf(-1.0f / (0.15f * sr));

    for (int t = 0; t < n; t++) {
        s->gIn += (gainT - s->gIn) * sm;
        s->gDry += (dryT - s->gDry) * sm;
        s->gWet += (wetT - s->gWet) * sm; // (off, the tail rings out: no input reaches it)
        s->hold += (holdT - s->hold) * sm;
        float xl = inL ? inL[t] * s->gIn : 0.0f, xr = inR ? inR[t] * s->gIn : 0.0f;
        // SWELL: a new note starts its swell from silence
        if (m == SPACE_SWELL) {
            float a = 0.5f * (fabsf(xl) + fabsf(xr));
            s->envFast += (a - s->envFast) * (a > s->envFast ? fastA : fastR);
            if (s->envFast < s->envMid) s->envMid = s->envFast; // (envMid: the dip, rising back slowly)
            else s->envMid += (s->envFast - s->envMid) * midA;
            if (s->refractory > 0) s->refractory--;
            if (s->envFast < thrLow) s->below = 1;
            int fresh = s->below && s->envFast > thr;                                      // after a silence
            int attack = s->refractory == 0 && s->envFast > thr && s->envFast > s->envMid * attackK; // tongued
            if (fresh || attack) {
                s->swell = 0.0f;
                s->below = 0;
                s->refractory = refractory;
            }
            if (s->below) s->swell = 0.0f; // (silent: held at nothing, so a note's first moment does not slip through)
            else if (s->swell < 1.0f) s->swell = fminf(1.0f, s->swell + swellStep);
            float sg = sinf(1.5707963f * s->swell); // heard from the start, full at the swell time (a square curve stayed silent for half of it)
            xl *= sg;
            xr *= sg;
        }
        float a = fmaxf(fabsf(xl), fabsf(xr));
        if (a > inPeak) inPeak = a;
        // into the reverb: nothing while HOLD holds the tail, nor while the reverb is off (its tail rings out)
        float feed = on * (1.0f - s->hold);
        // low cut (one-pole high-pass), pre-delay
        s->hpL = hpA * (s->hpL + xl - s->hpIn[0]);
        s->hpIn[0] = xl;
        s->hpR = hpA * (s->hpR + xr - s->hpIn[1]);
        s->hpIn[1] = xr;
        ring_push(&s->pre[0], s->hpL * feed);
        ring_push(&s->pre[1], s->hpR * feed);
        float v[2] = {ring_tap(&s->pre[0], preD), ring_tap(&s->pre[1], preD)};
        for (int c = 0; c < 2; c++) {
            for (int k = 0; k < NAP; k++) v[c] = allpass(&s->ap[c][k], v[c], apD[c][k], diff);
            if (m == SPACE_BLOOM)
                for (int k = 0; k < NAP; k++) v[c] = allpass(&s->bloom[c][k], v[c], blD[c][k], bloomG);
        }
        // the network: each line read where it moves to, damped, mixed (Hadamard), fed back
        float o[NL], f[NL];
        const float holdG = s->hold;
        for (int i = 0; i < NL; i++) {
            s->modPh[i] += modStep * (0.7f + 0.09f * (float)i);
            if (s->modPh[i] >= 1.0f) s->modPh[i] -= 1.0f;
            float d = len[i] + depth * (1.0f + sinf(TWO_PI * s->modPh[i])) + 2.0f;
            o[i] = ring_read(&s->line[i], d);
            float dmp = damp + (1.0f - damp) * holdG;
            s->lp[i] += (o[i] - s->lp[i]) * dmp;
            float gi = g[i] + (0.99995f - g[i]) * holdG;
            f[i] = s->lp[i] * gi;
        }
        for (int h = 1; h < NL; h <<= 1)
            for (int i = 0; i < NL; i += h << 1)
                for (int j = i; j < i + h; j++) {
                    float x = f[j], y = f[j + h];
                    f[j] = x + y;
                    f[j + h] = x - y;
                }
        // SHIMMER: on each pass round the room a share of the tail goes up an octave (and a fifth): the feedback is
        // split, sqrt(1 - a^2) of it as it was and a of it shifted, so every pass keeps its energy (times the room's
        // own decay) and the tail keeps its length; it rises, it never runs away. Low-passed before the shifter (an
        // octave up of what lies above a quarter of the rate would fold back down), high-passed after.
        const float norm = 0.35355339f; // 1 / sqrt(8)
        float fb[NL];
        for (int i = 0; i < NL; i++) fb[i] = f[i] * norm;
        const float sa = shAmt * (1.0f - holdG); // (HOLD keeps the tail as it is: no more octaves)
        float S = 0.0f;
        if (shAmt > 0.0f) {
            float mono = 0.0f;
            for (int i = 0; i < NL; i++) mono += SH_SIGN[i] * fb[i];
            mono *= 0.35355339f;
            s->shLp1 += (mono - s->shLp1) * shLpA;
            s->shLp2 += (s->shLp1 - s->shLp2) * shLpA;
            ring_push(&s->sh, s->shLp2);
            int nsh = m == SPACE_SHIMMER5 ? 2 : 1;
            for (int k = 0; k < nsh; k++) {
                float ratio = k == 0 ? 2.0f : 1.4983f;
                for (int h = 0; h < 2; h++) {
                    float *d = &s->shD[k][h];
                    *d -= (ratio - 1.0f) / shW;
                    if (*d < 0.0f) *d += 1.0f;
                    S += ring_read(&s->sh, 2.0f + *d * shW) * sinf(3.14159265f * *d); // (two heads, sin and cos: their powers add to one)
                }
            }
            if (nsh == 2) S *= 0.7071f;
            s->shHp = shHpA * (s->shHp + S - s->shHpIn);
            s->shHpIn = S;
            S = s->shHp;
        }
        const float keep = sqrtf(1.0f - sa * sa);
        for (int i = 0; i < NL; i++) {
            float inj = (i < NL / 2 ? v[0] : v[1]) * ((i & 1) ? -0.5f : 0.5f);
            ring_push(&s->line[i], fb[i] * keep + sa * SH_SIGN[i] * S + inj);
        }
        float wl = o[0] - o[2] + o[4] - o[6] + 0.5f * (o[1] + o[7]);
        float wr = o[1] - o[3] + o[5] - o[7] + 0.5f * (o[2] + o[6]);
        // REVERSE: the tail recorded and played back backwards, in overlapping windows
        if (m == SPACE_REVERSE) {
            ring_push(&s->rv[0], wl);
            ring_push(&s->rv[1], wr);
            s->rvPh += 1.0f / rvW;
            if (s->rvPh >= 1.0f) s->rvPh -= 1.0f;
            float rl = 0.0f, rr = 0.0f;
            for (int h = 0; h < 2; h++) {
                float ph = s->rvPh + 0.5f * (float)h;
                if (ph >= 1.0f) ph -= 1.0f;
                float d = 2.0f + 2.0f * ph * rvW, w = sinf(3.14159265f * ph);
                rl += ring_read(&s->rv[0], d) * w;
                rr += ring_read(&s->rv[1], d) * w;
            }
            wl = rl * 0.8f;
            wr = rr * 0.8f;
        }
        // COLOR: a tilt around 900 Hz
        s->tiltL += (wl - s->tiltL) * tiltA;
        s->tiltR += (wr - s->tiltR) * tiltA;
        wl = s->tiltL * gLo + (wl - s->tiltL) * gHi;
        wr = s->tiltR * gLo + (wr - s->tiltR) * gHi;
        // the model's fade (a change of model)
        if (s->fadeDir) {
            s->fade += (float)s->fadeDir * (1.0f / (0.03f * sr));
            if (s->fade <= 0.0f) {
                s->fade = 0.0f;
                s->model = (int)s->p[SP_MODEL];
                space_clear(s);
                s->fadeDir = 1;
                // (the rest of this block in the old model's settings, silent: the next block has the new one's)
            } else if (s->fade >= 1.0f) {
                s->fade = 1.0f;
                s->fadeDir = 0;
            }
        }
        float wg = s->gWet * s->fade;
        wl *= wg;
        wr *= wg;
        float aw = fmaxf(fabsf(wl), fabsf(wr));
        if (aw > wetPeak) wetPeak = aw;
        float yl = outL[t] + xl * s->gDry + wl, yr = outR[t] + xr * s->gDry + wr;
        float pk = fmaxf(fabsf(yl), fabsf(yr)), want = pk > 0.9f ? 0.9f / pk : 1.0f;
        if (want < s->lim) s->lim = want;
        else s->lim += (want - s->lim) * limRel;
        yl *= s->lim;
        yr *= s->lim;
        outL[t] = yl > 1.0f ? 1.0f : yl < -1.0f ? -1.0f : yl;
        outR[t] = yr > 1.0f ? 1.0f : yr < -1.0f ? -1.0f : yr;
    }
    s->inPeak = inPeak;
    s->wetPeak = wetPeak;
}

// ---- the input between two audio threads ----------------------------------------------------------------------------
struct SpaceRing {
    float *b;          // interleaved stereo
    uint32_t mask;     // frames - 1
    _Atomic uint32_t w, r;
    _Atomic uint32_t chunk;    // the largest block the writer has written: the reader keeps at least that in hand
    _Atomic uint32_t dropouts; // the reader found too little (it then waits until enough is in again)
    _Atomic uint32_t skips;    // the reader jumped ahead (too much was waiting)
    int filling;               // (the reader's own) after a dropout: silence until enough is in again
};

SpaceRing *space_ring_create(int frames)
{
    SpaceRing *r = (SpaceRing *)calloc(1, sizeof(SpaceRing));
    if (!r) return 0;
    uint32_t n = pow2_above((float)frames);
    r->b = (float *)calloc(2u * n, sizeof(float));
    if (!r->b) {
        free(r);
        return 0;
    }
    r->mask = n - 1u;
    atomic_init(&r->w, 0u);
    atomic_init(&r->r, 0u);
    atomic_init(&r->chunk, 0u);
    atomic_init(&r->dropouts, 0u);
    atomic_init(&r->skips, 0u);
    r->filling = 1;
    return r;
}

void space_ring_destroy(SpaceRing *r)
{
    if (!r) return;
    free(r->b);
    free(r);
}

void space_ring_write(SpaceRing *r, const float *l, const float *rt, int n)
{
    uint32_t w = atomic_load_explicit(&r->w, memory_order_relaxed);
    if ((uint32_t)n > atomic_load_explicit(&r->chunk, memory_order_relaxed))
        atomic_store_explicit(&r->chunk, (uint32_t)n, memory_order_relaxed);
    for (int i = 0; i < n; i++, w++) {
        r->b[2u * (w & r->mask)] = l[i];
        r->b[2u * (w & r->mask) + 1u] = rt ? rt[i] : l[i];
    }
    atomic_store_explicit(&r->w, w, memory_order_release);
}

int space_ring_read(SpaceRing *r, float *l, float *rt, int n, int lag)
{
    uint32_t w = atomic_load_explicit(&r->w, memory_order_acquire);
    uint32_t rd = atomic_load_explicit(&r->r, memory_order_relaxed);
    // what to keep in hand: the writer's largest block and this read, a little more; never less than asked
    uint32_t chunk = atomic_load_explicit(&r->chunk, memory_order_relaxed);
    uint32_t hand = chunk + (uint32_t)n + 64u;
    if ((uint32_t)lag > hand) hand = (uint32_t)lag;
    if (hand > r->mask / 2u) hand = r->mask / 2u;
    uint32_t have = w - rd;
    if (have > r->mask) { // (the writer went round: start again from what is newest)
        rd = w - hand;
        have = hand;
    }
    if (r->filling) {     // after a start or a dropout: silence until enough is in hand, then play on from there
        if (have < hand) {
            for (int i = 0; i < n; i++) l[i] = rt[i] = 0.0f;
            return 0;
        }
        r->filling = 0;
    }
    if (have < (uint32_t)n) { // too little: a dropout (silence, and wait until enough is in again)
        atomic_fetch_add_explicit(&r->dropouts, 1u, memory_order_relaxed);
        r->filling = 1;
        for (int i = 0; i < n; i++) l[i] = rt[i] = 0.0f;
        return 0;
    }
    if (have > hand + chunk + (uint32_t)n) { // far behind (a clock running faster): jump to keep the delay short
        atomic_fetch_add_explicit(&r->skips, 1u, memory_order_relaxed);
        rd = w - hand;
    }
    for (int i = 0; i < n; i++) {
        uint32_t k = 2u * ((rd + (uint32_t)i) & r->mask);
        l[i] = r->b[k];
        rt[i] = r->b[k + 1u];
    }
    atomic_store_explicit(&r->r, rd + (uint32_t)n, memory_order_release);
    return n;
}

void space_ring_stats(SpaceRing *r, unsigned *dropouts, unsigned *skips, unsigned *chunk)
{
    *dropouts = atomic_load_explicit(&r->dropouts, memory_order_relaxed);
    *skips = atomic_load_explicit(&r->skips, memory_order_relaxed);
    *chunk = atomic_load_explicit(&r->chunk, memory_order_relaxed);
}
