// Offline render test: renders the engine to a WAV and prints level statistics.
// Build: clang -O2 -ffast-math -Icore/include tools/render_test.c core/dronedsp.c core/drone_presets.c -o render_test
#include "dronedsp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VP(v, x) (DP_VOICE_BASE + (v)*DV_COUNT + (x))

static void write_wav(const char *path, const float *l, const float *r, int n, int sr)
{
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int bytes = n * 4;
    int hdr[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16, 0x00020001, sr, sr * 4, 0x00100004, 0x61746164, bytes};
    fwrite(hdr, 4, 11, f);
    for (int i = 0; i < n; i++) {
        short s[2] = {(short)(l[i] * 32767.0f), (short)(r[i] * 32767.0f)};
        fwrite(s, 2, 2, f);
    }
    fclose(f);
}

static void stats(const char *name, const float *l, const float *r, int from, int to)
{
    double sq = 0;
    float pk = 0;
    int bad = 0;
    for (int i = from; i < to; i++) {
        if (!isfinite(l[i]) || !isfinite(r[i])) bad++;
        sq += 0.5 * ((double)l[i] * l[i] + (double)r[i] * r[i]);
        if (fabsf(l[i]) > pk) pk = fabsf(l[i]);
        if (fabsf(r[i]) > pk) pk = fabsf(r[i]);
    }
    double rms = sqrt(sq / (to - from));
    printf("%-28s rms %7.2f dB  peak %6.2f dB  nonfinite %d\n", name, 20 * log10(rms + 1e-12), 20 * log10(pk + 1e-12), bad);
}

static void defaults(DroneEngine *e)
{
    drone_set_param(e, DP_KEY, 7);
    drone_set_param(e, DP_SCALE, 0);
    drone_set_param(e, DP_LFO_SHAPE, 3);
    drone_set_param(e, DP_LFO_SPEED, 0.3f);
    drone_set_param(e, DP_LFO_DEPTH, 0.6f);
    drone_set_param(e, DP_REVERB, 0.6f);
    drone_set_param(e, DP_VOLUME, 0.7f);
    drone_set_param(e, DP_SPEED, 0.5f);
    drone_set_param(e, DP_JUST, 1);
    drone_set_param(e, DP_GLIDE, 1.0f);
    drone_set_param(e, DP_REV_DECAY, 0.6f);
    drone_set_param(e, DP_BREATH, 0.25f);
    drone_set_param(e, DP_POWER, 1);
    for (int v = 0; v < 2; v++) {
        drone_set_param(e, VP(v, DV_CHORD), 2);
        drone_set_param(e, VP(v, DV_OCT), v == 0 ? -1 : 0);
        drone_set_param(e, VP(v, DV_SPREAD), 0.3f);
        drone_set_param(e, VP(v, DV_FLUTTER), 0.35f);
        drone_set_param(e, VP(v, DV_WAVE), v == 0 ? 1 : 2);
        drone_set_param(e, VP(v, DV_POS), v == 0 ? 0.4f : 0.7f);
        drone_set_param(e, VP(v, DV_SWARM), 0.6f);
        drone_set_param(e, VP(v, DV_DETUNE), 0.3f);
        drone_set_param(e, VP(v, DV_LPF), v == 0 ? 0.55f : 0.85f);
        drone_set_param(e, VP(v, DV_RES), 0.15f);
        drone_set_param(e, VP(v, DV_DRIVE), 0.2f);
        drone_set_param(e, VP(v, DV_VOL), 0.7f);
        drone_set_param(e, VP(v, DV_CHORUS), 0.3f);
        drone_set_param(e, VP(v, DV_VOWEL_ON), v);
        drone_set_param(e, VP(v, DV_VOWEL1), 3);
        drone_set_param(e, VP(v, DV_VOWEL2), 0);
        drone_set_param(e, VP(v, DV_VMIX), 0.4f);
        drone_set_param(e, VP(v, DV_VRES), 0.45f);
        drone_set_param(e, VP(v, DV_LOWS), 0.55f);
    }
    drone_set_mod(e, VP(1, DV_VMIX), 0.8f);
}

