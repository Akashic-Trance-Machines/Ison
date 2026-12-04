// SPDX-License-Identifier: MPL-2.0
// Ison as a CLAP plugin (clap-wrapper makes the VST3 and the Audio Unit of it): the shared engine (core/), a stereo
// instrument. Its face and its saved state are the macOS app's (macos/, through macos/PluginBridge.swift).
//
// - Every engine parameter is a CLAP parameter: the host automates them, and the knobs follow.
// - A note sets the key (its pitch class), as on the FM-1.
// - The LFO routes, the preset's name and the singers per note travel in the state.
#include <clap/clap.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dronedsp.h"
#include "ison_space.h"

#define EXPORT __attribute__((visibility("default")))

// the Swift side (macos/PluginBridge.swift), main thread
extern void *ison_model_new(void *engine, void *space, void *plugin, void (*set_muted)(void *, int32_t));
extern void ison_model_free(void *model);
extern void *ison_gui_new(void *model);
extern void ison_gui_size(void *view, uint32_t *w, uint32_t *h);
extern void ison_gui_attach(void *view, void *parent);
extern void ison_gui_show(void *view, int32_t show);
extern void ison_gui_free(void *view);
extern long ison_state_save(void *model, void **out);
extern int32_t ison_state_load(void *model, const void *bytes, long n);
extern void ison_param_name(int32_t id, char *buf, uint32_t n);
extern void ison_param_text(int32_t id, double value, char *buf, uint32_t n);

typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    const clap_host_params_t *host_params;
    DroneEngine *eng;
    IsonSpace *space;          // the input reverb: the side chain input through its reverb, added to the drone
    float *zeros;              // (no input connected: silence into the reverb, so its tail rings out)
    void *model;
    void *view;
    float told[DP_COUNT];     // each parameter's value as the host last heard it (from us or from it)
    volatile int32_t muted;   // the FM-1 plays: this output silent
    float gain;               // the output's level now (fades to the muted state)
    double sr;
} Ison;

static const char *const FEATURES[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER,
                                       CLAP_PLUGIN_FEATURE_STEREO, "drone", NULL};

static const clap_plugin_descriptor_t DESC = {
    .clap_version = CLAP_VERSION_INIT,
    .id = "com.akashictrancemachines.ison",
    .name = "Ison",
    .vendor = "Akashic Trance Machines",
    .url = "https://akashic-trance-machines.github.io/Ison/",
    .manual_url = "https://akashic-trance-machines.github.io/Ison/manual/",
    .support_url = "https://github.com/Akashic-Trance-Machines/Ison/issues",
    .version = "1.0.0",
    .description = "A two-voice drone: a swarm and a breathing vowel choir",
    .features = FEATURES,
};

static Ison *self_of(const clap_plugin_t *p) { return (Ison *)p->plugin_data; }

static void set_muted(void *plugin, int32_t on) { ((Ison *)plugin)->muted = on; }

// ---- lifetime ----------------------------------------------------------------------------------------------------

static bool ison_init(const clap_plugin_t *p)
{
    Ison *s = self_of(p);
    s->host_params = (const clap_host_params_t *)s->host->get_extension(s->host, CLAP_EXT_PARAMS);
    s->eng = drone_create(48000.0f);
    s->space = space_create(192000.0f, 48000.0f);
    s->zeros = calloc(8192, sizeof(float));
    if (!s->eng || !s->space || !s->zeros) return false;
    s->model = ison_model_new(s->eng, s->space, s, set_muted); // (it loads the first sound: Monks in a Cave)
    for (int i = 0; i < DP_COUNT; i++) s->told[i] = drone_get_param(s->eng, i);
    s->gain = 1.0f;
    return true;
}

static void ison_destroy(const clap_plugin_t *p)
{
    Ison *s = self_of(p);
    if (s->view) ison_gui_free(s->view);
    if (s->model) ison_model_free(s->model);
    if (s->eng) drone_destroy(s->eng);
    if (s->space) space_destroy(s->space);
    free(s->zeros);
    free(s);
}

static bool ison_activate(const clap_plugin_t *p, double sr, uint32_t min_frames, uint32_t max_frames)
{
    (void)min_frames;
    (void)max_frames;
    Ison *s = self_of(p);
    s->sr = sr;
    drone_set_sample_rate(s->eng, (float)sr); // (not rendering now)
    space_set_rate(s->space, (float)sr);
    drone_prepare(s->eng);
    return true;
}

static void ison_deactivate(const clap_plugin_t *p) { (void)p; }
static bool ison_start_processing(const clap_plugin_t *p) { (void)p; return true; }
static void ison_stop_processing(const clap_plugin_t *p) { (void)p; }
static void ison_reset(const clap_plugin_t *p) { (void)p; }

