// Spectrum test for artifacts in the chorus and reverb.
// Voices are low-passed hard, so anything above a few kHz at the output is an artifact.
// Build: clang -O2 -ffast-math -Icore/include tools/spectrum_test.c core/dronedsp.c core/drone_presets.c -o spectrum_test
#include "dronedsp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VP(v, x) (DP_VOICE_BASE + (v)*DV_COUNT + (x))
#define N 16384

static void fft(float *re, float *im, int n)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double ang = -2 * M_PI / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; k++) {
                float wr = (float)cos(ang * k), wi = (float)sin(ang * k);
                float *ar = re + i + k, *ai = im + i + k, *br = re + i + k + len / 2, *bi = im + i + k + len / 2;
                float tr = *br * wr - *bi * wi, ti = *br * wi + *bi * wr;
                *br = *ar - tr; *bi = *ai - ti;
                *ar += tr; *ai += ti;
            }
    }
}

static void setup(DroneEngine *e, float chorus, float reverb)
{
    drone_set_param(e, DP_KEY, 2);
    drone_set_param(e, DP_SCALE, 2);
    drone_set_param(e, DP_LFO_SHAPE, 3);
    drone_set_param(e, DP_LFO_SPEED, 0.3f);
    drone_set_param(e, DP_LFO_DEPTH, 0.6f);
    drone_set_param(e, DP_REVERB, reverb);
    drone_set_param(e, DP_REV_DECAY, 0.7f);
    drone_set_param(e, DP_VOLUME, 0.7f);
    drone_set_param(e, DP_SPEED, 0.5f);
    drone_set_param(e, DP_GLIDE, 0.5f);
    drone_set_param(e, DP_WIDTH, 0.7f);
    drone_set_param(e, DP_POWER, 1);
    for (int v = 0; v < 2; v++) {
        drone_set_param(e, VP(v, DV_CHORD), 2);
        drone_set_param(e, VP(v, DV_OCT), -1);
        drone_set_param(e, VP(v, DV_SWARM), 0.5f);
        drone_set_param(e, VP(v, DV_DETUNE), 0.3f);
        drone_set_param(e, VP(v, DV_FLUTTER), 0.3f);
        drone_set_param(e, VP(v, DV_WAVE), 0);
        drone_set_param(e, VP(v, DV_POS), 0.1f); // near-sine
        drone_set_param(e, VP(v, DV_LPF), 0.45f); // ~600 Hz, 24 dB
        drone_set_param(e, VP(v, DV_VOL), 0.7f);
        drone_set_param(e, VP(v, DV_CHORUS), chorus);
    }
}

// Average Hann-windowed power spectrum of `secs` seconds starting at `at` seconds.
static void analyse(const char *name, float chorus, float reverb, double at, double secs)
{
    const int sr = 48000;
    DroneEngine *e = drone_create(sr);
    setup(e, chorus, reverb);
    drone_prepare(e);
    float bl[4096], br[4096];
    long skip = (long)(at * sr);
    while (skip > 0) {
        int n = skip > 4096 ? 4096 : (int)skip;
        drone_render(e, bl, br, n);
        skip -= n;
    }
    static double pw[N / 2];
    memset(pw, 0, sizeof(pw));
    static float re[N], im[N], buf[N];
    int frames = (int)(secs * sr / N);
    for (int f = 0; f < frames; f++) {
        for (int i = 0; i < N; i += 4096) {
            drone_render(e, bl, br, 4096);
            memcpy(buf + i, bl, sizeof(bl));
        }
        for (int i = 0; i < N; i++) {
            re[i] = buf[i] * (0.5f - 0.5f * cosf(2 * (float)M_PI * i / N));
            im[i] = 0;
        }
        fft(re, im, N);
        for (int k = 0; k < N / 2; k++) pw[k] += (double)re[k] * re[k] + (double)im[k] * im[k];
    }
    drone_destroy(e);

    double total = 0, band[5] = {0};
    const double edges[6] = {0, 1000, 4000, 8000, 14000, 24000};
    int peakK = 0;
    double peakP = 0;
    for (int k = 1; k < N / 2; k++) {
        double hz = (double)k * sr / N;
        total += pw[k];
        for (int b = 0; b < 5; b++)
            if (hz >= edges[b] && hz < edges[b + 1]) band[b] += pw[k];
        if (hz > 3000 && pw[k] > peakP) { peakP = pw[k]; peakK = k; }
    }
    printf("%-26s @%5.0fs |", name, at);
    for (int b = 0; b < 5; b++) printf(" %6.1f", 10 * log10(band[b] / total + 1e-30));
    printf(" | peak>3k %6.0f Hz %6.1f dB\n", (double)peakK * sr / N, 10 * log10(peakP / total + 1e-30));
}

int main(void)
{
    printf("energy per band relative to total (dB):    0-1k   1-4k   4-8k  8-14k 14-24k\n");
    double times[3] = {5, 400, 1500};
    for (int t = 0; t < 3; t++) {
        analyse("dry", 0, 0, times[t], 3);
        analyse("chorus 0.6", 0.6f, 0, times[t], 3);
        analyse("reverb 0.6", 0, 0.6f, times[t], 3);
    }
    return 0;
}
