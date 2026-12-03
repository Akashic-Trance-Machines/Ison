// Transitions: chord, octave and wave changes crossfade per oscillator (no gap), a preset change
// morphs over the glide time, and the chord sequencer steps on time through the right chords.
// Build: clang -O2 -Icore/include tools/transition_test.c core/dronedsp.c core/drone_presets.c -o transition_test
#include "dronedsp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define SR 48000
#define WIN (SR / 10) // 100 ms windows
#define VP(v, x) (DP_VOICE_BASE + (v)*DV_COUNT + (x))

static float l[WIN], r[WIN];
static int fails;

static DroneEngine *make(int preset)
{
    float v[DP_COUNT], m[DRONE_NUM_LFOS * DP_COUNT];
    DroneEngine *e = drone_create(SR);
    drone_preset_get(preset, v, m);
    for (int i = 0; i < DP_COUNT; i++) {
        drone_set_param(e, i, v[i]);
        for (int k = 0; k < DRONE_NUM_LFOS; k++) drone_set_lfo_mod(e, k, i, m[k * DP_COUNT + i]);
    }
    drone_set_param(e, DP_REVERB, 0); // the dry sound: a gap would show
    drone_set_param(e, DP_LFO_DEPTH, 0);
    drone_set_param(e, DP_LFO2_DEPTH, 0);
    drone_prepare(e);
    return e;
}

static double win_rms(DroneEngine *e)
{
    double acc = 0;
    drone_idle(e, 4);
    drone_render(e, l, r, WIN);
    for (int i = 0; i < WIN; i++) acc += 0.5 * ((double)l[i] * l[i] + (double)r[i] * r[i]);
    return sqrt(acc / WIN);
}

// Renders `secs` before and after change(), the lowest 100 ms level during the change vs before.
static void level_through(const char *name, DroneEngine *e, void (*change)(DroneEngine *), float secs)
{
    double before = 0, after = 0, lo = 1e9, hi = 0, nat_hi = 0, nat_lo = 1e9;
    for (int i = 0; i < 30; i++) win_rms(e); // settle
    for (int i = 0; i < 30; i++) { // the swarm's own beating, 100 ms by 100 ms, with nothing changing
        double x = win_rms(e);
        before += x / 30;
        if (x > nat_hi) nat_hi = x;
        if (x < nat_lo) nat_lo = x;
    }
    change(e);
    for (int i = 0; i < (int)(secs * 10); i++) {
        double x = win_rms(e);
        if (x < lo) lo = x;
        if (x > hi) hi = x;
    }
    for (int i = 0; i < 30; i++) after += win_rms(e) / 30; // the new steady level
    // through the change the level stays between the two steady levels (a little either side)
    double floor_ = before < after ? before : after, ceil_ = before > after ? before : after;
    double dip = 20 * log10(lo / floor_), bump = 20 * log10(hi / ceil_);
    double nat_up = 20 * log10(nat_hi / before), nat_down = 20 * log10(nat_lo / before);
    // no deeper dip and no higher bump than the swarm's own beating, give or take 2 dB
    int ok = dip > nat_down - 2.0 && dip > -6.0 && bump < nat_up + 2.0;
    printf("%-30s before %5.1f, after %5.1f dB; through it %+5.1f / %+5.1f dB (beating alone %+4.1f / %+4.1f)  %s\n",
           name, 20 * log10(before), 20 * log10(after), dip, bump, nat_down, nat_up, ok ? "ok" : "FAIL");
    fails += !ok;
}

static void to_triad(DroneEngine *e) { drone_set_param(e, VP(1, DV_CHORD), 4); }
static void to_oct(DroneEngine *e) { drone_set_param(e, VP(1, DV_OCT), 1); }
static void to_key(DroneEngine *e) { drone_set_param(e, DP_KEY, 7); }
static void to_glass(DroneEngine *e) { drone_set_param(e, VP(1, DV_WAVE), 4); drone_set_param(e, VP(0, DV_WAVE), 3); }

