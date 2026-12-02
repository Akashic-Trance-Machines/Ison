// Drone Synth DSP core — two swarm voices (A + B), B with a vowel/formant bank.
#ifndef DRONEDSP_H
#define DRONEDSP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DRONE_NUM_SCALES 10
#define DRONE_NUM_CHORDS 13
#define DRONE_NUM_WAVES 5
#define DRONE_NUM_VOWELS 9
#define DRONE_NUM_LFO_SHAPES 4
#define DRONE_OSC_PER_VOICE 30
#define DRONE_NUM_FORMANTS 5

// Global parameters
enum {
    DP_KEY = 0,     // 0..11  (C..B)
    DP_SCALE,       // 0..DRONE_NUM_SCALES-1
    DP_LFO_SHAPE,   // 0 sine, 1 breath, 2 shruti, 3 drift
    DP_LFO_SPEED,   // 0..1
    DP_LFO_DEPTH,   // 0..1
    DP_REVERB,      // 0..1
    DP_VOLUME,      // 0..1
    DP_SPEED,       // 0..1  rate of all organic movement
    DP_TUNE_REF,    // A4 in Hz
    DP_JUST,        // 0 equal temperament, 1 just intonation
    DP_GLIDE,       // seconds, slow chord switch
    DP_REV_DECAY,   // 0..1
    DP_VOICE_SIZE,  // 0..1 formant shift (0.5 = neutral)
    DP_BREATH,      // 0..1
    DP_WIDTH,       // 0..1
    DP_POWER,       // 0/1
    DP_VOICE_BASE
};

// Per-voice parameters: id = DP_VOICE_BASE + voice * DV_COUNT + DV_x
enum {
    DV_CHORD = 0,   // 0..DRONE_NUM_CHORDS-1
    DV_OCT,         // -2..2
    DV_SPREAD,
    DV_FLUTTER,
    DV_WAVE,        // 0..DRONE_NUM_WAVES-1
    DV_POS,
    DV_SWARM,
    DV_DETUNE,
    DV_LPF,
    DV_RES,
    DV_DRIVE,
    DV_VOL,
    DV_CHORUS,
    DV_VOWEL_ON,    // 0/1
    DV_VOWEL1,      // 0..DRONE_NUM_VOWELS-1
    DV_VOWEL2,
    DV_VMIX,
    DV_VRES,
    DV_LOWS,        // 0..1 crossover 20..500 Hz: lows bypass the vowel bank
    DV_COUNT
};

enum { DP_COUNT = DP_VOICE_BASE + 2 * DV_COUNT };

typedef struct DroneEngine DroneEngine;

DroneEngine *drone_create(double sampleRate);
void drone_destroy(DroneEngine *e);
// Only call while rendering is stopped.
void drone_set_sample_rate(DroneEngine *e, double sampleRate);

void drone_param_range(int id, float *lo, float *hi);
int drone_param_stepped(int id);
void drone_set_param(DroneEngine *e, int id, float value);
float drone_get_param(const DroneEngine *e, int id);
// LFO amount for a parameter, -1..1 (0 = not routed).
void drone_set_mod(DroneEngine *e, int id, float amount);
float drone_get_mod(const DroneEngine *e, int id);
// Parameter value including LFO modulation (for the UI).
float drone_get_effective(const DroneEngine *e, int id);

void drone_render(DroneEngine *e, float *left, float *right, int frames);

// --- UI helpers -----------------------------------------------------------
float drone_get_lfo(const DroneEngine *e);       // current LFO value -1..1 (before depth)
float drone_get_lfo_phase(const DroneEngine *e); // 0..1
// Value of a deterministic LFO shape at a phase (shape 3, random, returns 0).
float drone_lfo_shape(int shape, float phase);
float drone_get_peak(DroneEngine *e); // output peak since last call
// One cycle of a wavetable at a position (0..1), n samples.
void drone_get_wave(int table, float pos, float *out, int n);
// Per-oscillator state of a voice: midi note, gain (0..1), detune in cents.
int drone_get_osc_state(const DroneEngine *e, int voice, float *midi, float *gain, float *cents);
// Current formants of a voice (centre bus).
void drone_get_formants(const DroneEngine *e, int voice, float *hz, float *amp, float *q);
// Semitone offsets (from the key) of a chord in a scale. Returns note count.
int drone_chord_semitones(int scale, int chord, int *out);

#ifdef __cplusplus
}
#endif

#endif
