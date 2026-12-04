// SPDX-License-Identifier: MPL-2.0
// Ison as an Audio Unit v3, the same as the CLAP plugin (plugin/clap/ison_clap.c) on the same shared engine (core/):
// a stereo instrument whose output is the drone, with a stereo input (a flute, a voice) through the input reverb,
// added to it. Its face, its saved state and its parameters' names are the macOS app's (macos/PluginBridge.swift).
//
// - Every engine parameter is an AU parameter: the host automates them, and the knobs follow.
// - A note sets the key (its pitch class), as on the FM-1.
// - fullState carries the plugins' saved state (JSON: the sound, the LFO routes, the name, the singers per note and
//   the input reverb), so a host's presets and projects keep what the CLAP, VST3 and AUv2 keep.
// - The factory presets are the app's (core/drone_presets.c).
#import "IsonAudioUnit.h"

#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>
#include <math.h>
#include <stdlib.h>

#include "dronedsp.h"
#include "ison_space.h"

// the Swift side (macos/PluginBridge.swift), main thread
extern void *ison_model_new(void *engine, void *space, void *plugin, void (*set_muted)(void *, int32_t));
extern void ison_model_free(void *model);
extern long ison_state_save(void *model, void **out);
extern int32_t ison_state_load(void *model, const void *bytes, long n);
extern void ison_param_name(int32_t id, char *buf, uint32_t n);
extern void ison_param_text(int32_t id, double value, char *buf, uint32_t n);
extern void ison_preset_load(void *model, int32_t index);

#define MAX_RATE 192000.0

// What the render block uses: plain C, never an Objective-C object (nothing retained or locked on the audio thread).
typedef struct {
    DroneEngine *eng;
    IsonSpace *space;          // the input reverb: the input through its reverb, added to the drone
    float told[DP_COUNT];      // each parameter's value as the host last heard it (from us or from it)
    volatile int32_t muted;    // the FM-1 plays: this output silent
    float gain;                // the output's level now (fades to the muted state)
    double sr;
    uint32_t maxFrames;
    int inputOn, inChannels;   // the input bus as the host set it up
    float *mem;                // maxFrames each: zeros, the input (L, R), the output when the host gives no buffers (L, R)
    float *zeros, *inL, *inR, *outL, *outR;
    AudioBufferList *inList;   // (two buffers)
} IsonDSP;

static void set_muted(void *p, int32_t on) { ((IsonDSP *)p)->muted = on; }

static void on_main(dispatch_block_t b)
{
    if ([NSThread isMainThread]) b();
    else dispatch_sync(dispatch_get_main_queue(), b);
}

static NSError *os_error(OSStatus s) { return [NSError errorWithDomain:NSOSStatusErrorDomain code:s userInfo:nil]; }

// an event from the host, at its frame (the audio thread)
static void take_event(IsonDSP *d, const AURenderEvent *ev)
{
    switch (ev->head.eventType) {
    case AURenderEventParameter:
    case AURenderEventParameterRamp: { // (a ramp: its end value at once, the engine glides on its own)
        AUParameterAddress a = ev->parameter.parameterAddress;
        if (a < DP_COUNT) {
            drone_set_param(d->eng, (int)a, ev->parameter.value);
            d->told[a] = drone_get_param(d->eng, (int)a);
        }
        break;
    }
    case AURenderEventMIDI: {
        const uint8_t *m = ev->MIDI.data;
        if (ev->MIDI.length >= 3 && (m[0] & 0xF0) == 0x90 && m[2]) drone_set_param(d->eng, DP_KEY, (float)(m[1] % 12));
        break;
    }
    default:
        break;
    }
}

@implementation IsonAudioUnit {
    IsonDSP *_d;
    void *_model;
    AUAudioUnitBusArray *_inputs, *_outputs;
    AUParameterTree *_tree;
    NSArray<AUParameter *> *_params;
    NSArray<AUAudioUnitPreset *> *_factoryPresets;
    AUAudioUnitPreset *_preset;
    AUInternalRenderBlock _render;
    NSTimer *_tellTimer;
}

- (void *)model { return _model; }