int main(void)
{
    DroneEngine *e;

    printf("crossfades (glide 3 s; the sound measured every 100 ms through the change)\n");
    e = make(0);
    level_through("chord: unison -> triad (B)", e, to_triad, 6);
    level_through("octave: B up one", e, to_oct, 6);
    level_through("key: D -> G", e, to_key, 6);
    clock_t t0 = clock();
    level_through("waves: A reed, B glass", e, to_glass, 6);
    double el = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("  (12 s of audio with a wave change in %.0f ms)\n", el * 1000);
    drone_destroy(e);

    printf("preset morph (glide 3 s): voice B's LPF and LFO 1 on its MIX\n");
    {
        float v[DP_COUNT], m[DRONE_NUM_LFOS * DP_COUNT];
        e = make(0);
        for (int i = 0; i < 20; i++) win_rms(e);
        drone_preset_get(2, v, m); // Overtone Singer
        float from = drone_get_param(e, VP(1, DV_LPF)), to = v[VP(1, DV_LPF)];
        drone_morph(e, v, m, drone_get_param(e, DP_GLIDE));
        for (int t = 0; t <= 40; t += 5) {
            float x = drone_get_param(e, VP(1, DV_LPF));
            float want = t >= 30 ? to : from + (to - from) * t / 30.0f;
            int ok = fabsf(x - want) < 0.02f;
            printf("  %.1f s: LPF %.3f (expect %.3f)  key %d  %s\n", t / 10.0, x, want,
                   (int)drone_get_param(e, DP_KEY), ok ? "ok" : "FAIL");
            fails += !ok;
            for (int i = 0; i < 5; i++) win_rms(e);
        }
        drone_destroy(e);
    }

    printf("sequencer: C major, I IV V vi, 120 BPM, 2 beats a step; B follows, A holds\n");
    {
        static const char *const NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        static const int want_root[4] = {0, 5, 7, 9};
        e = make(0);
        drone_set_param(e, DP_KEY, 0);
        drone_set_param(e, DP_SCALE, 0);
        drone_set_param(e, VP(1, DV_CHORD), 4); // triad
        drone_set_param(e, DP_SEQ_BPM, 120);
        drone_set_param(e, DP_SEQ_BEATS, 2);
        drone_set_param(e, DP_SEQ_ON, 1);
        for (int step = 0; step < 6; step++) {
            for (int i = 0; i < 5; i++) win_rms(e); // half a step in
            int st[8], n = drone_voice_semitones(e, 1, st), na = drone_voice_semitones(e, 0, st + 5);
            int s = drone_get_seq_step(e), ok = s == step % 4 && st[0] == want_root[step % 4] && st[5] == 0;
            printf("  %.1f s: step %d  B ", (step + 0.5), s);
            for (int k = 0; k < n; k++) printf("%s ", NAME[st[k] % 12]);
            printf(" A root %s  %s\n", NAME[st[5] % 12], ok ? "ok" : "FAIL");
            fails += !ok;
            (void)na;
            for (int i = 0; i < 5; i++) win_rms(e);
        }
        int q[7];
        for (int d = 0; d < 7; d++) q[d] = drone_triad_quality(0, d);
        int okq = q[0] == 0 && q[1] == 1 && q[4] == 0 && q[5] == 1 && q[6] == 2;
        printf("  triads in C major: %d %d %d %d %d %d %d (0 major, 1 minor, 2 dim)  %s\n", q[0], q[1], q[2], q[3],
               q[4], q[5], q[6], okq ? "ok" : "FAIL");
        fails += !okq;
        drone_destroy(e);
    }

    printf("breathing: Monks (BREATHE 0.6), 12 singers on one note, a fifth of them at once, 90 s\n");
    {
        e = make(1);
        drone_set_max_layers(e, 12);
        drone_set_param(e, VP(1, DV_CHORD), 0);
        drone_set_param(e, VP(1, DV_SWARM), 1);
        drone_set_param(e, DP_BR_ATONCE, 0.2f);
        int nosc = drone_osc_per_voice(), most = 0, breathed[256] = {0};
        float br[256];
        double lo = 1e9, hi = 0, mean = 0;
        for (int i = 0; i < 60; i++) win_rms(e);
        for (int i = 0; i < 900; i++) {
            double x = win_rms(e);
            mean += x / 900;
            if (x < lo) lo = x;
            if (x > hi) hi = x;
            drone_get_osc_breath(e, 1, br);
            int now = 0;
            for (int k = 0; k < nosc; k++)
                if (br[k] < 0.5f) {
                    now++;
                    breathed[k] = 1;
                }
            if (now > most) most = now;
        }
        int singers = 0, did = 0;
        float midi[256], gain[256], cents[256];
        drone_get_osc_state(e, 1, midi, gain, cents);
        for (int k = 0; k < nosc; k++)
            if (gain[k] > 0.01f) {
                singers++;
                did += breathed[k];
            }
        int limit = (int)(0.2f * singers + 0.5f), want = nosc / 5 < 12 ? nosc / 5 : 12;
        if (limit < 1) limit = 1;
        int ok = singers == want && did == singers && most <= limit + 1;
        printf("  %d singers, %d breathed, at most %d breathing at once (limit %d); level %.1f .. %.1f dB around %.1f  %s\n",
               singers, did, most, limit, 20 * log10(lo), 20 * log10(hi), 20 * log10(mean), ok ? "ok" : "FAIL");
        fails += !ok;
        drone_destroy(e);
    }

    printf("breathing through chord changes: each singer's breath goes on (BREATHE 1, the sequencer stepping every 2 s)\n");
    {
        e = make(1);
        int nosc = drone_osc_per_voice();
        float br[256], before[256], bump = 0;
        drone_set_param(e, DP_BREATHE, 1);
        drone_set_param(e, VP(1, DV_CHORD), 4);
        drone_set_param(e, VP(1, DV_FOLLOW), 1);
        drone_set_param(e, DP_SEQ_BPM, 120);
        drone_set_param(e, DP_SEQ_BEATS, 4);
        drone_set_param(e, DP_SEQ_ON, 1);
        for (int i = 0; i < 60; i++) win_rms(e);
        int jumps = 0, samples = 0;
        drone_get_osc_breath(e, 1, before);
        for (int i = 0; i < 300; i++) { // 30 s, 15 chord changes
            win_rms(e);
            drone_get_osc_breath(e, 1, br);
            for (int k = 0; k < nosc; k++) {
                // a breath goes on smoothly: from one 100 ms look to the next it moves a little, never back to the start
                float a = before[k] < 0 ? 0 : before[k], b = br[k] < 0 ? 0 : br[k];
                float d = fabsf(a - b);
                if (d > bump) bump = d;
                if (d > 0.9f) jumps++;
                samples++;
                before[k] = br[k];
            }
        }
        int ok = jumps == 0;
        printf("  %d looks, %d jumps of the whole breath, largest step %.2f  %s\n", samples, jumps, bump, ok ? "ok" : "FAIL");
        fails += !ok;
        drone_destroy(e);
    }

    printf("vowel: A -> U on choir B moves over the glide time (3 s)\n");
    {
        float hz[DRONE_NUM_FORMANTS], amp[DRONE_NUM_FORMANTS], q[DRONE_NUM_FORMANTS];
        e = make(0);
        drone_set_param(e, VP(1, DV_VOWEL_ON), 1);
        drone_set_param(e, VP(1, DV_VOWEL1), 0);
        drone_set_param(e, VP(1, DV_VMIX), 0);
        for (int i = 0; i < 40; i++) win_rms(e);
        drone_get_formants(e, 1, hz, amp, q);
        float fa = hz[0];
        drone_set_param(e, VP(1, DV_VOWEL1), 4);
        float at[3];
        for (int k = 0, t = 0; k < 3; k++) {
            int until = k == 0 ? 5 : k == 1 ? 15 : 45; // 0.5 s, 1.5 s, 4.5 s
            for (; t < until; t++) win_rms(e);
            drone_get_formants(e, 1, hz, amp, q);
            at[k] = hz[0];
        }
        float fu = at[2], span = fa - fu;
        float u05 = (fa - at[0]) / span, u15 = (fa - at[1]) / span;
        int ok = span > 50 && u05 > 0.05f && u05 < 0.35f && u15 > u05 && u15 < 0.95f;
        printf("  F1 %.0f Hz -> %.0f Hz: %.0f%% of the way at 0.5 s, %.0f%% at 1.5 s  %s\n", fa, fu, u05 * 100, u15 * 100,
               ok ? "ok" : "FAIL");
        fails += !ok;
        drone_destroy(e);
    }

    printf("breath rows: the slots choir B can sing on stay the same through the sequencer's chords\n");
    {
        int slots[256], first[256], n0, changed = 0;
        e = make(1);
        drone_set_param(e, VP(1, DV_CHORD), 4); // a triad
        drone_set_param(e, VP(1, DV_SWARM), 0.5f);
        drone_set_param(e, VP(1, DV_FOLLOW), 1);
        drone_set_param(e, DP_SEQ_BPM, 120);
        drone_set_param(e, DP_SEQ_BEATS, 2);
        drone_set_param(e, DP_SEQ_ON, 1);
        int layers = drone_get_max_layers(e), want = 3 * (1 + (int)ceilf(0.5f * (layers - 1)));
        win_rms(e);
        n0 = drone_breath_slots(e, 1, first);
        for (int i = 0; i < 120; i++) { // 12 s, 12 chords
            win_rms(e);
            int n = drone_breath_slots(e, 1, slots);
            changed += n != n0;
            for (int k = 0; k < n && n == n0; k++) changed += slots[k] != first[k];
        }
        drone_set_param(e, VP(1, DV_SWARM), 1);
        win_rms(e);
        int nfull = drone_breath_slots(e, 1, slots);
        int ok = n0 == want && !changed && nfull == 3 * layers;
        printf("  %d rows (want %d), %d changes through 12 chords; CHOIR full: %d rows  %s\n", n0, want, changed, nfull,
               ok ? "ok" : "FAIL");
        fails += !ok;
        drone_destroy(e);
    }

    printf(fails ? "%d FAILED\n" : "all ok\n", fails);
    return fails != 0;
}