// ---- events --------------------------------------------------------------------------------------------------------

static void take_event(Ison *s, const clap_event_header_t *h)
{
    if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    switch (h->type) {
    case CLAP_EVENT_PARAM_VALUE: {
        const clap_event_param_value_t *ev = (const clap_event_param_value_t *)h;
        if (ev->param_id < DP_COUNT) {
            drone_set_param(s->eng, (int)ev->param_id, (float)ev->value);
            s->told[ev->param_id] = drone_get_param(s->eng, (int)ev->param_id);
        }
        break;
    }
    case CLAP_EVENT_NOTE_ON: {
        const clap_event_note_t *ev = (const clap_event_note_t *)h;
        if (ev->key >= 0) drone_set_param(s->eng, DP_KEY, (float)(ev->key % 12));
        break;
    }
    case CLAP_EVENT_MIDI: {
        const clap_event_midi_t *ev = (const clap_event_midi_t *)h;
        if ((ev->data[0] & 0xF0) == 0x90 && ev->data[2]) drone_set_param(s->eng, DP_KEY, (float)(ev->data[1] % 12));
        break;
    }
    default:
        break;
    }
}

// what the knobs (or a note) changed since the host last heard: told to it as parameter events
static void tell_host(Ison *s, const clap_output_events_t *out)
{
    for (int i = 0; i < DP_COUNT; i++) {
        float v = drone_get_param(s->eng, i);
        if (v == s->told[i]) continue;
        s->told[i] = v;
        clap_event_param_value_t ev = {
            .header = {.size = sizeof ev, .time = 0, .space_id = CLAP_CORE_EVENT_SPACE_ID,
                       .type = CLAP_EVENT_PARAM_VALUE, .flags = 0},
            .param_id = (clap_id)i, .cookie = NULL, .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
            .value = v,
        };
        out->try_push(out, &ev.header);
    }
}

static clap_process_status ison_process(const clap_plugin_t *p, const clap_process_t *pr)
{
    Ison *s = self_of(p);
    uint32_t n = pr->frames_count, nev = pr->in_events->size(pr->in_events), e = 0, at = 0;
    if (pr->audio_outputs_count < 1 || pr->audio_outputs[0].channel_count < 2) return CLAP_PROCESS_ERROR;
    float *l = pr->audio_outputs[0].data32[0], *r = pr->audio_outputs[0].data32[1];
    // events at their frame: render up to each one, then take it
    while (at < n) {
        uint32_t next = n;
        while (e < nev) {
            const clap_event_header_t *h = pr->in_events->get(pr->in_events, e);
            if (h->time > at) {
                next = h->time < n ? h->time : n;
                break;
            }
            take_event(s, h);
            e++;
        }
        drone_render(s->eng, l + at, r + at, (int)(next - at));
        at = next;
    }
    for (; e < nev; e++) take_event(s, pr->in_events->get(pr->in_events, e));
    // the FM-1 linked and playing: this output fades out (and back in when it is not)
    float want = s->muted ? 0.0f : 1.0f, g = s->gain, step = (float)(1.0 / (0.06 * (s->sr > 0 ? s->sr : 48000)));
    if (g != want || g < 1.0f) {
        for (uint32_t i = 0; i < n; i++) {
            g = g < want ? fminf(want, g + step) : fmaxf(want, g - step);
            l[i] *= g;
            r[i] *= g;
        }
        s->gain = g;
    }
    // the side chain (a flute, a voice) through the input reverb, added; the FM-1 playing the drone mutes only the drone
    const float *inL = s->zeros, *inR = s->zeros;
    if (pr->audio_inputs_count > 0 && pr->audio_inputs[0].channel_count > 0 && pr->audio_inputs[0].data32) {
        inL = pr->audio_inputs[0].data32[0];
        inR = pr->audio_inputs[0].channel_count > 1 ? pr->audio_inputs[0].data32[1] : inL;
    }
    for (uint32_t at = 0; at < n; at += 8192) {
        int k = (int)(n - at < 8192 ? n - at : 8192);
        space_process(s->space, inL == s->zeros ? s->zeros : inL + at, inR == s->zeros ? s->zeros : inR + at, l + at, r + at, k);
    }
    tell_host(s, pr->out_events);
    return CLAP_PROCESS_CONTINUE;
}

// ---- audio and note ports ------------------------------------------------------------------------------------------

