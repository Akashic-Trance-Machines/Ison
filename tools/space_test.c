// Space test: the stereo spread (left/right correlation) and the shimmer's stability.
// Build: clang -O2 -Icore/include tools/space_test.c core/dronedsp.c core/drone_presets.c -o space_test
#include "dronedsp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define VP(v, x) (DP_VOICE_BASE + (v)*DV_COUNT + (x))

static void stats(const char *name, const float *l, const float *r, int from, int to)
{
    double ll = 0, rr = 0, lr = 0, pk = 0;
    int bad = 0;
    for (int i = from; i < to; i++) {
        if (!isfinite(l[i]) || !isfinite(r[i])) bad++;
        ll += (double)l[i] * l[i];
        rr += (double)r[i] * r[i];
        lr += (double)l[i] * r[i];
        if (fabs(l[i]) > pk) pk = fabs(l[i]);
        if (fabs(r[i]) > pk) pk = fabs(r[i]);
    }
    double rms = sqrt(0.5 * (ll + rr) / (to - from));
    printf("%-34s corr %+.2f  rms %6.1f dB  peak %6.1f dB  nonfinite %d\n", name, lr / sqrt(ll * rr + 1e-30),
           20 * log10(rms + 1e-12), 20 * log10(pk + 1e-12), bad);
}

static DroneEngine *make(int preset, float stereo, float width, float reverb, float shimmer, float decay)
{
    float v[DP_COUNT], m[DRONE_NUM_LFOS * DP_COUNT];
    DroneEngine *e = drone_create(48000);
    drone_preset_get(preset, v, m);
    for (int i = 0; i < DP_COUNT; i++) {
        drone_set_param(e, i, v[i]);
        for (int l = 0; l < DRONE_NUM_LFOS; l++) drone_set_lfo_mod(e, l, i, m[l * DP_COUNT + i]);
    }
    for (int k = 0; k < 2; k++) {
        drone_set_param(e, VP(k, DV_STEREO), stereo);
        drone_set_param(e, VP(k, DV_CHORUS), 0);
    }
    drone_set_param(e, DP_WIDTH, width);
    drone_set_param(e, DP_REVERB, reverb);
    drone_set_param(e, DP_SHIMMER, shimmer);
    if (decay >= 0) drone_set_param(e, DP_REV_DECAY, decay);
    drone_prepare(e);
    return e;
}

int main(void)
{
    const int sr = 48000, n = sr * 10;
    float *l = malloc(sizeof(float) * n), *r = malloc(sizeof(float) * n);

    struct { const char *name; float stereo, width; } st[] = {
        {"dry, stereo 0", 0, 0.7f}, {"dry, stereo 0.5", 0.5f, 0.7f}, {"dry, stereo 1", 1, 0.7f},
        {"dry, stereo 1, width 1", 1, 1.0f}, {"dry, stereo 1, width 0 (mono)", 1, 0.0f},
    };
    for (unsigned i = 0; i < sizeof st / sizeof st[0]; i++) {
        DroneEngine *e = make(0, st[i].stereo, st[i].width, 0, 0, -1);
        drone_render(e, l, r, n);
        stats(st[i].name, l, r, 4 * sr, n);
        drone_destroy(e);
    }

    // shimmer: off vs on, then the worst case (all the way, longest decay) for a minute
    for (int k = 0; k < 2; k++) {
        DroneEngine *e = make(1, 0.8f, 0.7f, 0.85f, k ? 0.5f : 0.0f, 0.85f);
        drone_render(e, l, r, n);
        stats(k ? "Monks, shimmer 0.5" : "Monks, shimmer 0", l, r, 4 * sr, n);
        drone_destroy(e);
    }
    DroneEngine *e = make(4, 1, 1, 1, 1, 1);
    for (int s = 0; s < 6; s++) {
        drone_render(e, l, r, n);
        char name[64];
        snprintf(name, sizeof name, "shimmer 1, decay 1, %d-%d s", s * 10, s * 10 + 10);
        stats(name, l, r, 0, n);
    }
    drone_set_param(e, DP_POWER, 0);
    drone_render(e, l, r, n);
    stats("... then POWER off, 0-10 s (tail)", l, r, 0, n);
    drone_destroy(e);
    return 0;
}
