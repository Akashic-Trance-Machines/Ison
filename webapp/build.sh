#!/bin/bash
# Ison in the browser: the shared engine (core/) and the input reverb (core/space.c) as WebAssembly, no JavaScript glue (webapp/ison.wasm). The page and its
# AudioWorklet instantiate it themselves. Needs Emscripten (brew install emscripten).
set -euo pipefail
cd "$(dirname "$0")/.."
FNS='_malloc,_free,_drone_create,_drone_destroy,_drone_set_sample_rate,_drone_idle,_drone_prepare,_drone_set_max_layers,_drone_get_max_layers,_drone_param_range,_drone_param_stepped,_drone_set_param,_drone_get_param,_drone_set_lfo_mod,_drone_get_lfo_mod,_drone_get_effective,_drone_morph,_drone_render,_drone_get_lfo_n,_drone_get_lfo_phase_n,_drone_lfo_shape,_drone_lfo_param,_drone_get_peak,_drone_get_voice_wave,_drone_get_osc_state,_drone_get_osc_pan,_drone_get_osc_breath,_drone_breath_slots,_drone_osc_per_voice,_drone_get_formants,_drone_voice_semitones,_drone_degree_chord_semitones,_drone_triad_quality,_drone_get_seq_step,_drone_get_seq_progress,_drone_preset_count,_drone_preset_name,_drone_preset_get,_drone_migrate,_space_create,_space_set,_space_get,_space_process,_space_input_peak,_space_wet_peak,_space_defaults,_space_time_seconds,_space_predelay_ms,_space_model_name,_space_param_name,_space_shift_name,_space_has_shift'
emcc -O3 -ffast-math -Icore/include core/dronedsp.c core/drone_presets.c core/space.c \
    -DDRONE_MAX_LAYERS=12 -DDRONE_GHOSTS=24 \
    --no-entry -sSTANDALONE_WASM -sEXPORTED_FUNCTIONS="$FNS" -sINITIAL_MEMORY=33554432 -sALLOW_MEMORY_GROWTH=0 \
    -sFILESYSTEM=0 -o webapp/ison.wasm
echo "Built: webapp/ison.wasm ($(wc -c < webapp/ison.wasm | tr -d ' ') B)"