static uint32_t ap_count(const clap_plugin_t *p, bool is_input) { (void)p; return 1; }
static bool ap_get(const clap_plugin_t *p, uint32_t i, bool is_input, clap_audio_port_info_t *info)
{
    (void)p;
    if (i != 0) return false;
    if (is_input) { // a side chain: what you play into the input reverb
        info->id = 1;
        snprintf(info->name, sizeof info->name, "Input (flute, voice)");
        info->flags = 0;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    }
    info->id = 0;
    snprintf(info->name, sizeof info->name, "Out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
static const clap_plugin_audio_ports_t AUDIO_PORTS = {ap_count, ap_get};

static uint32_t np_count(const clap_plugin_t *p, bool is_input) { (void)p; return is_input ? 1 : 0; }
static bool np_get(const clap_plugin_t *p, uint32_t i, bool is_input, clap_note_port_info_t *info)
{
    (void)p;
    if (!is_input || i != 0) return false;
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    snprintf(info->name, sizeof info->name, "Key");
    return true;
}
static const clap_plugin_note_ports_t NOTE_PORTS = {np_count, np_get};

// ---- parameters ----------------------------------------------------------------------------------------------------

static uint32_t pm_count(const clap_plugin_t *p) { (void)p; return DP_COUNT; }

static bool pm_info(const clap_plugin_t *p, uint32_t i, clap_param_info_t *info)
{
    Ison *s = self_of(p);
    if (i >= DP_COUNT) return false;
    float lo, hi;
    drone_param_range((int)i, &lo, &hi);
    memset(info, 0, sizeof *info);
    info->id = i;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (drone_param_stepped((int)i) ? CLAP_PARAM_IS_STEPPED : 0);
    info->min_value = lo;
    info->max_value = hi;
    info->default_value = s->eng ? s->told[i] : lo;
    ison_param_name((int32_t)i, info->name, sizeof info->name);
    snprintf(info->module, sizeof info->module,
             i >= DP_VOICE_BASE + DV_COUNT ? "Choir B" : i >= DP_VOICE_BASE ? "Swarm A" : "Global");
    return true;
}

static bool pm_value(const clap_plugin_t *p, clap_id id, double *v)
{
    Ison *s = self_of(p);
    if (id >= DP_COUNT) return false;
    *v = drone_get_param(s->eng, (int)id);
    return true;
}

static bool pm_to_text(const clap_plugin_t *p, clap_id id, double v, char *buf, uint32_t n)
{
    (void)p;
    if (id >= DP_COUNT) return false;
    ison_param_text((int32_t)id, v, buf, n);
    return true;
}

static bool pm_from_text(const clap_plugin_t *p, clap_id id, const char *t, double *v)
{
    (void)p;
    if (id >= DP_COUNT) return false;
    char *end;
    *v = strtod(t, &end);
    return end != t;
}

static void pm_flush(const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out)
{
    Ison *s = self_of(p);
    for (uint32_t i = 0, n = in->size(in); i < n; i++) take_event(s, in->get(in, i));
    tell_host(s, out);
}

static const clap_plugin_params_t PARAMS = {pm_count, pm_info, pm_value, pm_to_text, pm_from_text, pm_flush};

// ---- state ---------------------------------------------------------------------------------------------------------

static bool st_save(const clap_plugin_t *p, const clap_ostream_t *out)
{
    Ison *s = self_of(p);
    void *mem = NULL;
    long n = ison_state_save(s->model, &mem);
    const char *b = mem;
    bool ok = n > 0;
    for (long done = 0; ok && done < n;) {
        int64_t w = out->write(out, b + done, (uint64_t)(n - done));
        if (w <= 0) ok = false;
        else done += w;
    }
    free(mem);
    return ok;
}

static bool st_load(const clap_plugin_t *p, const clap_istream_t *in)
{
    Ison *s = self_of(p);
    size_t cap = 16384, n = 0;
    char *b = malloc(cap);
    if (!b) return false;
    for (;;) {
        if (n == cap) {
            char *nb = realloc(b, cap *= 2);
            if (!nb) {
                free(b);
                return false;
            }
            b = nb;
        }
        int64_t r = in->read(in, b + n, cap - n);
        if (r < 0) {
            free(b);
            return false;
        }
        if (r == 0) break;
        n += (size_t)r;
    }
    bool ok = ison_state_load(s->model, b, (long)n) != 0;
    free(b);
    for (int i = 0; i < DP_COUNT; i++) s->told[i] = drone_get_param(s->eng, i); // (the host knows a state it set)
    if (ok && s->host_params) s->host_params->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
    return ok;
}

static const clap_plugin_state_t STATE = {st_save, st_load};

// ---- the window ----------------------------------------------------------------------------------------------------

static bool gui_supported(const clap_plugin_t *p, const char *api, bool floating)
{
    (void)p;
    return !floating && !strcmp(api, CLAP_WINDOW_API_COCOA);
}
static bool gui_preferred(const clap_plugin_t *p, const char **api, bool *floating)
{
    (void)p;
    *api = CLAP_WINDOW_API_COCOA;
    *floating = false;
    return true;
}
static bool gui_create(const clap_plugin_t *p, const char *api, bool floating)
{
    Ison *s = self_of(p);
    if (!gui_supported(p, api, floating)) return false;
    if (!s->view) s->view = ison_gui_new(s->model);
    return s->view != NULL;
}
static void gui_destroy(const clap_plugin_t *p)
{
    Ison *s = self_of(p);
    if (s->view) ison_gui_free(s->view);
    s->view = NULL;
}
static bool gui_set_scale(const clap_plugin_t *p, double scale) { (void)p; (void)scale; return false; }
static bool gui_get_size(const clap_plugin_t *p, uint32_t *w, uint32_t *h)
{
    Ison *s = self_of(p);
    if (!s->view) return false;
    ison_gui_size(s->view, w, h);
    return true;
}
static bool gui_can_resize(const clap_plugin_t *p) { (void)p; return false; }
static bool gui_resize_hints(const clap_plugin_t *p, clap_gui_resize_hints_t *h) { (void)p; (void)h; return false; }
static bool gui_adjust_size(const clap_plugin_t *p, uint32_t *w, uint32_t *h) { return gui_get_size(p, w, h); }
static bool gui_set_size(const clap_plugin_t *p, uint32_t w, uint32_t h) { (void)p; (void)w; (void)h; return true; }
static bool gui_set_parent(const clap_plugin_t *p, const clap_window_t *w)
{
    Ison *s = self_of(p);
    if (!s->view || !w->cocoa) return false;
    ison_gui_attach(s->view, w->cocoa);
    return true;
}
static bool gui_set_transient(const clap_plugin_t *p, const clap_window_t *w) { (void)p; (void)w; return false; }
static void gui_suggest_title(const clap_plugin_t *p, const char *t) { (void)p; (void)t; }
static bool gui_show(const clap_plugin_t *p)
{
    Ison *s = self_of(p);
    if (s->view) ison_gui_show(s->view, 1);
    return s->view != NULL;
}
static bool gui_hide(const clap_plugin_t *p)
{
    Ison *s = self_of(p);
    if (s->view) ison_gui_show(s->view, 0);
    return s->view != NULL;
}

static const clap_plugin_gui_t GUI = {gui_supported, gui_preferred, gui_create, gui_destroy, gui_set_scale,
                                      gui_get_size, gui_can_resize, gui_resize_hints, gui_adjust_size, gui_set_size,
                                      gui_set_parent, gui_set_transient, gui_suggest_title, gui_show, gui_hide};

// ---- the plugin and its factory ------------------------------------------------------------------------------------

static const void *ison_extension(const clap_plugin_t *p, const char *id)
{
    (void)p;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &AUDIO_PORTS;
    if (!strcmp(id, CLAP_EXT_NOTE_PORTS)) return &NOTE_PORTS;
    if (!strcmp(id, CLAP_EXT_PARAMS)) return &PARAMS;
    if (!strcmp(id, CLAP_EXT_STATE)) return &STATE;
    if (!strcmp(id, CLAP_EXT_GUI)) return &GUI;
    return NULL;
}

static void ison_on_main_thread(const clap_plugin_t *p) { (void)p; }

static const clap_plugin_t *create(const clap_plugin_factory_t *f, const clap_host_t *host, const char *id)
{
    (void)f;
    if (strcmp(id, DESC.id) || !clap_version_is_compatible(host->clap_version)) return NULL;
    Ison *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->host = host;
    s->plugin = (clap_plugin_t){
        .desc = &DESC, .plugin_data = s, .init = ison_init, .destroy = ison_destroy, .activate = ison_activate,
        .deactivate = ison_deactivate, .start_processing = ison_start_processing,
        .stop_processing = ison_stop_processing, .reset = ison_reset, .process = ison_process,
        .get_extension = ison_extension, .on_main_thread = ison_on_main_thread,
    };
    return &s->plugin;
}

static uint32_t factory_count(const clap_plugin_factory_t *f) { (void)f; return 1; }
static const clap_plugin_descriptor_t *factory_desc(const clap_plugin_factory_t *f, uint32_t i)
{
    (void)f;
    return i == 0 ? &DESC : NULL;
}
static const clap_plugin_factory_t FACTORY = {factory_count, factory_desc, create};

static bool entry_init(const char *path) { (void)path; return true; }
static void entry_deinit(void) {}
static const void *entry_factory(const char *id) { return !strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &FACTORY : NULL; }

EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, entry_init, entry_deinit, entry_factory};
