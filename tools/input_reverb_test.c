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
static float rt60(int model, float time)
{
    IsonSpace *s = space_create(SR, SR);
    space_set(s, SP_MODEL, model);
    space_set(s, SP_TIME, time);
    space_set(s, SP_MIX, 1.0f);
    space_set(s, SP_PREDELAY, 0.0f);
    space_set(s, SP_MOD, 0.2f);
    space_set(s, SP_PARAM, model == SPACE_SHIMMER || model == SPACE_SHIMMER5 ? shimmer : 0.5f);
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
    for (int m = SPACE_SHIMMER; m <= SPACE_SHIMMER5; m++) {
        float want = space_time_seconds(m, 0.5f), got = rt60(m, 0.5f);
        int ok = got > want * 0.6f && got < want * 3.0f;
        printf("  %-12s want ~%5.1f s, got %5.1f s  %s\n", space_model_name(m), want, got, ok ? "ok" : "FAIL");
        fails += !ok;
    }
    printf("nothing runs away: 20 s of noise at full TIME, MOD, PARAM, then HOLD for 20 s\n");
    unsigned rng = 1;
    for (int m = 0; m < SPACE_NUM_MODELS; m++) {
        IsonSpace *s = space_create(192000, SR);
        space_set(s, SP_MODEL, m);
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
        printf("  %-12s peak %.2f, HOLD after 20 s %5.1f dB, %4.1f%% of one core  %s\n", space_model_name(m), top,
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
    printf("shimmer: a 440 Hz note's tail, 3 to 4 s later, at 880 Hz (an octave up) against 440 Hz\n");
    for (int m = SPACE_HALL; m <= SPACE_SHIMMER; m += SPACE_SHIMMER - SPACE_HALL) {
        IsonSpace *s = space_create(SR, SR);
        space_set(s, SP_MODEL, m);
        space_set(s, SP_TIME, 0.6f);
        space_set(s, SP_MIX, 1.0f);
        space_set(s, SP_PARAM, 1.0f);
        settle(s);
        double g[2] = {0, 0};
        for (int sec = 0; sec < 4; sec++) {
            for (int i = 0; i < SR; i++) {
                il[i] = ir[i] = sec == 0 ? 0.3f * sinf(6.2831853f * 440.0f * i / SR) : 0.0f;
                ol[i] = orr[i] = 0.0f;
            }
            space_process(s, il, ir, ol, orr, SR);
            if (sec == 3)
                for (int k = 0; k < 2; k++) {   // Goertzel at 440 and 880 Hz
                    double w = 6.283185307 * 440.0 * (k + 1) / SR, c = 2 * cos(w), s1 = 0, s2 = 0;
                    for (int i = 0; i < SR; i++) { double s0 = ol[i] + c * s1 - s2; s2 = s1; s1 = s0; }
                    g[k] = s1 * s1 + s2 * s2 - c * s1 * s2;
                }
        }
        double db = 10 * log10(g[1] / (g[0] + 1e-30) + 1e-30);
        int ok = m == SPACE_SHIMMER ? db > -3.0 : db < -20.0;
        printf("  %-12s 880 Hz at %+5.1f dB of 440 Hz  %s\n", space_model_name(m), db, ok ? "ok" : "FAIL");
        fails += !ok;
        space_destroy(s);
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
        int ok = fabsf(worst + 3.0f) < 3.0f && (h3 < -50.0f || m == SPACE_SHIMMER5); // (a 5th over the octave IS 3x: SHIMMER 5TH makes it)
        printf("  %-12s held note at worst %+5.1f dB; loud note's 3rd harmonic %+6.1f dB  %s\n", space_model_name(m), worst,
               h3, ok ? "ok" : "FAIL");
        fails += !ok;
    }
    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
