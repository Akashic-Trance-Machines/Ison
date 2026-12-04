// SPDX-License-Identifier: MPL-2.0
// Ison's input reverb: for what you play over the drone (a flute, a voice), in the Mac app, the plugins and the
// browser. A model, five knobs every model has (TIME, PRE-DELAY, COLOR, MOD, MIX), one of the model's own (PARAM),
// HOLD (the tail held, the input let go) and on / off. Separate from the drone's engine: its own settings, kept apart
// from the drone's presets. The FM-1 has no audio input, so it has no input reverb.
#ifndef ISON_SPACE_H
#define ISON_SPACE_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    SP_ON = 0,      // 0/1 the reverb on (off: the input goes through as it is)
    SP_GAIN,        // 0..1 the input's level: 0.5 is as it comes (0 dB), 1 is +12 dB, 0 silent
    SP_MODEL,       // 0..SPACE_NUM_MODELS-1
    SP_TIME,        // 0..1 the tail's length, over the model's own range
    SP_PREDELAY,    // 0..1 0..500 ms before the reverb (SWELL: how slowly a note swells in, 50 ms .. 3 s)
    SP_COLOR,       // 0..1 dark .. bright, 0.5 flat
    SP_MOD,         // 0..1 how much the tail moves
    SP_MIX,         // 0..1 0 only the input, 0.5 both whole, 1 only the reverb
    SP_PARAM,       // 0..1 the model's own knob (space_param_name)
    SP_HOLD,        // 0/1 the tail held for ever, the input let go of it (it still sounds dry)
    SP_SHIFT,       // SHIMMER and SHIMMER 5TH: how the shimmer is made (SPACE_SHIFT_...)
    SP_COUNT
};

enum { SPACE_ROOM, SPACE_HALL, SPACE_CHURCH, SPACE_PLATE, SPACE_SHIMMER, SPACE_SHIMMER5, SPACE_ETHEREAL, SPACE_BLOOM,
       SPACE_SWELL, SPACE_REVERSE, SPACE_NUM_MODELS };

// The shimmer's modes. OCTAVE: what you play an octave up (two voices a few cents apart), once, into the reverb: it
// does not climb. RISE: an octave up on every pass round the room, so the tail climbs (a high cut in the loop, set by
// COLOR, stops it after an octave or two). UP + DOWN: an octave up and an octave down, once. SHIMMER 5TH adds a fifth
// over what you play, once, in every mode.
enum { SPACE_SHIFT_OCTAVE, SPACE_SHIFT_RISE, SPACE_SHIFT_UPDOWN, SPACE_NUM_SHIFTS };

typedef struct IsonSpace IsonSpace;

// An input reverb for rates up to maxRate (its delay lines are sized for it), running at rate.
IsonSpace *space_create(float maxRate, float rate);
void space_destroy(IsonSpace *s);
// A new rate (<= maxRate), while not processing: the tails start again.
void space_set_rate(IsonSpace *s, float rate);
// Empties every tail (a reset).
void space_clear(IsonSpace *s);

void space_set(IsonSpace *s, int id, float value);
float space_get(const IsonSpace *s, int id);
void space_range(int id, float *lo, float *hi);
int space_stepped(int id);
// The values a new input reverb starts with (SP_COUNT of them): a hall, half wet.
void space_defaults(float *values);
const char *space_model_name(int model);   // "HALL"
const char *space_param_name(int model);   // the PARAM knob's name for a model: "SIZE", "SHIMMER", ...
const char *space_shift_name(int shift);   // "OCTAVE", "RISE", "UP + DOWN"
int space_has_shift(int model);            // 1 for the models SP_SHIFT acts on
// The TIME knob as seconds of tail for the model (for the UI), and PRE-DELAY as milliseconds.
float space_time_seconds(int model, float time);
float space_predelay_ms(int model, float predelay);

// The input (mono: inR 0) through the reverb, ADDED to out (the drone's output, say); a limiter keeps the sum under
// full scale (a gain that moves, not a bent waveform). n frames, any count.
void space_process(IsonSpace *s, const float *inL, const float *inR, float *outL, float *outR, int n);
// The input's peak after GAIN, and the reverb's, since the last call (for meters), 0..1+.
float space_input_peak(IsonSpace *s);
float space_wet_peak(IsonSpace *s);

// The input on its way from one audio thread to another (a Mac's input device to its output): one writer, one reader,
// no locks. Stereo frames; the reader takes what has come and, when more than `lag` frames wait (the devices' clocks
// drift), skips to the newest so the delay stays short.
typedef struct SpaceRing SpaceRing;
SpaceRing *space_ring_create(int frames);
void space_ring_destroy(SpaceRing *r);
void space_ring_write(SpaceRing *r, const float *l, const float *rt, int n);   // rt 0: mono
// Fills n frames; returns n, or 0 for silence (at the start, or after a dropout, until enough is in hand again: the
// writer's largest block, this read and `lag` at least). Never a gap inside a block, never a jump smaller than needed.
int space_ring_read(SpaceRing *r, float *l, float *rt, int n, int lag);
// How it went: the reader's dropouts and jumps since the start, and the writer's largest block (for the UI).
void space_ring_stats(SpaceRing *r, unsigned *dropouts, unsigned *skips, unsigned *chunk);

#ifdef __cplusplus
}
#endif

#endif
