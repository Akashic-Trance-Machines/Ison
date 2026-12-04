// The input reverb (core/space.c): every model's tail lasts about as long as TIME says, nothing runs away (HOLD, the
// shimmers at full), the output stays finite and under full scale, and what it costs.
// Build: clang -O2 -Icore/include tools/input_reverb_test.c core/space.c -o input_reverb_test
#include "ison_space.h"

#include <math.h>
#include <stdio.h>
#include <time.h>

#define SR 48000
static float il[SR], ir[SR], ol[SR], orr[SR];
static int fails;

// a model chosen fades the old one out and the new one in (30 ms): give it that time
static void settle(IsonSpace *s)
{
    for (int i = 0; i < SR / 10; i++) il[i] = ir[i] = ol[i] = orr[i] = 0.0f;
    space_process(s, il, ir, ol, orr, SR / 10);
}

// the tail of a short burst: how long until it is 60 dB under its loudest (from a 100 ms look every 50 ms)
static float shimmer;
static int shift;
static float rt60(int model, float time)
{
    IsonSpace *s = space_create(SR, SR);
    space_set(s, SP_MODEL, model);
    space_set(s, SP_TIME, time);
    space_set(s, SP_MIX, 1.0f);
    space_set(s, SP_PREDELAY, 0.0f);
    space_set(s, SP_MOD, 0.2f);
    space_set(s, SP_PARAM, model == SPACE_SHIMMER || model == SPACE_SHIMMER5 ? shimmer : 0.5f);
    space_set(s, SP_SHIFT, shift);
    settle(s);
    double peak = 0, t60 = -1;
    for (int sec = 0; sec < 30 && t60 < 0; sec++) {
        for (int i = 0; i < SR; i++) {
            il[i] = ir[i] = (sec == 0 && i < SR / 50) ? 0.5f * sinf(i * 0.13f) : 0.0f;
            ol[i] = orr[i] = 0.0f;
        }
        space_process(s, il, ir, ol, orr, SR);
        for (int w = 0; w + SR / 10 <= SR; w += SR / 20) {
            double e = 0;
            for (int i = w; i < w + SR / 10; i++) e += ol[i] * ol[i] + orr[i] * orr[i];
            e = sqrt(e / (SR / 5));
            if (e > peak) peak = e;
            else if (peak > 0 && e < peak * 0.001 && t60 < 0) t60 = sec + (double)w / SR;
        }
    }
    space_destroy(s);
    return (float)t60;
}

