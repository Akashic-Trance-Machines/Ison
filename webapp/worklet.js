// SPDX-License-Identifier: MPL-2.0
// Ison's engine in the browser's audio thread: core/ as WebAssembly (webapp/ison.wasm), rendering 128 frames at a time.
// The page sends parameter changes; ~30 times a second this sends back what the pictures need.
const DP_COUNT = 90, LFOS = 3, VOICE_BASE = 48, DV_COUNT = 21, DV_POS = 5;

class IsonProcessor extends AudioWorkletProcessor {
  constructor(opts) {
    super();
    const o = opts.processorOptions;
    this.x = new WebAssembly.Instance(new WebAssembly.Module(o.bytes), {}).exports;
    const x = this.x;
    if (x._initialize) x._initialize();
    this.e = x.drone_create(sampleRate);
    this.L = x.malloc(128 * 4);
    this.R = x.malloc(128 * 4);
    this.oscs = x.drone_osc_per_voice();
    this.scratch = x.malloc(4096);
    this.wave = x.malloc(64 * 4);
    // the input pedal (core/space.c): the microphone through its reverb, added to the drone
    this.space = x.space_create(sampleRate, sampleRate);
    this.IL = x.malloc(128 * 4);
    this.IR = x.malloc(128 * 4);
    (o.pedal || []).forEach((v, i) => x.space_set(this.space, i, v));
    this.apply(o.state, false);
    x.drone_prepare(this.e);
    this.every = Math.round(sampleRate / 30 / 128);   // blocks between two frames for the page
    this.n = 0;
    this.port.onmessage = (ev) => this.take(ev.data);
    this.port.postMessage({ t: "ready", oscs: this.oscs });
  }

  f32(ptr, n) { return new Float32Array(this.x.memory.buffer, ptr, n); }

  apply(s, morph) {
    const x = this.x, e = this.e;
    if (s.layers) x.drone_set_max_layers(e, s.layers);
    if (morph) {
      const v = x.malloc(DP_COUNT * 4), m = x.malloc(LFOS * DP_COUNT * 4);
      this.f32(v, DP_COUNT).set(s.values);
      this.f32(m, LFOS * DP_COUNT).set(s.mods);
      x.drone_morph(e, v, m, s.secs);
      x.free(v);
      x.free(m);
      return;
    }
    for (let i = 0; i < DP_COUNT; i++) {
      x.drone_set_param(e, i, s.values[i]);
      for (let l = 0; l < LFOS; l++) x.drone_set_lfo_mod(e, l, i, s.mods[l * DP_COUNT + i]);
    }
  }

  take(m) {
    const x = this.x, e = this.e;
    if (m.t === "set") x.drone_set_param(e, m.id, m.v);
    else if (m.t === "mod") x.drone_set_lfo_mod(e, m.lfo, m.id, m.a);
    else if (m.t === "load") this.apply(m.state, m.morph);
    else if (m.t === "layers") x.drone_set_max_layers(e, m.n);
    else if (m.t === "pedal") x.space_set(this.space, m.id, m.v);
  }

  frame() {
    const x = this.x, e = this.e, n = this.oscs, s = this.scratch;
    const out = { t: "frame", values: new Float32Array(DP_COUNT), eff: new Float32Array(DP_COUNT) };
    for (let i = 0; i < DP_COUNT; i++) {
      out.values[i] = x.drone_get_param(e, i);
      out.eff[i] = x.drone_get_effective(e, i);
    }
    out.lfo = [0, 1, 2].map((l) => x.drone_get_lfo_n(e, l));
    out.phase = [0, 1, 2].map((l) => x.drone_get_lfo_phase_n(e, l));
    out.peak = x.drone_get_peak(e);
    out.inPeak = x.space_input_peak(this.space);
    out.wetPeak = x.space_wet_peak(this.space);
    out.step = x.drone_get_seq_step(e);
    out.progress = x.drone_get_seq_progress(e);
    for (const v of [0, 1]) {
      // midi, gain, cents (n each) at s; pan at s + 3n; breath at s + 4n
      x.drone_get_osc_state(e, v, s, s + n * 4, s + n * 8);
      x.drone_get_osc_pan(e, v, s + n * 12);
      const f = this.f32(s, n * 5);
      out["midi" + v] = f.slice(0, n);
      out["gain" + v] = f.slice(n, 2 * n);
      out["pan" + v] = f.slice(3 * n, 4 * n);
      x.drone_get_voice_wave(e, v, out.eff[VOICE_BASE + v * DV_COUNT + DV_POS], this.wave, 64);
      out["wave" + v] = this.f32(this.wave, 64).slice();
      const k = x.drone_voice_semitones(e, v, s + 2048);
      out["semis" + v] = Array.from(new Int32Array(x.memory.buffer, s + 2048, k));
    }
    x.drone_get_osc_breath(e, 1, s);
    out.breath = this.f32(s, n).slice();
    const ns = x.drone_breath_slots(e, 1, s);
    out.slots = Array.from(new Int32Array(x.memory.buffer, s, ns));
    x.drone_get_formants(e, 1, s, s + 32, s + 64);
    out.fhz = this.f32(s, 5).slice();
    out.famp = this.f32(s + 32, 5).slice();
    out.fq = this.f32(s + 64, 5).slice();
    this.port.postMessage(out);
  }

  process(inputs, outputs) {
    const out = outputs[0], x = this.x;
    const inp = inputs[0] || [];
    const frames = out[0].length;
    // a wavetable after a WAVE change, a frame at a time between blocks (the browser gives no other thread)
    if (this.n % 4 === 0) x.drone_idle(this.e, 1);
    for (let at = 0; at < frames; at += 128) {
      const k = Math.min(128, frames - at);
      x.drone_render(this.e, this.L, this.R, k);
      // the microphone (silence when there is none: the pedal's tail rings out)
      const il = this.f32(this.IL, k), ir = this.f32(this.IR, k);
      if (inp.length) {
        il.set(inp[0].subarray(at, at + k));
        ir.set((inp[1] || inp[0]).subarray(at, at + k));
      } else {
        il.fill(0);
        ir.fill(0);
      }
      x.space_process(this.space, this.IL, this.IR, this.L, this.R, k);
      out[0].set(this.f32(this.L, k), at);
      (out[1] || out[0]).set(this.f32(this.R, k), at);
    }
    if (++this.n % this.every === 0) this.frame();
    return true;
  }
}

registerProcessor("ison", IsonProcessor);