- (instancetype)initWithComponentDescription:(AudioComponentDescription)desc
                                     options:(AudioComponentInstantiationOptions)options
                                       error:(NSError **)outError
{
    self = [super initWithComponentDescription:desc options:options error:outError];
    if (!self) return nil;

    IsonDSP *d = calloc(1, sizeof *d);
    if (!d) return nil;
    _d = d;
    d->eng = drone_create(48000.0f);
    d->space = space_create((float)MAX_RATE, 48000.0f);
    d->inList = calloc(1, offsetof(AudioBufferList, mBuffers) + 2 * sizeof(AudioBuffer));
    d->gain = 1.0f;
    d->sr = 48000.0;
    if (!d->eng || !d->space || !d->inList) {
        if (outError) *outError = os_error(kAudioUnitErr_FailedInitialization);
        return nil;
    }
    __block void *model = NULL;
    on_main(^{ model = ison_model_new(d->eng, d->space, d, set_muted); }); // (it loads the first sound: Monks in a Cave)
    _model = model;
    for (int i = 0; i < DP_COUNT; i++) d->told[i] = drone_get_param(d->eng, i);

    // the busses: the drone out; the side chain (a flute, a voice) in, through the input reverb
    AVAudioFormat *fmt = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:2];
    AUAudioUnitBus *out = [[AUAudioUnitBus alloc] initWithFormat:fmt error:outError];
    AUAudioUnitBus *in = [[AUAudioUnitBus alloc] initWithFormat:fmt error:outError];
    if (!out || !in) return nil;
    out.name = @"Out";
    out.maximumChannelCount = 2;
    in.name = @"Input (flute, voice)";
    in.maximumChannelCount = 2;
    _outputs = [[AUAudioUnitBusArray alloc] initWithAudioUnit:self busType:AUAudioUnitBusTypeOutput busses:@[out]];
    _inputs = [[AUAudioUnitBusArray alloc] initWithAudioUnit:self busType:AUAudioUnitBusTypeInput busses:@[in]];

    [self makeParameters];

    NSMutableArray<AUAudioUnitPreset *> *presets = [NSMutableArray array];
    for (int i = 0; i < drone_preset_count(); i++) {
        AUAudioUnitPreset *p = [AUAudioUnitPreset new];
        p.number = i;
        p.name = @(drone_preset_name(i));
        [presets addObject:p];
    }
    _factoryPresets = presets;
    _preset = presets.count > 1 ? presets[1] : nil;

    self.maximumFramesToRender = 4096;
    _render = [self makeRenderBlock];

    // what the knobs (or a note) changed since the host last heard: told to it, 20 times a second
    __weak IsonAudioUnit *weakSelf = self;
    on_main(^{
        NSTimer *t = [NSTimer timerWithTimeInterval:1.0 / 20.0 repeats:YES block:^(NSTimer *timer) {
            (void)timer;
            [weakSelf tellHost];
        }];
        [[NSRunLoop mainRunLoop] addTimer:t forMode:NSRunLoopCommonModes];
        self->_tellTimer = t;
    });
    return self;
}

- (void)dealloc
{
    // the model first (its timer reads the engine), then the engine, on the main thread as the model wants
    IsonDSP *d = _d;
    void *model = _model;
    NSTimer *t = _tellTimer;
    dispatch_block_t bye = ^{
        [t invalidate];
        if (model) ison_model_free(model);
        if (!d) return;
        if (d->eng) drone_destroy(d->eng);
        if (d->space) space_destroy(d->space);
        free(d->mem);
        free(d->inList);
        free(d);
    };
    if ([NSThread isMainThread]) bye();
    else dispatch_async(dispatch_get_main_queue(), bye);
}

// ---- parameters ----------------------------------------------------------------------------------------------------

- (void)makeParameters
{
    IsonDSP *d = _d;
    NSMutableArray<AUParameter *> *all = [NSMutableArray array];
    for (int i = 0; i < DP_COUNT; i++) {
        float lo, hi;
        drone_param_range(i, &lo, &hi);
        char name[128];
        ison_param_name(i, name, sizeof name);
        AUParameter *p = [AUParameterTree
            createParameterWithIdentifier:[NSString stringWithFormat:@"p%d", i]
                                     name:@(name)
                                  address:(AUParameterAddress)i
                                      min:lo
                                      max:hi
                                     unit:drone_param_stepped(i) ? kAudioUnitParameterUnit_Indexed : kAudioUnitParameterUnit_Generic
                                 unitName:nil
                                    flags:kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable
                             valueStrings:nil
                      dependentParameters:nil];
        p.value = drone_get_param(d->eng, i); // (what a host sees first, before any change)
        [all addObject:p];
    }
    _params = all;
    // one flat list, the CLAP's order (the names say the voice: "A · ...", "B · ..."). The address is the CLAP's id;
    // a host that sees the unit as an AUv2 gets ids macOS derives from the identifiers ("p0", ...): keep them as they
    // are, or its automation is lost.
    _tree = [AUParameterTree createTreeWithChildren:all];
    _tree.implementorValueObserver = ^(AUParameter *p, AUValue v) {
        int a = (int)p.address;
        // (the value the engine has already, when we told the host about it: setting it again would end a morph)
        if (drone_get_param(d->eng, a) != v) drone_set_param(d->eng, a, v);
        d->told[a] = drone_get_param(d->eng, a);
    };
    _tree.implementorValueProvider = ^AUValue(AUParameter *p) { return drone_get_param(d->eng, (int)p.address); };
    _tree.implementorStringFromValueCallback = ^NSString *(AUParameter *p, const AUValue *v) {
        char buf[64];
        ison_param_text((int32_t)p.address, v ? *v : drone_get_param(d->eng, (int)p.address), buf, sizeof buf);
        return @(buf);
    };
    _tree.implementorValueFromStringCallback = ^AUValue(AUParameter *p, NSString *s) {
        (void)p;
        return s.floatValue;
    };
}