int main(int argc, char **argv)
{
    const int sr = 48000;
    const int secs = 12, n = sr * secs;
    float *l = calloc(n, sizeof(float)), *r = calloc(n, sizeof(float));
    const char *out = argc > 1 ? argv[1] : NULL;
    char path[1024];

    clock_t t0 = clock();
    DroneEngine *e = drone_create(sr);
    printf("create (wavetables): %.0f ms\n", 1000.0 * (clock() - t0) / CLOCKS_PER_SEC);

    // 1. full default patch, odd block size
    defaults(e);
    drone_prepare(e);
    t0 = clock();
    for (int i = 0; i < n;) {
        int b = n - i < 441 ? n - i : 441;
        drone_idle(e, 4);
        drone_render(e, l + i, r + i, b);
        i += b;
    }
    double el = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("render %d s in %.0f ms  (%.2f%% of one core)\n", secs, el * 1000, 100 * el / secs);
    stats("default, 0-2 s (fade-in)", l, r, 0, 2 * sr);
    stats("default, 6-12 s", l, r, 6 * sr, n);
    if (out) {
        snprintf(path, sizeof(path), "%s/default.wav", out);
        write_wav(path, l, r, n, sr);
    }
    drone_destroy(e);

    // 2. voice B only, dry, vowel on vs off (for formant analysis and make-up gain)
    for (int on = 0; on < 2; on++) {
        e = drone_create(sr);
        defaults(e);
        drone_prepare(e);
        drone_set_param(e, VP(0, DV_VOL), 0);
        drone_set_param(e, DP_REVERB, 0);
        drone_set_param(e, VP(1, DV_CHORUS), 0);
        drone_set_param(e, VP(1, DV_CHORD), 0);
        drone_set_param(e, VP(1, DV_SWARM), 0);
        drone_set_param(e, VP(1, DV_DETUNE), 0);
        drone_set_param(e, VP(1, DV_FLUTTER), 0);
        drone_set_param(e, VP(1, DV_LPF), 1);
        drone_set_param(e, VP(1, DV_DRIVE), 0);
        drone_set_param(e, VP(1, DV_VOWEL_ON), on);
        drone_set_param(e, VP(1, DV_VMIX), 0);
        drone_set_mod(e, VP(1, DV_VMIX), 0);
        drone_render(e, l, r, n);
        stats(on ? "B solo, vowel O" : "B solo, vowel off", l, r, 6 * sr, n);
        if (out) {
            snprintf(path, sizeof(path), "%s/b_vowel_%d.wav", out, on);
            write_wav(path, l, r, n, sr);
        }
        drone_destroy(e);
    }

    // 3. stress: everything at maximum, chord/key/wave changes while rendering
    e = drone_create(sr);
    defaults(e);
    drone_prepare(e);
    for (int id = 0; id < DP_COUNT; id++) {
        float lo, hi;
        drone_param_range(id, &lo, &hi);
        if (id != DP_TUNE_REF && id != DP_GLIDE && !drone_param_stepped(id)) drone_set_param(e, id, hi);
        drone_set_mod(e, id, drone_param_stepped(id) ? 0 : 1.0f);
    }
    drone_set_param(e, DP_GLIDE, 0.2f);
    drone_set_param(e, DP_POWER, 1);
    drone_set_param(e, VP(0, DV_VOWEL_ON), 1);
    drone_set_param(e, VP(1, DV_VOWEL_ON), 1);
    for (int i = 0, k = 0; i < n; k++) {
        int b = n - i < 512 ? n - i : 512;
        if (k % 20 == 0) {
            drone_set_param(e, DP_KEY, (k / 20) % 12);
            drone_set_param(e, DP_SCALE, (k / 20) % DRONE_NUM_SCALES);
            for (int v = 0; v < 2; v++) {
                drone_set_param(e, VP(v, DV_CHORD), (k / 20 + v) % DRONE_NUM_CHORDS);
                drone_set_param(e, VP(v, DV_OCT), (k / 20 + v) % 5 - 2);
                drone_set_param(e, VP(v, DV_WAVE), (k / 20 + v) % DRONE_NUM_WAVES);
                drone_set_param(e, VP(v, DV_VOWEL1), (k / 20 + v) % DRONE_NUM_VOWELS);
                drone_set_param(e, VP(v, DV_VOWEL2), (k / 7 + v) % DRONE_NUM_VOWELS);
            }
        }
        drone_idle(e, 4);
        drone_render(e, l + i, r + i, b);
        i += b;
    }
    stats("stress (all max)", l, r, sr, n);
    if (out) {
        snprintf(path, sizeof(path), "%s/stress.wav", out);
        write_wav(path, l, r, n, sr);
    }
    drone_destroy(e);

    // 4. sample-rate change and power-off silence
    e = drone_create(44100);
    defaults(e);
    drone_prepare(e);
    drone_render(e, l, r, 44100);
    drone_set_sample_rate(e, 96000);
    drone_render(e, l, r, 96000 * 2);
    stats("after rate change (96k)", l, r, 96000, 96000 * 2);
    drone_set_param(e, DP_POWER, 0);
    drone_render(e, l, r, 96000 * 4);
    stats("power off, after 3 s", l, r, 96000 * 3, 96000 * 4);
    drone_destroy(e);

    free(l);
    free(r);
    return 0;
}