int main(void)
{
    printf("tails: TIME 0.5 -> seconds to -60 dB (the model's own range in brackets)\n");
    for (int m = 0; m < SPACE_NUM_MODELS; m++) {
        if (m == SPACE_SWELL || m == SPACE_REVERSE) continue; // (a swell and a reversed tail have no plain decay)
        float want = space_time_seconds(m, 0.5f), got = rt60(m, 0.5f);
        int ok = got > want * 0.4f && got < want * 2.2f;
        printf("  %-12s want ~%5.1f s, got %5.1f s  %s\n", space_model_name(m), want, got, ok ? "ok" : "FAIL");
        fails += !ok;
    }
    printf("the shimmers at SHIMMER 100: the tail keeps its length\n");
    shimmer = 1.0f;
    for (int m = SPACE_SHIMMER; m <= SPACE_SHIMMER5; m++)
        for (shift = 0; shift < SPACE_NUM_SHIFTS; shift++) {
            float want = space_time_seconds(m, 0.5f), got = rt60(m, 0.5f);
            int ok = got > want * 0.6f && got < want * 3.0f;
            printf("  %-12s %-9s want ~%5.1f s, got %5.1f s  %s\n", space_model_name(m), space_shift_name(shift), want, got,
                   ok ? "ok" : "FAIL");
            fails += !ok;
        }
    shift = 0;
    printf("nothing runs away: 20 s of noise at full TIME, MOD, PARAM, then HOLD for 20 s\n");
    unsigned rng = 1;
    for (int run = 0; run < SPACE_NUM_MODELS + 4; run++) {
        // every model, then the shimmers' other modes (RISE: the one that feeds back)
        int m = run < SPACE_NUM_MODELS ? run : SPACE_SHIMMER + ((run - SPACE_NUM_MODELS) & 1);
        int sh = run < SPACE_NUM_MODELS ? 0 : run < SPACE_NUM_MODELS + 2 ? SPACE_SHIFT_RISE : SPACE_SHIFT_UPDOWN;
        IsonSpace *s = space_create(192000, SR);
        space_set(s, SP_MODEL, m);
        space_set(s, SP_SHIFT, sh);
        space_set(s, SP_TIME, 1);
        space_set(s, SP_MOD, 1);
        space_set(s, SP_PARAM, 1);
        space_set(s, SP_MIX, 1);
        space_set(s, SP_GAIN, 0.5f);
        settle(s);
        float top = 0, last = 0;
        int bad = 0;
        clock_t t0 = clock();
        for (int sec = 0; sec < 40; sec++) {
            if (sec == 20) space_set(s, SP_HOLD, 1);
            for (int i = 0; i < SR; i++) {
                rng = rng * 1664525u + 1013904223u;
                il[i] = ir[i] = sec < 20 ? ((float)(rng >> 9) / 8388608.0f - 1.0f) * 0.3f : 0.0f;
                ol[i] = orr[i] = 0.0f;
            }
            space_process(s, il, ir, ol, orr, SR);
            float e = 0;
            for (int i = 0; i < SR; i++) {
                if (!isfinite(ol[i]) || !isfinite(orr[i])) bad = 1;
                if (fabsf(ol[i]) > top) top = fabsf(ol[i]);
                e += ol[i] * ol[i];
            }
            if (sec == 39) last = sqrtf(e / SR);
        }
        double cpu = (double)(clock() - t0) / CLOCKS_PER_SEC / 40.0 * 100.0;
        int ok = !bad && top <= 0.901f && last > 1e-3f;   // under the limiter's 0.9, still ringing in HOLD
        printf("  %-12s %-9s peak %.2f, HOLD after 20 s %5.1f dB, %4.1f%% of one core  %s\n", space_model_name(m),
               space_has_shift(m) ? space_shift_name(sh) : "", top,
               20 * log10f(last + 1e-9f), cpu, ok ? "ok" : "FAIL");
        fails += !ok;
        space_destroy(s);
    }
    printf("swell: a note that starts rises over PRE-DELAY's time\n");
    {
        IsonSpace *s = space_create(SR, SR);
        space_set(s, SP_MODEL, SPACE_SWELL);
        space_set(s, SP_MIX, 0.0f);   // only the input
        space_set(s, SP_PREDELAY, 0.6f); // ~580 ms
        settle(s);
        for (int i = 0; i < SR; i++) { il[i] = ir[i] = i > SR / 2 ? 0.3f * sinf(i * 0.05f) : 0.0f; ol[i] = orr[i] = 0; }
        space_process(s, il, ir, ol, orr, SR);
        float early = 0, late = 0;
        for (int i = SR / 2; i < SR / 2 + SR / 20; i++) early = fmaxf(early, fabsf(ol[i]));
        for (int i = SR - SR / 20; i < SR; i++) late = fmaxf(late, fabsf(ol[i]));
        int ok = early < late * 0.3f && late > 0.2f;
        printf("  first 50 ms at %.2f, after 0.5 s at %.2f  %s\n", early, late, ok ? "ok" : "FAIL");
        fails += !ok;
        space_destroy(s);
    }
    printf("swell again: a second note after a gap, and a tongued note (a 40 ms dip) at SENSITIVITY 100\n");
    for (int k = 0; k < 2; k++) {
        IsonSpace *s = space_create(SR, SR);
        space_set(s, SP_MODEL, SPACE_SWELL);
        space_set(s, SP_MIX, 0.0f);
        space_set(s, SP_PREDELAY, 0.6f);
        space_set(s, SP_PARAM, 1.0f);
        settle(s);
        // 1 s note, then (k 0) 300 ms of silence or (k 1) a 40 ms dip to a tenth, then the next note
        int gap = k == 0 ? SR * 3 / 10 : SR / 25;
        for (int i = 0; i < SR; i++) { il[i] = ir[i] = 0.2f * sinf(i * 0.05f); ol[i] = orr[i] = 0; }
        space_process(s, il, ir, ol, orr, SR);
        for (int i = 0; i < gap; i++) { il[i] = ir[i] = k == 0 ? 0.0f : 0.02f * sinf(i * 0.07f); ol[i] = orr[i] = 0; }
        space_process(s, il, ir, ol, orr, gap);
        for (int i = 0; i < SR; i++) { il[i] = ir[i] = 0.2f * sinf(i * 0.07f); ol[i] = orr[i] = 0; }
        space_process(s, il, ir, ol, orr, SR);
        float early = 0, late = 0;
        for (int i = SR / 100; i < SR / 20; i++) early = fmaxf(early, fabsf(ol[i]));
        for (int i = SR - SR / 20; i < SR; i++) late = fmaxf(late, fabsf(ol[i]));
        int ok = early < late * 0.3f && late > 0.15f;
        printf("  %s: its first 50 ms at %.2f, later %.2f  %s\n", k == 0 ? "after a gap " : "tongued     ", early, late,
               ok ? "ok" : "FAIL");
        fails += !ok;
        space_destroy(s);
    }
    printf("swell: vibrato (6 Hz, 30%% deep) inside a held note does not start the swell again\n");
    {
        IsonSpace *s = space_create(SR, SR);
        space_set(s, SP_MODEL, SPACE_SWELL);
        space_set(s, SP_MIX, 0.0f);
        space_set(s, SP_PREDELAY, 0.3f);
        space_set(s, SP_PARAM, 1.0f);
        settle(s);
        float lo = 1;
        for (int sec = 0; sec < 3; sec++) {
            for (int i = 0; i < SR; i++) {
                float t = (float)(sec * SR + i) / SR;
                il[i] = ir[i] = 0.2f * (1.0f + 0.3f * sinf(6.2831853f * 6.0f * t)) * sinf(6.2831853f * 440.0f * t);
                ol[i] = orr[i] = 0;
            }
            space_process(s, il, ir, ol, orr, SR);
            if (sec == 2)
                for (int w = 0; w < SR; w += SR / 50) {
                    float mx = 0, mi = 0;
                    for (int i = w; i < w + SR / 50; i++) { mx = fmaxf(mx, fabsf(ol[i])); mi = fmaxf(mi, fabsf(il[i])); }
                    if (mx / (mi + 1e-9f) < lo) lo = mx / (mi + 1e-9f);
                }
        }
        int ok = lo > 0.9f;
        printf("  the swell's lowest in the third second: %.2f of the input  %s\n", lo, ok ? "ok" : "FAIL");
        fails += !ok;
        space_destroy(s);
    }
    printf("shimmer: a 440 Hz note at SHIMMER 100, its tail 1 to 4 s later: each pitch against 440 Hz (+-1.5 %%)\n");
    {
        // what each model and mode must make (dB against 440 Hz): > lo, or < hi when it must not be there
        static const struct { int model, shift; double hz, lo, hi; const char *what; } W[] = {
            {SPACE_HALL, 0, 880, -999, -20, "no octave"},
            {SPACE_SHIMMER, SPACE_SHIFT_OCTAVE, 880, 0, 999, "the octave"},
            {SPACE_SHIMMER, SPACE_SHIFT_OCTAVE, 1760, -999, -15, "no ladder"},
            {SPACE_SHIMMER, SPACE_SHIFT_RISE, 880, -9, 999, "the octave"},   // (RISE builds up: less in the first seconds)
            {SPACE_SHIMMER, SPACE_SHIFT_RISE, 1760, -16, 999, "it climbs"},
            {SPACE_SHIMMER, SPACE_SHIFT_RISE, 7040, -999, -25, "and stops"},
            {SPACE_SHIMMER, SPACE_SHIFT_UPDOWN, 880, -3, 999, "up"},
            {SPACE_SHIMMER, SPACE_SHIFT_UPDOWN, 220, -6, 999, "and down"},
            {SPACE_SHIMMER5, SPACE_SHIFT_OCTAVE, 660, -3, 999, "the fifth"},
            {SPACE_SHIMMER5, SPACE_SHIFT_OCTAVE, 880, -3, 999, "the octave"},
            {SPACE_SHIMMER5, SPACE_SHIFT_OCTAVE, 990, -999, -15, "no 5th on 5th"},
            {SPACE_SHIMMER5, SPACE_SHIFT_RISE, 660, -6, 999, "the fifth"},
            {SPACE_SHIMMER5, SPACE_SHIFT_RISE, 990, -999, -15, "no 5th on 5th"},
        };
        static float tail[2][3 * SR];
        for (unsigned w = 0; w < sizeof W / sizeof W[0]; w++) {
            if (w == 0 || W[w].model != W[w - 1].model || W[w].shift != W[w - 1].shift) {
                IsonSpace *s = space_create(SR, SR);
                space_set(s, SP_MODEL, W[w].model);
                space_set(s, SP_SHIFT, W[w].shift);
                space_set(s, SP_TIME, 0.6f);
                space_set(s, SP_MIX, 1.0f);
                space_set(s, SP_PARAM, 1.0f);
                settle(s);
                for (int sec = 0; sec < 4; sec++) {
                    for (int i = 0; i < SR; i++) {
                        il[i] = ir[i] = sec == 0 ? 0.3f * sinf(6.2831853f * 440.0f * i / SR) : 0.0f;
                        ol[i] = orr[i] = 0.0f;
                    }
                    space_process(s, il, ir, ol, orr, SR);
                    if (sec > 0)
                        for (int i = 0; i < SR; i++) tail[0][(sec - 1) * SR + i] = ol[i], tail[1][(sec - 1) * SR + i] = orr[i];
                }
                space_destroy(s);
            }
            double band[2] = {0, 0}, hz[2] = {440.0, W[w].hz};   // (every 1/3 Hz: the look is 3 s long)
            for (int k = 0; k < 2; k++)                  // Goertzel over +-1.5 %, both sides
                for (double f = hz[k] * 0.985; f <= hz[k] * 1.015; f += 1.0 / 3.0)
                    for (int c = 0; c < 2; c++) {
                        double om = 6.283185307 * f / SR, cs = 2 * cos(om), s1 = 0, s2 = 0;
                        for (int i = 0; i < 3 * SR; i++) { double s0 = tail[c][i] + cs * s1 - s2; s2 = s1; s1 = s0; }
                        band[k] += s1 * s1 + s2 * s2 - cs * s1 * s2;
                    }
            double db = 10 * log10(band[1] / (band[0] + 1e-30) + 1e-30);
            int ok = db > W[w].lo && db < W[w].hi;
            printf("  %-12s %-9s %5.0f Hz at %+6.1f dB  %-14s %s\n", space_model_name(W[w].model),
                   W[w].model == SPACE_HALL ? "" : space_shift_name(W[w].shift), W[w].hz, db, W[w].what, ok ? "ok" : "FAIL");
            fails += !ok;
        }
    }
    printf("levels: a held note comes back from every model and TIME at about -3 dB; a loud one (0.6) makes no overtones\n");
    for (int m = 0; m < SPACE_NUM_MODELS; m++) {
        float worst = -3.0f, h3 = -200;
        for (int ti = 0; ti <= 2; ti++) {
            IsonSpace *s = space_create(SR, SR);
            space_set(s, SP_MODEL, m);
            space_set(s, SP_MIX, 1.0f);
            space_set(s, SP_TIME, ti * 0.5f);
            settle(s);
            double acc = 0, ain = 0;
            for (int sec = 0; sec < 4; sec++) {
                for (int i = 0; i < SR; i++) {
                    il[i] = ir[i] = 0.05f * sinf(6.2831853f * 587.33f * (float)(sec * SR + i) / SR);
                    ol[i] = orr[i] = 0;
                }
                space_process(s, il, ir, ol, orr, SR);
                if (sec >= 2)
                    for (int i = 0; i < SR; i++) { acc += 0.5 * (ol[i] * ol[i] + orr[i] * orr[i]); ain += il[i] * il[i]; }
            }
            float db = 10 * log10f((float)(acc / ain));
            if (fabsf(db + 3.0f) > fabsf(worst + 3.0f)) worst = db;
            space_destroy(s);
        }
        { // loud: 0.6, MIX 0.5, TIME 1: the 3rd harmonic against the note in the 3rd second
            IsonSpace *s = space_create(SR, SR);
            space_set(s, SP_MODEL, m);
            space_set(s, SP_MIX, 0.5f);
            space_set(s, SP_TIME, 1.0f);
            settle(s);
            for (int sec = 0; sec < 3; sec++) {
                for (int i = 0; i < SR; i++) {
                    il[i] = ir[i] = 0.6f * sinf(6.2831853f * 587.33f * (float)(sec * SR + i) / SR);
                    ol[i] = orr[i] = 0;
                }
                space_process(s, il, ir, ol, orr, SR);
            }
            double g[2];
            for (int k = 0; k < 2; k++) {
                double w = 6.283185307 * 587.33 * (k ? 3 : 1) / SR, c = 2 * cos(w), s1 = 0, s2 = 0;
                for (int i = 0; i < 16384; i++) {
                    double h = 0.5 - 0.5 * cos(6.283185307 * i / 16384), s0 = ol[i] * h + c * s1 - s2;
                    s2 = s1;
                    s1 = s0;
                }
                g[k] = s1 * s1 + s2 * s2 - c * s1 * s2;
            }
            h3 = 10 * log10f((float)(g[1] / g[0]) + 1e-20f);
            space_destroy(s);
        }
        int ok = fabsf(worst + 3.0f) < 3.0f && h3 < -50.0f;
        printf("  %-12s held note at worst %+5.1f dB; loud note's 3rd harmonic %+6.1f dB  %s\n", space_model_name(m), worst,
               h3, ok ? "ok" : "FAIL");
        fails += !ok;
    }
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