- (AUParameterTree *)parameterTree { return _tree; }

- (void)tellHost
{
    IsonDSP *d = _d;
    for (int i = 0; i < DP_COUNT; i++) {
        float v = drone_get_param(d->eng, i);
        if (v == d->told[i]) continue;
        d->told[i] = v;
        [_params[i] setValue:v originator:nil];
    }
}

// a whole new sound (a state, a preset): the host knows it already, and is told that every value may have moved
- (void)tookSound
{
    for (int i = 0; i < DP_COUNT; i++) _d->told[i] = drone_get_param(_d->eng, i);
    [self willChangeValueForKey:@"allParameterValues"];
    [self didChangeValueForKey:@"allParameterValues"];
}

// ---- state and presets ---------------------------------------------------------------------------------------------

- (NSDictionary<NSString *, id> *)fullState
{
    NSMutableDictionary<NSString *, id> *s = [NSMutableDictionary dictionaryWithDictionary:[super fullState] ?: @{}];
    __block NSData *data = nil;
    void *model = _model;
    on_main(^{
        void *mem = NULL;
        long n = ison_state_save(model, &mem);
        if (n > 0) data = [NSData dataWithBytesNoCopy:mem length:(NSUInteger)n freeWhenDone:YES];
        else free(mem);
    });
    if (data) s[@"ison"] = data;
    return s;
}

- (void)setFullState:(NSDictionary<NSString *, id> *)state
{
    NSData *data = state[@"ison"];
    if (![data isKindOfClass:[NSData class]]) {
        [super setFullState:state];
        return;
    }
    void *model = _model;
    on_main(^{ ison_state_load(model, data.bytes, (long)data.length); });
    [self tookSound];
}

- (NSArray<AUAudioUnitPreset *> *)factoryPresets { return _factoryPresets; }
- (BOOL)supportsUserPresets { return YES; }
- (AUAudioUnitPreset *)currentPreset { return _preset; }

- (void)setCurrentPreset:(AUAudioUnitPreset *)preset
{
    if (!preset) return;
    if (preset.number >= 0) {
        if (preset.number >= (NSInteger)_factoryPresets.count) return;
        void *model = _model;
        int32_t n = (int32_t)preset.number;
        on_main(^{ ison_preset_load(model, n); });
        [self tookSound];
        _preset = preset;
    } else { // a user preset the host saved (our fullState)
        NSDictionary<NSString *, id> *s = [self presetStateFor:preset error:nil];
        if (!s) return;
        self.fullState = s;
        _preset = preset;
    }
}

// ---- busses and rendering ------------------------------------------------------------------------------------------

- (AUAudioUnitBusArray *)inputBusses { return _inputs; }
- (AUAudioUnitBusArray *)outputBusses { return _outputs; }
- (NSArray<NSNumber *> *)channelCapabilities { return @[@2, @2, @1, @2]; } // (stereo out; a stereo or mono input)
- (BOOL)canProcessInPlace { return NO; }

// 32-bit float, one buffer per channel; the output stereo, the input stereo or mono; one rate the engine can run at
- (BOOL)shouldChangeToFormat:(AVAudioFormat *)format forBus:(AUAudioUnitBus *)bus
{
    if (format.commonFormat != AVAudioPCMFormatFloat32 || format.interleaved) return NO;
    if (format.sampleRate <= 0 || format.sampleRate > MAX_RATE) return NO;
    AVAudioChannelCount n = format.channelCount;
    return bus.busType == AUAudioUnitBusTypeOutput ? n == 2 : (n == 1 || n == 2);
}

