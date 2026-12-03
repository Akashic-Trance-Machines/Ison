// Drone Synth DSP core: two swarm voices (A + B), B with a vowel/formant bank.
// Shared by the macOS app and the M-VAVE FM-1 firmware.
//
// Portable C99, float only (no double), no libm when DRONE_NO_LIBM is set
// (then fastmath.h's fm_* functions are used), all memory in one block.
#ifndef DRONEDSP_H
#define DRONEDSP_H

#include <stddef.h>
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
#define DRONE_MAX_LAYERS 6

// Global parameters
enum {
    DP_KEY = 0,     // 0..11  (C..B)
    DP_SCALE,       // 0..DRONE_NUM_SCALES-1
    DP_LFO_SHAPE,   // 0 sine, 1 breath, 2 shruti, 3 random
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
    DP_WIDTH,       // 0..1 mid/side width of the whole sound
    DP_POWER,       // 0/1
    DP_SHIMMER,     // 0..1 octave-up feedback inside the reverb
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
    DV_STEREO,      // 0..1 each oscillator its own place in the stereo field, drifting slowly
    DV_COUNT
};

enum { DP_COUNT = DP_VOICE_BASE + 2 * DV_COUNT };

// Parameter sets saved by earlier versions (their count), which drone_migrate reads.
#define DRONE_COUNT_V1 54

typedef struct DroneEngine DroneEngine;

// --- memory and lifetime ----------------------------------------------------

// Bytes needed for an engine that will run at sample rates up to maxSampleRate.
size_t drone_mem_size(float maxSampleRate);
// Builds an engine inside mem (8-byte aligned, at least drone_mem_size(maxRate) bytes).
// Returns 0 if the block is too small.
DroneEngine *drone_create_in(void *mem, size_t size, float maxSampleRate, float sampleRate);
// Re-initialises the audio state for a new rate (<= the max rate). Keeps parameters
// and wavetables. Only while not rendering.
void drone_set_sample_rate(DroneEngine *e, float sampleRate);

#ifndef DRONE_NO_MALLOC
DroneEngine *drone_create(float sampleRate); // sized for up to 192 kHz
void drone_destroy(DroneEngine *e);
#endif

// Housekeeping, from the UI thread / main loop (never the audio callback), ~30-60x a second:
// builds wavetables when a voice's WAVE changed. Builds at most maxFrames of the 16 frames
// per call. Returns 1 while there is work left.
int drone_idle(DroneEngine *e, int maxFrames);
// Runs drone_idle until everything is built (at start-up, after loading a patch).
void drone_prepare(DroneEngine *e);
// CPU governor: swarm layers per chord tone, 1..DRONE_MAX_LAYERS (default all).
void drone_set_max_layers(DroneEngine *e, int layers);
int drone_get_max_layers(const DroneEngine *e);

// --- parameters -------------------------------------------------------------

void drone_param_range(int id, float *lo, float *hi);
int drone_param_stepped(int id);
void drone_set_param(DroneEngine *e, int id, float value);
float drone_get_param(const DroneEngine *e, int id);
// LFO amount for a parameter, -1..1 (0 = not routed).
void drone_set_mod(DroneEngine *e, int id, float amount);
float drone_get_mod(const DroneEngine *e, int id);
// Parameter value including LFO modulation (for the UI).
float drone_get_effective(const DroneEngine *e, int id);

// Renders frames of stereo audio (any frame count).
void drone_render(DroneEngine *e, float *left, float *right, int frames);

// --- UI helpers -------------------------------------------------------------

float drone_get_lfo(const DroneEngine *e);        // current LFO value -1..1 (before depth)
float drone_get_lfo_phase(const DroneEngine *e);  // 0..1
float drone_lfo_shape(int shape, float phase);    // a deterministic shape (3, random, returns 0)
float drone_get_peak(DroneEngine *e);             // output peak since the last call
// One cycle of a voice's current wavetable at a position (0..1), n samples (silence while it builds).
void drone_get_voice_wave(const DroneEngine *e, int voice, float pos, float *out, int n);
// Per-oscillator state of a voice: midi note, gain (0..1), detune in cents. Returns the count.
int drone_get_osc_state(const DroneEngine *e, int voice, float *midi, float *gain, float *cents);
// Per-oscillator stereo position of a voice, -1 (left) .. 1 (right).
void drone_get_osc_pan(const DroneEngine *e, int voice, float *pan);
// Current formants of a voice (centre singer).
void drone_get_formants(const DroneEngine *e, int voice, float *hz, float *amp, float *q);
// Semitone offsets (from the key) of a chord in a scale. Returns the note count.
int drone_chord_semitones(int scale, int chord, int *out);

// --- presets (drone_presets.c) ----------------------------------------------

int drone_preset_count(void);
const char *drone_preset_name(int i);
// Fills DP_COUNT values and DP_COUNT LFO amounts.
void drone_preset_get(int i, float *values, float *mods);
// A saved set of n values (mods = 0) or LFO amounts (mods = 1) in this version's layout (DP_COUNT):
// the same count is copied, an earlier version's (DRONE_COUNT_V1) is moved and its new parameters
// get Init's values. Returns 0 for a count it does not know.
int drone_migrate(const float *in, int n, float *out, int mods);

#ifdef __cplusplus
}
#endif

#endif