- (BOOL)allocateRenderResourcesAndReturnError:(NSError **)outError
{
    if (![super allocateRenderResourcesAndReturnError:outError]) return NO;
    IsonDSP *d = _d;
    AVAudioFormat *of = _outputs[0].format, *inf = _inputs[0].format;
    double sr = of.sampleRate;
    if (of.channelCount != 2 || sr <= 0 || sr > MAX_RATE || (_inputs[0].enabled && inf.sampleRate != sr)) {
        if (outError) *outError = os_error(kAudioUnitErr_FormatNotSupported);
        return NO;
    }
    uint32_t n = self.maximumFramesToRender;
    float *mem = calloc((size_t)n * 5, sizeof(float));
    if (!mem) {
        if (outError) *outError = os_error(kAudioUnitErr_FailedInitialization);
        return NO;
    }
    free(d->mem);
    d->mem = mem;
    d->zeros = mem;
    d->inL = mem + n;
    d->inR = mem + 2 * n;
    d->outL = mem + 3 * n;
    d->outR = mem + 4 * n;
    d->maxFrames = n;
    d->sr = sr;
    d->inputOn = _inputs[0].enabled;
    d->inChannels = (int)MIN(2u, MAX(1u, inf.channelCount));
    // a new rate (not rendering now); the wavetables are built here, where the model's timer builds them too
    on_main(^{
        drone_set_sample_rate(d->eng, (float)sr);
        space_set_rate(d->space, (float)sr);
        drone_prepare(d->eng);
    });
    return YES;
}

- (AUInternalRenderBlock)internalRenderBlock { return _render; }

- (AUInternalRenderBlock)makeRenderBlock
{
    IsonDSP *d = _d;
    return ^AUAudioUnitStatus(AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts, AUAudioFrameCount n,
                              NSInteger bus, AudioBufferList *out, const AURenderEvent *ev,
                              AURenderPullInputBlock pullInput) {
        (void)flags;
        (void)bus;
        if (n > d->maxFrames || !d->mem) return kAudioUnitErr_TooManyFramesToProcess;
        if (out->mNumberBuffers < 1) return kAudioUnitErr_FormatNotSupported;

        // the input first (into our own buffers, or the host's)
        const float *inL = d->zeros, *inR = d->zeros;
        if (pullInput && d->inputOn) {
            AudioBufferList *il = d->inList;
            il->mNumberBuffers = (UInt32)d->inChannels;
            for (int c = 0; c < d->inChannels; c++) {
                il->mBuffers[c].mNumberChannels = 1;
                il->mBuffers[c].mDataByteSize = n * sizeof(float);
                il->mBuffers[c].mData = c ? d->inR : d->inL;
            }
            AudioUnitRenderActionFlags f = 0;
            if (pullInput(&f, ts, n, 0, il) == noErr && il->mBuffers[0].mData) {
                inL = il->mBuffers[0].mData;
                inR = d->inChannels > 1 && il->mBuffers[1].mData ? il->mBuffers[1].mData : NULL; // (NULL: mono)
            }
        }

        // the output: the host's buffers, or ours
        AudioBuffer *bl = &out->mBuffers[0], *br = out->mNumberBuffers > 1 ? &out->mBuffers[1] : NULL;
        if (!bl->mData) bl->mData = d->outL;
        if (br && !br->mData) br->mData = d->outR;
        bl->mDataByteSize = n * sizeof(float);
        if (br) br->mDataByteSize = n * sizeof(float);
        float *l = bl->mData, *r = br ? br->mData : d->outR;

        // events at their frame: render up to each one, then take it
        AUEventSampleTime start = (AUEventSampleTime)ts->mSampleTime;
        uint32_t at = 0;
        while (at < n) {
            uint32_t next = n;
            while (ev) {
                AUEventSampleTime t = ev->head.eventSampleTime - start;
                if (t > (AUEventSampleTime)at) {
                    next = t < (AUEventSampleTime)n ? (uint32_t)t : n;
                    break;
                }
                take_event(d, ev);
                ev = ev->head.next;
            }
            drone_render(d->eng, l + at, r + at, (int)(next - at));
            at = next;
        }
        for (; ev; ev = ev->head.next) take_event(d, ev);

        // the FM-1 linked and playing: this output fades out (and back in when it is not)
        float want = d->muted ? 0.0f : 1.0f, g = d->gain, step = (float)(1.0 / (0.06 * d->sr));
        if (g != want || g < 1.0f) {
            for (uint32_t i = 0; i < n; i++) {
                g = g < want ? fminf(want, g + step) : fmaxf(want, g - step);
                l[i] *= g;
                r[i] *= g;
            }
            d->gain = g;
        }
        // the input through the input reverb, added; the FM-1 playing the drone mutes only the drone
        space_process(d->space, inL, inR, l, r, (int)n);
        if (!br) // (a mono output: both sides in one)
            for (uint32_t i = 0; i < n; i++) l[i] = 0.5f * (l[i] + r[i]);
        return noErr;
    };
}

@end
