// SPDX-License-Identifier: MPL-2.0
// Ison in the browser: the page. The engine (ison.wasm, core/) renders in an AudioWorklet (worklet.js); a second copy
// here answers what the page asks (presets, ranges, chords). Phone first: one module at a time under a row of tabs.

// ---- the engine's parameter ids (core/include/dronedsp.h) ---------------------------------------------------------
const DP = { KEY: 0, SCALE: 1, LFO1_SHAPE: 2, LFO1_SPEED: 3, LFO1_DEPTH: 4, REVERB: 5, VOLUME: 6, SPEED: 7, TUNE: 8,
  JUST: 9, GLIDE: 10, DECAY: 11, SIZE: 12, AIR: 13, WIDTH: 14, POWER: 15, SHIMMER: 16, LFO2_SHAPE: 17, LFO2_SPEED: 18,
  LFO2_DEPTH: 19, LFO3_SHAPE: 20, LFO3_SPEED: 21, LFO3_DEPTH: 22, SEQ_ON: 23, BPM: 24, BEATS: 25, LEN: 26,
  DEG0: 27, OCT0: 35, BREATHE: 43, PHRASE: 44, VARIETY: 45, INHALE: 46, ATONCE: 47 };
const COUNT = 90, LFOS = 3, BASE = 48, DVN = 21;
const DV = { CHORD: 0, OCT: 1, SPREAD: 2, FLUTTER: 3, WAVE: 4, POS: 5, SWARM: 6, DETUNE: 7, LPF: 8, RES: 9, DRIVE: 10,
  VOL: 11, CHORUS: 12, VOWEL_ON: 13, VOWEL1: 14, VOWEL2: 15, VMIX: 16, VRES: 17, LOWS: 18, STEREO: 19, FOLLOW: 20 };
const V = (voice, d) => BASE + voice * DVN + d;
const LFO_IDS = [[DP.LFO1_SHAPE, DP.LFO1_SPEED, DP.LFO1_DEPTH], [DP.LFO2_SHAPE, DP.LFO2_SPEED, DP.LFO2_DEPTH],
  [DP.LFO3_SHAPE, DP.LFO3_SPEED, DP.LFO3_DEPTH]];

const NOTES = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"];
const SCALES = ["Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Harm. Minor", "Bhairav", "Hijaz", "Todi"];
const CHORDS = ["Unison", "Octave", "Fifth", "Fifth + 8va", "Triad", "Sus2", "Sus4", "Sixth", "Seventh", "7 Sus4",
  "Add9", "Ninth", "Quartal"];
const WAVES = ["Classic", "Organ", "Vox", "Reed", "Glass"];
const VOWELS = ["A", "E", "I", "O", "U", "Ø", "Y", "Ɔ", "M"];
const VOWEL_WORDS = ["ah", "eh", "ee", "oh", "oo", "eu", "uu", "aw", "hum"];
const SHAPES = ["Sine", "Breath", "Shruti", "Drift", "Random"];
const ROMANS = ["I", "II", "III", "IV", "V", "VI", "VII"];
const PATTERNS = [[0, 3, 4, 5], [0, 4, 5, 3], [5, 3, 0, 4], [1, 4, 0], [0, 5, 2, 6], [0, 3], [0, 6, 5, 4], [0]];
const LFO_COL = ["--l1", "--l2", "--l3"];

// ---- the page's copy of the engine -------------------------------------------------------------------------------
const bytes = await (await fetch("ison.wasm")).arrayBuffer();
const X = (await WebAssembly.instantiate(bytes, {})).instance.exports;
if (X._initialize) X._initialize();
const tmp = X.malloc(4096);
const f32 = (p, n) => new Float32Array(X.memory.buffer, p, n);
const i32 = (p, n) => new Int32Array(X.memory.buffer, p, n);
const RANGE = [...Array(COUNT)].map((_, i) => { X.drone_param_range(i, tmp, tmp + 4); return [...f32(tmp, 2)]; });
const STEPPED = [...Array(COUNT)].map((_, i) => !!X.drone_param_stepped(i));
const cstr = (p) => { const b = new Uint8Array(X.memory.buffer); let s = ""; while (b[p]) s += String.fromCharCode(b[p++]); return s; };
const FACTORY = [...Array(X.drone_preset_count())].map((_, i) => {
  const v = X.malloc(COUNT * 4), m = X.malloc(LFOS * COUNT * 4);
  X.drone_preset_get(i, v, m);
  const p = { name: cstr(X.drone_preset_name(i)), values: Array.from(f32(v, COUNT)), mods: Array.from(f32(m, LFOS * COUNT)) };
  X.free(v); X.free(m);
  return p;
});
const DEFAULTS = FACTORY[0].values;
function degreeSemis(scale, chord, degree) {
  const n = X.drone_degree_chord_semitones(scale, chord, degree, tmp);
  return Array.from(i32(tmp, n));
}
function roman(scale, d) {
  const q = X.drone_triad_quality(scale, d);
  return q === 1 ? ROMANS[d].toLowerCase() : q === 2 ? ROMANS[d].toLowerCase() + "°" : q === 3 ? ROMANS[d] + "+" : ROMANS[d];
}
const noteNames = (key, semis) => [...new Set(semis.map((s) => ((key + s) % 12 + 12) % 12))].map((p) => NOTES[p]).join(" ");

// ---- the sound as it is now (kept in this browser) ----------------------------------------------------------------
const S = { values: new Float32Array(COUNT), mods: new Float32Array(LFOS * COUNT), name: "", layers: 6 };
let userPresets = [];
try { userPresets = JSON.parse(localStorage.getItem("ison-presets") || "[]"); } catch (_) {}
function loadInto(p, name) {
  S.values.set(p.values.length === COUNT ? p.values : DEFAULTS);
  S.mods.set(p.mods.length === LFOS * COUNT ? p.mods : new Array(LFOS * COUNT).fill(0));
  S.name = name;
}
try {
  const saved = JSON.parse(localStorage.getItem("ison-web") || "null");
  if (saved && saved.values.length === COUNT) { loadInto(saved, saved.name); S.layers = saved.layers || 6; }
  else loadInto(FACTORY[1], FACTORY[1].name);
} catch (_) { loadInto(FACTORY[1], FACTORY[1].name); }
S.values[DP.POWER] = 0; // (the drone starts when it is asked to)
// the input fx (core/space.c), kept apart from the drone's presets
const SP = { ON: 0, GAIN: 1, MODEL: 2, TIME: 3, PREDELAY: 4, COLOR: 5, MOD: 6, MIX: 7, PARAM: 8, HOLD: 9, SHIFT: 10, COUNT: 11 };
const SP_DEF = (() => { X.space_defaults(tmp); return Array.from(f32(tmp, SP.COUNT)); })();
const SP_MODELS = [...Array(10)].map((_, i) => cstr(X.space_model_name(i)));
const SP_PARAMS = [...Array(10)].map((_, i) => cstr(X.space_param_name(i)));
const SP_SHIFTS = [...Array(3)].map((_, i) => cstr(X.space_shift_name(i)));
const SP_ABOUT = ["A small room, close around you.", "A concert hall: an even, open tail.",
  "Stone and height: a pause, then a long dark tail.", "A bright, dense plate. LOW CUT keeps the low end clear.",
  "Your notes an octave up in the tail. Rise: it climbs as it rings.", "A fifth over your notes, and the octave. Rise: the octave climbs.",
  "A long tail that drifts and wavers. MOD RATE sets how fast.", "The tail blooms slowly after the note.",
  "Each new note swells in from silence, then rings.", "The tail played backwards, rising into the next note."];
let fx = SP_DEF.slice();
try { const p = JSON.parse(localStorage.getItem("ison-input-reverb") || "null"); if (p && p.length >= SP.SHIFT && p.length <= SP.COUNT) fx = p.concat(SP_DEF.slice(p.length)); } catch (_) {}
fx[SP.HOLD] = 0;
let saveTimer = 0;
function persist() {
  clearTimeout(saveTimer);
  saveTimer = setTimeout(() => {
    try { localStorage.setItem("ison-web", JSON.stringify({ values: Array.from(S.values), mods: Array.from(S.mods), name: S.name, layers: S.layers })); } catch (_) {}
  }, 400);
}

// ---- audio ---------------------------------------------------------------------------------------------------------
let ctx = null, node = null, F = null;
const send = (m) => node && node.port.postMessage(m);
async function startAudio() {
  if (ctx) { if (ctx.state !== "running") await ctx.resume(); return; }
  try { if (navigator.audioSession) navigator.audioSession.type = "playback"; } catch (_) {}   // (iPhone: sound with the ring switch off)
  ctx = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: "playback" });
  await ctx.audioWorklet.addModule("worklet.js");
  node = new AudioWorkletNode(ctx, "ison", { numberOfInputs: 1, outputChannelCount: [2],
    processorOptions: { bytes, inputFx: fx, state: { values: S.values, mods: S.mods, layers: S.layers } } });
  node.port.onmessage = (ev) => { if (ev.data.t === "frame") takeFrame(ev.data); };
  node.connect(ctx.destination);
  if (ctx.state !== "running") await ctx.resume();
}
let wake = null;
async function keepAwake(on) {
  try {
    if (on && !wake && navigator.wakeLock && localStorage.getItem("ison-awake") !== "0") wake = await navigator.wakeLock.request("screen");
    if (!on && wake) { await wake.release(); wake = null; }
  } catch (_) {}
}
document.addEventListener("visibilitychange", () => { if (document.visibilityState === "visible" && S.values[DP.POWER] > 0.5) keepAwake(true); });

// ---- parameters: set one, and everything that shows it follows -----------------------------------------------------
const watchers = new Map();   // id -> [fn]
const watch = (id, fn) => { if (!watchers.has(id)) watchers.set(id, []); watchers.get(id).push(fn); };
const changed = (id) => (watchers.get(id) || []).forEach((f) => f());
const changedMods = () => modWatchers.forEach((f) => f());
const modWatchers = [];
function clampTo(id, v) {
  const [lo, hi] = RANGE[id];
  v = Math.min(hi, Math.max(lo, v));
  return STEPPED[id] ? Math.round(v) : v;
}
function set(id, v) {
  v = clampTo(id, v);
  if (S.values[id] === v) return;
  S.values[id] = v;
  send({ t: "set", id, v });
  changed(id);
  persist();
}
function setMod(lfo, id, a) {
  a = Math.max(-1, Math.min(1, a));
  if (Math.abs(a) < 0.02) a = 0;
  S.mods[lfo * COUNT + id] = a;
  send({ t: "mod", lfo, id, a });
  changed(id);
  changedMods();
  persist();
}
function loadPreset(p, name) {
  const power = S.values[DP.POWER];
  loadInto(p, name);
  S.values[DP.POWER] = power;
  send({ t: "load", morph: true, state: { values: S.values, mods: S.mods, secs: Math.max(0.05, S.values[DP.GLIDE]) } });
  for (let i = 0; i < COUNT; i++) changed(i);
  changedMods();
  $("presetName").textContent = name;
  persist();
}
function takeFrame(f) {
  F = f;
  inHist.push(f.inPeak); wetHist.push(f.wetPeak);
  if (inHist.length > 200) { inHist.shift(); wetHist.shift(); }
  // a morph, the sequencer: the engine's values move on their own; the knobs follow
  for (let i = 0; i < COUNT; i++) {
    if (i === DP.POWER) continue;
    if (Math.abs(f.values[i] - S.values[i]) > 1e-6) { S.values[i] = f.values[i]; changed(i); }
  }
  const peak = f.peak, m = $("meter");
  meterLevel = Math.max(peak, meterLevel * 0.86);
  m.style.height = Math.min(100, Math.sqrt(meterLevel) * 110) + "%";
}
let meterLevel = 0;

// ---- formatting ----------------------------------------------------------------------------------------------------
const pct = (x) => Math.round(x * 100) + "";
const hz = (f) => (f >= 1000 ? (f / 1000).toFixed(1) + "k" : Math.round(f) + "");
function fmt(id, v) {
  if (id === DP.KEY) return NOTES[Math.round(v)];
  if (id === DP.SCALE) return SCALES[Math.round(v)];
  if (id === DP.TUNE) return v.toFixed(1) + " Hz";
  if (id === DP.GLIDE) return v.toFixed(1) + " s";
  if (id === DP.DECAY) return Math.round(2 * Math.pow(20, v)) + " s";
  if (id === DP.SIZE) { const p = Math.round((Math.pow(2, (v - 0.5) * 0.9) - 1) * 100); return (p > 0 ? "+" : "") + p + "%"; }
  if (id === DP.BPM) return Math.round(v) + "";
  if (id === DP.BEATS || id === DP.LEN) return Math.round(v) + "";
  if (id === DP.PHRASE) return Math.round(v) + " s";
  if (id === DP.INHALE) return v.toFixed(1) + " s";
  if (LFO_IDS.some((l) => l[1] === id)) { const f = 0.02 * Math.pow(2, v * 9); return f < 1 ? (1 / f).toFixed(1) + " s" : f.toFixed(1) + " Hz"; }
  if (LFO_IDS.some((l) => l[0] === id)) return SHAPES[Math.round(v)];
  if (id >= BASE) {
    const d = (id - BASE) % DVN;
    if (d === DV.LPF) return hz(30 * Math.pow(2, v * 9.4));
    if (d === DV.LOWS) return hz(20 * Math.pow(25, v)) + " Hz";
    if (d === DV.OCT) return (v > 0 ? "+" : "") + Math.round(v);
    if (d === DV.CHORD) return CHORDS[Math.round(v)];
    if (d === DV.WAVE) return WAVES[Math.round(v)];
    if (d === DV.VOWEL1 || d === DV.VOWEL2) return VOWELS[Math.round(v)];
  }
  return pct(v);
}
function paramName(id) {
  if (id >= BASE) {
    const v = Math.floor((id - BASE) / DVN), d = (id - BASE) % DVN;
    const n = ["Chord", "Octave", "Spread", "Flutter", "Wave", "Position", v ? "Choir" : "Swarm", "Detune", "LPF",
      "Resonance", "Drive", "Volume", "Chorus", "Vowel on", "Vowel 1", "Vowel 2", "Vowel mix", "Vowel res", "Lows", "Stereo", "Follow"][d];
    return (v ? "B · " : "A · ") + n;
  }
  if (id >= DP.BREATHE) return ["Breathe", "Breath phrase", "Breath variety", "Inhale", "Breathing at once"][id - DP.BREATHE];
  return ["Key", "Scale", "LFO 1 shape", "LFO 1 rate", "LFO 1 depth", "Reverb", "Volume", "Motion", "A4", "Just",
    "Glide", "Decay", "Size", "Air", "Width", "Power", "Shimmer", "LFO 2 shape", "LFO 2 rate", "LFO 2 depth",
    "LFO 3 shape", "LFO 3 rate", "LFO 3 depth", "Seq on", "BPM", "Beats", "Length"][id] || "?";
}
const DESTS = [DP.SIZE, DP.REVERB, DP.SHIMMER, DP.DECAY, DP.WIDTH, DP.SPEED, DP.AIR, DP.BREATHE, DP.PHRASE,
  DP.LFO1_SPEED, DP.LFO1_DEPTH, DP.LFO2_SPEED, DP.LFO2_DEPTH, DP.LFO3_SPEED, DP.LFO3_DEPTH, DP.BPM,
  ...[0, 1].flatMap((v) => [DV.POS, DV.SWARM, DV.DETUNE, DV.FLUTTER, DV.SPREAD, DV.STEREO, DV.LPF, DV.RES, DV.DRIVE,
    DV.VOL, DV.CHORUS, DV.VMIX, DV.VRES, DV.LOWS].map((d) => V(v, d)))];

// ---- small helpers -------------------------------------------------------------------------------------------------
const $ = (id) => document.getElementById(id);
function el(tag, attrs = {}, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k === "class") e.className = v;
    else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (k === "style") e.style.cssText = v;
    else e.setAttribute(k, v);
  }
  for (const k of kids) if (k != null) e.append(k);
  return e;
}
const css = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

// ---- the sheet (pickers, menus, settings) --------------------------------------------------------------------------
function sheet(title, body) {
  $("sheetTitle").textContent = title;
  $("sheetBody").replaceChildren(body);
  $("sheet").hidden = false;
}
const closeSheet = () => { $("sheet").hidden = true; };
$("sheetClose").onclick = closeSheet;
$("sheet").onclick = (e) => { if (e.target === $("sheet")) closeSheet(); };
function pick(title, options, current, choose) {
  sheet(title, el("div", { class: "list" }, ...options.map((o, i) =>
    el("button", { class: i === current ? "on" : "", onclick: () => { choose(i); closeSheet(); } }, o))));
}

// ---- knobs ---------------------------------------------------------------------------------------------------------
const ARC0 = 135, ARC = 270;
function arcPath(r, a0, a1) {
  const p = (a) => [Math.cos((a * Math.PI) / 180) * r, Math.sin((a * Math.PI) / 180) * r];
  if (a1 < a0) [a0, a1] = [a1, a0];
  const [x0, y0] = p(a0), [x1, y1] = p(a1);
  return `M${x0.toFixed(2)} ${y0.toFixed(2)} A${r} ${r} 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${x1.toFixed(2)} ${y1.toFixed(2)}`;
}
function knob(id, name, color = "--b") {
  const [lo, hi] = RANGE[id];
  const ns = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(ns, "svg");
  svg.setAttribute("viewBox", "-31 -31 62 62");
  svg.innerHTML = `<path class="tr" fill="none" stroke-width="3.5" stroke-linecap="round"/>
    <path class="va" fill="none" stroke-width="3.5" stroke-linecap="round"/>
    <g class="rings"></g>
    <circle r="15" class="body"/><line class="ptr" x1="0" y1="0" x2="0" y2="-12" stroke-width="3" stroke-linecap="round"/>
    <circle class="dot" r="2.6"/>`;
  const valEl = el("div", { class: "val" }), wrap = el("div", { class: "knob", role: "slider", tabindex: "0",
    "aria-label": paramName(id) }, svg, el("div", { class: "name" }, name), valEl);
  const frac = (v) => (hi > lo ? (v - lo) / (hi - lo) : 0);
  function draw() {
    const v = S.values[id], col = css(color);
    svg.querySelector(".tr").setAttribute("d", arcPath(19, ARC0, ARC0 + ARC));
    svg.querySelector(".tr").setAttribute("stroke", css("--track"));
    const a = ARC0 + frac(v) * ARC;
    const va = svg.querySelector(".va");
    va.setAttribute("d", arcPath(19, ARC0, Math.max(ARC0 + 0.5, a)));
    va.setAttribute("stroke", col);
    svg.querySelector(".body").setAttribute("fill", css("--knob"));
    const ptr = svg.querySelector(".ptr");
    ptr.setAttribute("stroke", "#f4eee4");
    ptr.setAttribute("transform", `rotate(${a + 90})`);
    // the LFOs that move it: a ring each, its range from the knob's value
    const rings = svg.querySelector(".rings");
    rings.innerHTML = "";
    for (let l = 0; l < LFOS; l++) {
      const m = S.mods[l * COUNT + id];
      if (!m) continue;
      const p = document.createElementNS(ns, "path");
      const r = 23 + l * 3, b = Math.max(ARC0, Math.min(ARC0 + ARC, a + m * ARC));
      p.setAttribute("d", arcPath(r, Math.min(a, b), Math.max(a, b) + 0.01));
      p.setAttribute("stroke", css(LFO_COL[l]));
      p.setAttribute("stroke-width", "2.2");
      p.setAttribute("fill", "none");
      p.setAttribute("stroke-linecap", "round");
      rings.append(p);
    }
    const moved = [0, 1, 2].some((l) => S.mods[l * COUNT + id]);
    const dot = svg.querySelector(".dot");
    dot.style.display = moved ? "" : "none";
    valEl.textContent = fmt(id, v);
    wrap.setAttribute("aria-valuetext", fmt(id, v));
  }
  function drawLive() {
    if (!F) return;
    const moved = [0, 1, 2].some((l) => S.mods[l * COUNT + id]);
    if (!moved) return;
    const a = ((ARC0 + frac(F.eff[id]) * ARC) * Math.PI) / 180;
    const dot = svg.querySelector(".dot");
    dot.setAttribute("cx", (Math.cos(a) * 19).toFixed(2));
    dot.setAttribute("cy", (Math.sin(a) * 19).toFixed(2));
    dot.setAttribute("fill", css("--text"));
  }
  live.push({ el: wrap, fn: drawLive });
  watch(id, draw);
  draw();
  // drag up or right; a long press opens its LFO amounts; a double tap resets it
  let start = null, timer = 0, lastTap = 0;
  wrap.addEventListener("pointerdown", (e) => {
    wrap.setPointerCapture(e.pointerId);
    start = { x: e.clientX, y: e.clientY, v: S.values[id], moved: false };
    wrap.classList.add("active");
    timer = setTimeout(() => { if (start && !start.moved) { start = null; modSheet(id, name); } }, 550);
  });
  wrap.addEventListener("pointermove", (e) => {
    if (!start) return;
    const d = (start.y - e.clientY) + (e.clientX - start.x) * 0.6;
    if (Math.abs(d) > 4) { start.moved = true; clearTimeout(timer); }
    if (!start.moved) return;
    const fine = e.shiftKey ? 0.2 : 1;
    set(id, STEPPED[id] ? start.v + Math.round(d / 26) : start.v + (d / 200) * (hi - lo) * fine);
  });
  const end = () => {
    clearTimeout(timer);
    wrap.classList.remove("active");
    if (start && !start.moved) {
      const now = performance.now();
      if (now - lastTap < 320) set(id, DEFAULTS[id]);
      lastTap = now;
    }
    start = null;
  };
  wrap.addEventListener("pointerup", end);
  wrap.addEventListener("pointercancel", end);
  wrap.addEventListener("wheel", (e) => { e.preventDefault(); set(id, S.values[id] + (STEPPED[id] ? -Math.sign(e.deltaY) : (-e.deltaY / 1500) * (hi - lo))); }, { passive: false });
  wrap.addEventListener("keydown", (e) => {
    const s = STEPPED[id] ? 1 : (hi - lo) / 50;
    if (e.key === "ArrowUp" || e.key === "ArrowRight") { set(id, S.values[id] + s); e.preventDefault(); }
    if (e.key === "ArrowDown" || e.key === "ArrowLeft") { set(id, S.values[id] - s); e.preventDefault(); }
  });
  wrap.addEventListener("contextmenu", (e) => { e.preventDefault(); modSheet(id, name); });
  return wrap;
}
const live = [];

// a knob's LFO amounts (a long press, or right click)
function modSheet(id, name) {
  const body = el("div");
  for (let l = 0; l < LFOS; l++) {
    const out = el("span", {}, Math.round(S.mods[l * COUNT + id] * 100) + "");
    const r = el("input", { type: "range", min: "-100", max: "100", value: String(Math.round(S.mods[l * COUNT + id] * 100)),
      style: `accent-color: var(${LFO_COL[l]})` });
    r.oninput = () => { setMod(l, id, r.value / 100); out.textContent = r.value; };
    body.append(el("label", { class: "field" }, el("div", { class: "lab" }, el("b", { style: `color: var(${LFO_COL[l]})` }, `LFO ${l + 1}`), out), r));
  }
  body.append(el("div", { class: "list" }, el("button", { onclick: () => { set(id, DEFAULTS[id]); closeSheet(); } }, "Reset the knob",
    el("small", {}, fmt(id, DEFAULTS[id])))));
  sheet(`${name}: LFO amounts`, body);
}

// a chip that picks from a list, or toggles
function chipPick(id, title, list, color) {
  const lo = RANGE[id][0];   // (the list starts at the parameter's lowest value: an octave's -2)
  const b = el("button", { class: "chip", style: color ? `--c: var(${color})` : "" });
  const draw = () => { b.replaceChildren(el("small", {}, title), list[Math.round(S.values[id] - lo)] || "?"); };
  b.onclick = () => pick(title, list, Math.round(S.values[id] - lo), (i) => set(id, i + lo));
  watch(id, draw);
  draw();
  return b;
}
function chipToggle(id, title, color) {
  const b = el("button", { class: "chip", style: color ? `--c: var(${color})` : "", "aria-pressed": "false" }, title);
  const draw = () => { const on = S.values[id] > 0.5; b.classList.toggle("on", on); b.setAttribute("aria-pressed", String(on)); };
  b.onclick = () => set(id, S.values[id] > 0.5 ? 0 : 1);
  watch(id, draw);
  draw();
  return b;
}

// ---- displays (a canvas each, drawn while it is on screen) ----------------------------------------------------------
const displays = [];
function display(draw) {
  const c = el("canvas", { class: "display" });
  displays.push({ c, draw });
  return c;
}
function grid(g, w, h) {
  g.strokeStyle = css("--line");
  g.lineWidth = 1;
  g.beginPath();
  for (let i = 1; i < 8; i++) { g.moveTo((w * i) / 8, 0); g.lineTo((w * i) / 8, h); }
  for (let i = 1; i < 4; i++) { g.moveTo(0, (h * i) / 4); g.lineTo(w, (h * i) / 4); }
  g.stroke();
}
function drawWave(voice) {
  return (g, w, h) => {
    grid(g, w, h);
    if (!F) return;
    const col = css(voice ? "--b" : "--a"), wave = F["wave" + voice], gains = F["gain" + voice];
    const n = gains.filter((x) => x > 0.01).length;
    g.globalAlpha = 0.25;
    g.fillStyle = col;
    g.beginPath();
    g.moveTo(0, h / 2);
    wave.forEach((s, i) => g.lineTo((i / 63) * w, h / 2 - s * h * 0.38));
    g.lineTo(w, h / 2);
    g.fill();
    g.globalAlpha = 1;
    g.strokeStyle = col;
    g.lineWidth = 2;
    g.beginPath();
    wave.forEach((s, i) => (i ? g.lineTo((i / 63) * w, h / 2 - s * h * 0.38) : g.moveTo(0, h / 2 - s * h * 0.38)));
    g.stroke();
    g.fillStyle = css("--dim");
    g.font = "600 12px 'Barlow Semi Condensed', sans-serif";
    g.fillText(`${WAVES[Math.round(S.values[V(voice, DV.WAVE)])].toUpperCase()} · ${n} SINGING`, 10, 18);
  };
}
function drawVowel(g, w, h) {
  grid(g, w, h);
  if (!F) return;
  // as the Mac app draws it: the band-passes' response in dB, the voice's harmonics as lines under it
  const col = css("--b"), fLo = 50, fHi = 6000, top = 30, bottom = h - 8;
  const fx = (f) => 6 + (Math.log(f / fLo) / Math.log(fHi / fLo)) * (w - 12);
  const resp = (f) => {
    let s = 0;
    for (let k = 0; k < 5; k++) {
      if (F.fhz[k] <= 0) continue;
      const r = f / F.fhz[k] - F.fhz[k] / f;
      s += F.famp[k] / Math.sqrt(1 + F.fq[k] * F.fq[k] * r * r);
    }
    return s;
  };
  const ry = (s) => bottom - Math.max(0, Math.min(1, (20 * Math.log10(Math.max(s, 1e-4)) + 42) / 44)) * (bottom - top);
  const on = S.values[V(1, DV.VOWEL_ON)] > 0.5;
  let root = 200;
  F.gain1.forEach((gn, i) => { if (gn > 0.05) root = Math.min(root, F.midi1[i]); });
  if (root < 200) {
    const f0 = S.values[DP.TUNE] * Math.pow(2, (root - 69) / 12);
    g.fillStyle = col;
    g.globalAlpha = on ? 0.5 : 0.18;
    for (let k = 1; f0 * k < fHi; k++) {
      const f = f0 * k;
      if (f <= fLo) continue;
      const y = on ? ry(resp(f)) : bottom - 20;
      g.fillRect(fx(f) - 0.6, y, 1.2, bottom - y);
    }
    g.globalAlpha = 1;
  }
  if (on) {
    g.strokeStyle = col;
    g.lineWidth = 2;
    g.beginPath();
    for (let i = 0; i <= 200; i++) {
      const f = fLo * Math.pow(fHi / fLo, i / 200), x = fx(f), y = ry(resp(f));
      i ? g.lineTo(x, y) : g.moveTo(x, y);
    }
    g.stroke();
  }
  const mix = F.eff[V(1, DV.VMIX)];
  g.fillStyle = css("--text");
  g.font = "700 14px 'Barlow Semi Condensed', sans-serif";
  g.fillText(`${VOWELS[Math.round(S.values[V(1, DV.VOWEL1)])]} ${VOWEL_WORDS[Math.round(S.values[V(1, DV.VOWEL1)])]}`, 10, 20);
  const t = `${VOWELS[Math.round(S.values[V(1, DV.VOWEL2)])]} ${VOWEL_WORDS[Math.round(S.values[V(1, DV.VOWEL2)])]}`;
  g.fillText(t, w - 10 - g.measureText(t).width, 20);
  g.beginPath();
  g.moveTo(10 + mix * (w - 20), 24); g.lineTo(16 + mix * (w - 20), 30); g.lineTo(10 + mix * (w - 20), 36); g.lineTo(4 + mix * (w - 20), 30);
  g.fill();
}
function drawSpace(g, w, h) {
  grid(g, w, h);
  if (!F) return;
  g.strokeStyle = css("--dim");
  g.beginPath(); g.moveTo(w / 2, 0); g.lineTo(w / 2, h); g.stroke();
  for (const v of [0, 1]) {
    g.fillStyle = css(v ? "--b" : "--a");
    const m = F["midi" + v], gn = F["gain" + v], p = F["pan" + v];
    for (let i = 0; i < gn.length; i++) {
      if (gn[i] < 0.01) continue;
      const x = w / 2 + p[i] * (w / 2 - 12), y = h - 10 - ((m[i] - 24) / 76) * (h - 20);
      g.globalAlpha = Math.min(1, 0.3 + gn[i]);
      g.beginPath(); g.arc(x, y, 2 + gn[i] * 4, 0, Math.PI * 2); g.fill();
    }
  }
  g.globalAlpha = 1;
  g.fillStyle = css("--dim");
  g.font = "600 12px 'Barlow Semi Condensed', sans-serif";
  g.fillText("L", 8, 16);
  g.fillText("R", w - 16, 16);
}
let selLfo = 0;
const lfoHist = [[], [], []];
function drawLfo(g, w, h) {
  grid(g, w, h);
  const col = css(LFO_COL[selLfo]), hist = lfoHist[selLfo];
  g.strokeStyle = col;
  g.lineWidth = 2;
  g.beginPath();
  hist.forEach((v, i) => { const x = (i / 240) * w, y = h / 2 - v * h * 0.4; i ? g.lineTo(x, y) : g.moveTo(x, y); });
  g.stroke();
  if (F && hist.length) {
    g.fillStyle = col;
    g.beginPath(); g.arc(((hist.length - 1) / 240) * w, h / 2 - hist[hist.length - 1] * h * 0.4, 5, 0, Math.PI * 2); g.fill();
  }
}
const breathHist = new Map();   // slot -> [[value, heard]]
function drawBreath(g, w, h) {
  grid(g, w, h);
  if (!F) return;
  const slots = F.slots, n = Math.max(1, slots.length), rh = (h - 8) / n, cw = (w - 12) / 240;
  slots.forEach((k, r) => {
    const rows = breathHist.get(k) || [], y = 4 + r * rh;
    rows.forEach(([v, heard], i) => {
      const x = 6 + (240 - rows.length + i) * cw;
      if (v < 0) { g.fillStyle = heard ? css("--fx") : css("--line"); g.fillRect(x, y + rh - 2, cw + 0.5, 2); }
      else { const bh = v * (rh - 1); g.fillStyle = heard ? css("--b") : css("--line"); g.globalAlpha = heard ? (v > 0.99 ? 0.75 : 0.45) : 0.6;
        g.fillRect(x, y + rh - bh, cw + 0.5, bh); g.globalAlpha = 1; }
    });
  });
  if (S.values[DP.BREATHE] <= 0) {
    g.fillStyle = css("--text");
    g.font = "700 13px 'Barlow Semi Condensed', sans-serif";
    const t = "BREATHE IS OFF · TURN IT UP BELOW";
    g.fillText(t, (w - g.measureText(t).width) / 2, h / 2);
  }
}
let lastHist = 0;
function record() {
  if (!F || performance.now() - lastHist < 80) return;
  lastHist = performance.now();
  for (let l = 0; l < LFOS; l++) { lfoHist[l].push(F.lfo[l] * S.values[LFO_IDS[l][2]]); if (lfoHist[l].length > 240) lfoHist[l].shift(); }
  F.gain1.forEach((gn, k) => {
    if (!breathHist.has(k)) breathHist.set(k, []);
    const r = breathHist.get(k);
    r.push([F.breath[k], gn > 0.01]);
    if (r.length > 240) r.shift();
  });
}
function frameLoop() {
  record();
  for (const d of displays) {
    const c = d.c;
    if (!c.offsetParent) continue;
    const dpr = window.devicePixelRatio || 1, w = c.clientWidth, h = c.clientHeight;
    if (c.width !== Math.round(w * dpr) || c.height !== Math.round(h * dpr)) { c.width = Math.round(w * dpr); c.height = Math.round(h * dpr); }
    const g = c.getContext("2d");
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    d.draw(g, w, h);
  }
  for (const k of live) if (k.el.offsetParent) k.fn();
  liveSeq();
  requestAnimationFrame(frameLoop);
}

// ---- the modules ---------------------------------------------------------------------------------------------------
const modules = [];
function module(key, title, color, ...parts) {
  const m = el("section", { class: "module", id: "m-" + key, style: `--c: var(${color})`, "aria-label": title },
    el("h2", {}, title), ...parts);
  modules.push({ key, title, color, m });
  $("modules").append(m);
  return m;
}
const deck = (...knobs) => el("div", { class: "deck" }, ...knobs);

function voiceModule(v) {
  const c = v ? "--b" : "--a";
  const k = (d, n) => knob(V(v, d), n, c);
  module(v ? "b" : "a", v ? "Choir B" : "Swarm A", c,
    el("div", { class: "row" }, chipPick(V(v, DV.WAVE), "Wave", WAVES, c),
      chipPick(V(v, DV.OCT), "Oct", ["−2", "−1", "0", "+1", "+2"], c),
      chipPick(V(v, DV.CHORD), "Chord", CHORDS, c), chipToggle(V(v, DV.FOLLOW), "Seq", "--seq")),
    display(drawWave(v)),
    deck(k(DV.POS, "Position"), k(DV.SWARM, v ? "Choir" : "Swarm"), k(DV.DETUNE, "Detune"), k(DV.FLUTTER, "Flutter"),
      k(DV.SPREAD, "Spread"), k(DV.LPF, "LPF"), k(DV.RES, "Res"), k(DV.CHORUS, "Chorus"),
      k(DV.DRIVE, "Drive"), k(DV.VOL, "Vol"), k(DV.STEREO, "Stereo"), v ? knob(DP.BREATHE, "Breathe", c) : null));
}
voiceModule(0);
voiceModule(1);

module("vowel", "Vowel", "--b",
  el("div", { class: "row" }, chipToggle(V(1, DV.VOWEL_ON), "On", "--b"),
    chipPick(V(1, DV.VOWEL1), "Vowel 1", VOWELS.map((x, i) => `${x}  ${VOWEL_WORDS[i]}`), "--b"),
    chipPick(V(1, DV.VOWEL2), "Vowel 2", VOWELS.map((x, i) => `${x}  ${VOWEL_WORDS[i]}`), "--b")),
  display(drawVowel),
  deck(knob(V(1, DV.VOWEL1), "Vowel 1"), knob(V(1, DV.VMIX), "Mix"), knob(V(1, DV.VOWEL2), "Vowel 2"), knob(V(1, DV.VRES), "Res"),
    knob(DP.SIZE, "Size"), knob(V(1, DV.LOWS), "Lows"), knob(DP.AIR, "Air")));

module("space", "Space · FX", "--fx", display(drawSpace),
  deck(knob(DP.REVERB, "Reverb", "--fx"), knob(DP.DECAY, "Decay", "--fx"), knob(DP.SHIMMER, "Shimmer", "--fx"),
    knob(DP.WIDTH, "Width", "--fx"), knob(DP.SPEED, "Motion", "--fx"), knob(DP.GLIDE, "Glide", "--fx"),
    knob(DP.VOLUME, "Volume", "--fx")));

// ---- the input: a microphone (a flute, a voice) through its reverb fx ----------------------------------------
const inHist = [], wetHist = [];
let mic = null, micDevice = localStorage.getItem("ison-mic") || "";
function setFx(id, v) {
  const lo = 0, hi = id === SP.MODEL ? 9 : id === SP.SHIFT ? 2 : 1;
  v = Math.min(hi, Math.max(lo, v));
  if (id === SP.MODEL || id === SP.ON || id === SP.HOLD || id === SP.SHIFT) v = Math.round(v);
  fx[id] = v;
  send({ t: "inputfx", id, v });
  try { localStorage.setItem("ison-input-reverb", JSON.stringify(fx)); } catch (_) {}
  fxWatch.forEach((f) => f());
}
const fxWatch = [];
async function micOn(on) {
  if (!on) {
    if (mic) { mic.src.disconnect(); mic.stream.getTracks().forEach((t) => t.stop()); mic = null; }
    try { if (navigator.audioSession) navigator.audioSession.type = "playback"; } catch (_) {}
    fxWatch.forEach((f) => f());
    return;
  }
  await startAudio();
  try { if (navigator.audioSession) navigator.audioSession.type = "play-and-record"; } catch (_) {}
  try {
    const stream = await navigator.mediaDevices.getUserMedia({ audio: { deviceId: micDevice ? { exact: micDevice } : undefined,
      echoCancellation: false, noiseSuppression: false, autoGainControl: false, latency: 0 } });
    const src = ctx.createMediaStreamSource(stream);
    src.connect(node);
    mic = { stream, src };
    micProblem = "";
  } catch (e) {
    micProblem = "No microphone: " + (e && e.message || e) + ". Allow it in the browser's address bar.";
  }
  fxWatch.forEach((f) => f());
}
let micProblem = "";
function fxKnob(id, nameFn, fmtFn) {
  const ns = "http://www.w3.org/2000/svg", svg = document.createElementNS(ns, "svg");
  svg.setAttribute("viewBox", "-31 -31 62 62");
  svg.innerHTML = `<path class="tr" fill="none" stroke-width="3.5" stroke-linecap="round"/><path class="va" fill="none" stroke-width="3.5" stroke-linecap="round"/>
    <circle r="15" class="body"/><line class="ptr" x1="0" y1="0" x2="0" y2="-12" stroke-width="3" stroke-linecap="round"/>`;
  const nameEl = el("div", { class: "name" }), valEl = el("div", { class: "val" });
  const wrap = el("div", { class: "knob", role: "slider", tabindex: "0" }, svg, nameEl, valEl);
  const draw = () => {
    const v = fx[id], a = ARC0 + v * ARC;
    svg.querySelector(".tr").setAttribute("d", arcPath(19, ARC0, ARC0 + ARC));
    svg.querySelector(".tr").setAttribute("stroke", css("--track"));
    svg.querySelector(".va").setAttribute("d", arcPath(19, ARC0, Math.max(ARC0 + 0.5, a)));
    svg.querySelector(".va").setAttribute("stroke", css("--l1"));
    svg.querySelector(".body").setAttribute("fill", css("--knob"));
    svg.querySelector(".ptr").setAttribute("stroke", "#f4eee4");
    svg.querySelector(".ptr").setAttribute("transform", `rotate(${a + 90})`);
    nameEl.textContent = nameFn();
    valEl.textContent = fmtFn(v);
    wrap.setAttribute("aria-label", nameFn());
    wrap.setAttribute("aria-valuetext", fmtFn(v));
  };
  fxWatch.push(draw);
  draw();
  let start = null, lastTap = 0;
  wrap.addEventListener("pointerdown", (e) => { wrap.setPointerCapture(e.pointerId); start = { x: e.clientX, y: e.clientY, v: fx[id], moved: false }; });
  wrap.addEventListener("pointermove", (e) => {
    if (!start) return;
    const d = (start.y - e.clientY) + (e.clientX - start.x) * 0.6;
    if (Math.abs(d) > 4) start.moved = true;
    if (start.moved) setFx(id, start.v + (d / 200) * (e.shiftKey ? 0.2 : 1));
  });
  const end = () => {
    if (start && !start.moved) { const now = performance.now(); if (now - lastTap < 320) setFx(id, SP_DEF[id]); lastTap = now; }
    start = null;
  };
  wrap.addEventListener("pointerup", end);
  wrap.addEventListener("pointercancel", end);
  wrap.addEventListener("wheel", (e) => { e.preventDefault(); setFx(id, fx[id] - e.deltaY / 1500); }, { passive: false });
  wrap.addEventListener("keydown", (e) => {
    if (e.key === "ArrowUp" || e.key === "ArrowRight") { setFx(id, fx[id] + 0.02); e.preventDefault(); }
    if (e.key === "ArrowDown" || e.key === "ArrowLeft") { setFx(id, fx[id] - 0.02); e.preventDefault(); }
  });
  return wrap;
}
function drawInput(g, w, h) {
  grid(g, w, h);
  const y = (v) => h - Math.max(0, Math.min(1, (20 * Math.log10(Math.max(v, 1e-4)) + 60) / 60)) * (h - 8);
  [[wetHist, "--l1", 0.35], [inHist, "--b", 0.55]].forEach(([arr, c, a]) => {
    g.fillStyle = css(c);
    g.globalAlpha = a;
    g.beginPath();
    g.moveTo(w - arr.length * (w / 200), h);
    arr.forEach((v, i) => g.lineTo(w - (arr.length - i) * (w / 200), y(v)));
    g.lineTo(w, h);
    g.fill();
  });
  g.globalAlpha = 1;
  g.font = "700 12px 'Barlow Semi Condensed', sans-serif";
  g.fillStyle = css("--b"); g.fillText("IN", 10, 18);
  g.fillStyle = css("--l1"); g.fillText("REVERB", 34, 18);
  const model = Math.round(fx[SP.MODEL]);
  g.fillStyle = fx[SP.ON] > 0.5 ? css("--l1") : css("--dim");
  g.font = "700 30px 'Barlow Semi Condensed', sans-serif";
  g.fillText(SP_MODELS[model], 10, h / 2 + 4);
  g.font = "600 13px 'Barlow', sans-serif";
  g.fillStyle = css("--text");
  g.fillText(fx[SP.ON] > 0.5 ? (fx[SP.HOLD] > 0.5 ? "HOLD: the tail stays, you play on" : SP_ABOUT[model]) : "REVERB OFF", 10, h / 2 + 24);
  if (!mic) {
    g.fillStyle = css("--dim");
    g.font = "700 12px 'Barlow Semi Condensed', sans-serif";
    g.fillText("MICROPHONE OFF", w - 110, 18);
  }
}
{
  const c = "--l1";
  const micBtn = el("button", { class: "chip", style: `--c: var(--b)` });
  const devBtn = el("button", { class: "chip", style: `--c: var(--b)` });
  const problem = el("p", { class: "hint" });
  const models = el("div", { class: "row" });
  const shifts = el("div", { class: "row" });
  const switches = el("div", { class: "row" });
  const draw = () => {
    micBtn.replaceChildren(el("small", {}, "Mic"), mic ? "On" : "Off");
    micBtn.classList.toggle("on", !!mic);
    devBtn.replaceChildren(el("small", {}, "Input"), micDevice ? "Chosen" : "Default");
    problem.textContent = micProblem || (mic ? "Headphones: a speaker rings back into the microphone." : "Switch the mic on and play over the drone.");
    const model = Math.round(fx[SP.MODEL]);
    models.replaceChildren(...SP_MODELS.map((n, i) => el("button", { class: "chip" + (i === model ? " on" : ""), style: `--c: var(${c})`,
      onclick: () => setFx(SP.MODEL, i) }, n)));
    // the shimmer's mode: an octave once, one that climbs, or up and down
    const shift = Math.round(fx[SP.SHIFT]);
    shifts.hidden = !X.space_has_shift(model);
    shifts.replaceChildren(...SP_SHIFTS.map((n, i) => el("button", { class: "chip" + (i === shift ? " on" : ""), style: `--c: var(${c})`,
      onclick: () => setFx(SP.SHIFT, i) }, n.charAt(0) + n.slice(1).toLowerCase())));
    switches.replaceChildren(
      el("button", { class: "chip" + (fx[SP.ON] > 0.5 ? " on" : ""), style: `--c: var(${c})`, onclick: () => setFx(SP.ON, fx[SP.ON] > 0.5 ? 0 : 1) },
        fx[SP.ON] > 0.5 ? "Reverb on" : "Reverb off"),
      el("button", { class: "chip" + (fx[SP.HOLD] > 0.5 ? " on" : ""), style: `--c: var(--seq)`, onclick: () => setFx(SP.HOLD, fx[SP.HOLD] > 0.5 ? 0 : 1) }, "Hold"));
  };
  fxWatch.push(draw);
  micBtn.onclick = () => micOn(!mic);
  devBtn.onclick = async () => {
    let list = [];
    try { list = (await navigator.mediaDevices.enumerateDevices()).filter((d) => d.kind === "audioinput"); } catch (_) {}
    pick("Input", ["The default input", ...list.map((d, i) => d.label || `Input ${i + 1}`)], micDevice ? list.findIndex((d) => d.deviceId === micDevice) + 1 : 0, (i) => {
      micDevice = i === 0 ? "" : list[i - 1].deviceId;
      try { localStorage.setItem("ison-mic", micDevice); } catch (_) {}
      if (mic) { micOn(false).then(() => micOn(true)); } else draw();
    });
  };
  const model = () => Math.round(fx[SP.MODEL]);
  const paramFmt = (v) => { const m = model(); return m <= 2 ? Math.round(60 + 80 * v) + "%" : m === 3 ? hz(20 * Math.pow(50, v)) + " Hz"
    : m === 6 ? (0.1 * Math.pow(70, v)).toFixed(1) + " Hz" : m === 9 ? (0.25 + 1.75 * v).toFixed(1) + " s" : pct(v); };
  module("input", "Input · Reverb", c,
    el("div", { class: "row" }, micBtn, devBtn), models, shifts,
    display(drawInput),
    deck(fxKnob(SP.GAIN, () => "Gain", (v) => v <= 0.001 ? "off" : (20 * Math.log10(4 * v * v) > 0 ? "+" : "") + Math.round(20 * Math.log10(4 * v * v)) + " dB"),
      fxKnob(SP.PARAM, () => SP_PARAMS[model()], paramFmt),
      fxKnob(SP.TIME, () => "Time", (v) => X.space_time_seconds(model(), v).toFixed(1) + " s"),
      fxKnob(SP.PREDELAY, () => model() === 8 ? "Swell" : "Pre-delay", (v) => { const ms = X.space_predelay_ms(model(), v); return ms >= 1000 ? (ms / 1000).toFixed(1) + " s" : Math.round(ms) + " ms"; }),
      fxKnob(SP.COLOR, () => "Color", (v) => ((v - 0.5) * 20 > 0 ? "+" : "") + Math.round((v - 0.5) * 20)),
      fxKnob(SP.MOD, () => "Mod", pct),
      fxKnob(SP.MIX, () => "Mix", pct)),
    switches, problem);
  draw();
}

// LFOs: pick one, its shape, rate and depth, and its routes
{
  const lfoTabs = el("div", { class: "row" }), shapes = el("div", { class: "row" }), routes = el("div", { class: "routes" });
  const knobs = el("div");
  const drawTabs = () => {
    lfoTabs.replaceChildren(...[0, 1, 2].map((l) => el("button", { class: "chip" + (l === selLfo ? " on" : ""),
      style: `--c: var(${LFO_COL[l]})`, onclick: () => { selLfo = l; drawAll(); } }, `LFO ${l + 1}`,
      el("small", {}, String([...Array(COUNT)].filter((_, i) => S.mods[l * COUNT + i]).length)))));
    shapes.replaceChildren(...SHAPES.map((s, i) => el("button", { class: "chip" + (Math.round(S.values[LFO_IDS[selLfo][0]]) === i ? " on" : ""),
      style: `--c: var(${LFO_COL[selLfo]})`, onclick: () => { set(LFO_IDS[selLfo][0], i); drawTabs(); } }, s)));
  };
  const drawRoutes = () => {
    const l = selLfo, list = [];
    for (let i = 0; i < COUNT; i++) {
      const a = S.mods[l * COUNT + i];
      if (!a) continue;
      const out = el("span", {}, Math.round(a * 100) + "");
      const r = el("input", { type: "range", min: "-100", max: "100", value: String(Math.round(a * 100)), style: `--c: var(${LFO_COL[l]})` });
      r.oninput = () => { S.mods[l * COUNT + i] = r.value / 100; send({ t: "mod", lfo: l, id: i, a: r.value / 100 }); out.textContent = r.value; changed(i); persist(); };
      r.onchange = () => setMod(l, i, r.value / 100);
      list.push(el("div", { class: "route" }, el("b", {}, paramName(i), " ", out),
        el("button", { "aria-label": "Remove", onclick: () => setMod(l, i, 0) }, "✕"), r));
    }
    list.push(el("button", { class: "chip", style: `--c: var(${LFO_COL[l]})`, onclick: () => {
      const free = DESTS.filter((d) => !S.mods[l * COUNT + d]);
      pick(`LFO ${l + 1} moves…`, free.map(paramName), -1, (k) => setMod(l, free[k], 0.5));
    } }, "+ Route"));
    routes.replaceChildren(...list);
  };
  const drawKnobs = () => knobs.replaceChildren(deck(knob(LFO_IDS[selLfo][1], "Rate", LFO_COL[selLfo]),
    knob(LFO_IDS[selLfo][2], "Depth", LFO_COL[selLfo])));
  const drawAll = () => { drawTabs(); drawRoutes(); drawKnobs(); };
  modWatchers.push(() => { drawTabs(); drawRoutes(); });
  for (const l of LFO_IDS) watch(l[0], drawTabs);
  module("lfo", "LFOs", "--l1", lfoTabs, shapes, display(drawLfo), knobs,
    el("p", { class: "hint" }, "Routes: how far this LFO moves each knob. Or hold a knob anywhere (right-click on a computer)."), routes);
  drawAll();
}

module("breathe", "Breathe", "--b", display(drawBreath),
  deck(knob(DP.BREATHE, "Breathe"), knob(DP.PHRASE, "Phrase"), knob(DP.VARIETY, "Variety"), knob(DP.INHALE, "Inhale"),
    knob(DP.ATONCE, "At once")),
  el("p", { class: "hint" }, "Each singer of Choir B sings a phrase, breathes in silently and comes in again, each at its own moment. A row per singer; grey while it sits between notes."));

// the key, the scale and what both voices play
{
  const big = el("div", { class: "big" }), notes = el("div", { class: "notes" }), keys = el("div", { class: "keys" });
  const draw = () => {
    const key = Math.round(S.values[DP.KEY]), scale = Math.round(S.values[DP.SCALE]);
    big.textContent = `${NOTES[key]} ${SCALES[scale].toUpperCase()}`;
    const semis = F ? [F.semis0, F.semis1] : [0, 1].map((v) => degreeSemis(scale, Math.round(S.values[V(v, DV.CHORD)]), 0));
    notes.replaceChildren(...[0, 1].map((v) => el("div", {}, el("b", { style: `color: var(${v ? "--b" : "--a"})` },
      `${v ? "B" : "A"} ${CHORDS[Math.round(S.values[V(v, DV.CHORD)])].toUpperCase()}`), noteNames(key, semis[v]))));
    const inScale = new Set(degreeSemis(scale, 0, 0).concat(...[1, 2, 3, 4, 5, 6].map((d) => degreeSemis(scale, 0, d))).map((s) => (key + s) % 12));
    keys.replaceChildren(...NOTES.map((n, i) => el("button", { class: (i === key ? "on " : "") + (inScale.has(i) ? "inscale" : ""),
      onclick: () => set(DP.KEY, i) }, n)));
  };
  [DP.KEY, DP.SCALE, V(0, DV.CHORD), V(1, DV.CHORD)].forEach((id) => watch(id, draw));
  setInterval(() => { if (F && big.offsetParent) draw(); }, 500);
  module("key", "Key · Chords", "--seq", big, notes, keys,
    el("div", { class: "row" }, chipPick(DP.SCALE, "Scale", SCALES, "--seq"), chipToggle(DP.JUST, "Just", "--seq")),
    deck(knob(DP.KEY, "Key", "--seq"), knob(DP.SCALE, "Scale", "--seq"), knob(DP.GLIDE, "Glide", "--seq"), knob(DP.TUNE, "A4", "--seq")));
  draw();
}

// the sequencer
let liveSeq = () => {};
{
  const steps = el("div", { class: "steps" }), pats = el("div", { class: "row" });
  const cells = [];
  const draw = () => {
    const key = Math.round(S.values[DP.KEY]), scale = Math.round(S.values[DP.SCALE]), len = Math.round(S.values[DP.LEN]);
    const chord = Math.round(S.values[V(1, DV.CHORD)]);
    cells.length = 0;
    steps.replaceChildren(...[...Array(8)].map((_, s) => {
      const deg = Math.round(S.values[DP.DEG0 + s]), oct = Math.round(S.values[DP.OCT0 + s]);
      const bar = el("div", { class: "bar", style: "width: 0" });
      const cell = el("div", { class: "step" + (s >= len ? " off" : "") },
        el("div", { class: "deg" }, roman(scale, deg) + (oct > 0 ? "↑" : oct < 0 ? "↓" : "")),
        el("div", { class: "nn" }, noteNames(key, degreeSemis(scale, chord, deg))),
        el("div", { class: "ctl" },
          el("button", { "aria-label": `Step ${s + 1} down a degree`, onclick: () => set(DP.DEG0 + s, (deg + 6) % 7) }, "−"),
          el("button", { "aria-label": `Step ${s + 1} up a degree`, onclick: () => set(DP.DEG0 + s, (deg + 1) % 7) }, "+"),
          el("button", { "aria-label": `Step ${s + 1} octave`, onclick: () => set(DP.OCT0 + s, oct >= 1 ? -1 : oct + 1) }, "8va")),
        bar);
      cells.push({ cell, bar });
      return cell;
    }));
    pats.replaceChildren(...PATTERNS.map((p) => el("button", { class: "chip", style: "--c: var(--seq)", onclick: () => {
      p.forEach((d, i) => { set(DP.DEG0 + i, d); set(DP.OCT0 + i, 0); });
      set(DP.LEN, p.length);
    } }, p.map((d) => roman(scale, d)).join(" "))));
  };
  [DP.KEY, DP.SCALE, DP.LEN, V(1, DV.CHORD), ...[...Array(8)].flatMap((_, s) => [DP.DEG0 + s, DP.OCT0 + s])].forEach((id) => watch(id, draw));
  liveSeq = () => {
    if (!F || !steps.offsetParent) return;
    cells.forEach((c, s) => {
      const now = F.step === s;
      c.cell.classList.toggle("now", now);
      c.bar.style.width = now ? Math.round(F.progress * 100) + "%" : "0";
    });
  };
  module("seq", "Sequencer", "--seq",
    el("div", { class: "row" }, chipToggle(DP.SEQ_ON, "Run", "--seq"), chipToggle(V(0, DV.FOLLOW), "A follows", "--a"),
      chipToggle(V(1, DV.FOLLOW), "B follows", "--b")),
    pats, steps, deck(knob(DP.BPM, "BPM", "--seq"), knob(DP.BEATS, "Beats", "--seq"), knob(DP.LEN, "Steps", "--seq")),
    el("p", { class: "hint" }, "Chords of the key, step by step: each fades in singer by singer over the glide time."));
  draw();
}

// ---- the tabs (a phone) ------------------------------------------------------------------------------------------
let tab = localStorage.getItem("ison-tab") || "a";
function showTab(k) {
  tab = k;
  try { localStorage.setItem("ison-tab", k); } catch (_) {}
  modules.forEach((m) => { m.m.hidden = m.key !== k; });
  [...$("tabs").children].forEach((b) => b.setAttribute("aria-selected", String(b.dataset.k === k)));
  window.scrollTo({ top: 0 });
}
$("tabs").replaceChildren(...modules.map((m) => el("button", { role: "tab", "data-k": m.key, style: `--c: var(${m.color})`,
  onclick: () => showTab(m.key) }, m.title.replace(" · FX", "").replace(" · Chords", ""))));
showTab(modules.some((m) => m.key === tab) ? tab : "a");
// a swipe left or right on a phone: the next or the previous module
{
  let sx = 0, sy = 0, ok = false;
  $("modules").addEventListener("touchstart", (e) => { const t = e.touches[0]; sx = t.clientX; sy = t.clientY; ok = !e.target.closest(".knob, input, .deck"); }, { passive: true });
  $("modules").addEventListener("touchend", (e) => {
    if (!ok || innerWidth >= 900) return;
    const t = e.changedTouches[0], dx = t.clientX - sx, dy = t.clientY - sy;
    if (Math.abs(dx) < 70 || Math.abs(dy) > Math.abs(dx) * 0.6) return;
    const i = modules.findIndex((m) => m.key === tab), j = Math.max(0, Math.min(modules.length - 1, i + (dx < 0 ? 1 : -1)));
    showTab(modules[j].key);
    $("tabs").children[j].scrollIntoView({ inline: "center", behavior: "smooth", block: "nearest" });
  }, { passive: true });
}

// ---- the bar: power, presets, settings ----------------------------------------------------------------------------
$("presetName").textContent = S.name || "Init";
function drawPower() {
  const on = S.values[DP.POWER] > 0.5;
  $("power").setAttribute("aria-pressed", String(on));
  $("power").textContent = on ? "ON" : "OFF";
}
watch(DP.POWER, drawPower);
async function power(on) {
  if (on) await startAudio();
  set(DP.POWER, on ? 1 : 0);
  keepAwake(on);
}
$("power").onclick = () => power(S.values[DP.POWER] < 0.5);
$("go").onclick = async () => { $("start").hidden = true; await power(true); };
$("home").onclick = () => { location.href = "../"; };
document.addEventListener("keydown", (e) => {
  if (e.code === "Space" && !e.target.closest("input, textarea")) { e.preventDefault(); $("power").click(); }
});
drawPower();

function savePresets() { try { localStorage.setItem("ison-presets", JSON.stringify(userPresets)); } catch (_) {} }
$("preset").onclick = () => {
  const mine = userPresets.find((p) => p.name === S.name);
  const list = el("div", { class: "list" }, el("div", { class: "sec" }, "FACTORY"),
    ...FACTORY.map((p) => el("button", { class: p.name === S.name ? "on" : "", onclick: () => { loadPreset(p, p.name); closeSheet(); } }, p.name)));
  if (userPresets.length) list.append(el("div", { class: "sec" }, "MINE (THIS BROWSER)"),
    ...userPresets.map((p) => el("button", { class: p.name === S.name ? "on" : "", onclick: () => { loadPreset(p, p.name); closeSheet(); } }, p.name)));
  list.append(el("div", { class: "sec" }, "THIS SOUND"),
    el("button", { onclick: () => {
      const n = prompt("Save the sound as", mine ? S.name : (S.name || "My sound") + " 2");
      if (!n) return;
      const p = { name: n.trim(), values: Array.from(S.values), mods: Array.from(S.mods) };
      userPresets = userPresets.filter((x) => x.name !== p.name).concat([p]);
      savePresets();
      S.name = p.name; $("presetName").textContent = p.name; persist(); closeSheet();
    } }, "Save as…"),
    mine ? el("button", { onclick: () => { mine.values = Array.from(S.values); mine.mods = Array.from(S.mods); savePresets(); closeSheet(); } }, `Save “${S.name}”`) : null,
    mine ? el("button", { onclick: () => { if (confirm(`Delete “${S.name}”?`)) { userPresets = userPresets.filter((x) => x !== mine); savePresets(); closeSheet(); } } }, `Delete “${S.name}”`) : null);
  sheet("Presets", list);
};

$("settings").onclick = () => {
  const body = el("div");
  const slider = (title, min, max, step, get, setTo, show) => {
    const out = el("span", {}, show(get()));
    const r = el("input", { type: "range", min: String(min), max: String(max), step: String(step), value: String(get()) });
    r.oninput = () => { setTo(Number(r.value)); out.textContent = show(Number(r.value)); };
    return el("label", { class: "field" }, el("div", { class: "lab" }, title, out), r);
  };
  body.append(
    slider("Voices per note", 1, 12, 1, () => S.layers, (n) => { S.layers = n; send({ t: "layers", n }); persist(); }, (n) => String(n)),
    el("p", { class: "hint", style: "padding: 0" }, "How many oscillators SWARM and CHOIR fade in on each chord tone. Fewer: less work for a phone."),
    slider("Reference A4", 400, 480, 0.1, () => S.values[DP.TUNE], (v) => set(DP.TUNE, v), (v) => v.toFixed(1) + " Hz"),
    el("div", { class: "list" },
      el("button", { onclick: () => {
        const r = document.documentElement, dark = (r.dataset.theme || "dark") === "dark";
        r.dataset.theme = dark ? "light" : "dark";
        try { localStorage.setItem("ison-theme", r.dataset.theme); } catch (_) {}
        for (let i = 0; i < COUNT; i++) changed(i);
      } }, "Light or dark theme", el("small", {}, "◐")),
      el("button", { onclick: () => { set(DP.JUST, S.values[DP.JUST] > 0.5 ? 0 : 1); closeSheet(); } }, "Just intonation",
        el("small", {}, S.values[DP.JUST] > 0.5 ? "on" : "off")),
      el("button", { onclick: () => {
        const on = localStorage.getItem("ison-awake") === "0";
        localStorage.setItem("ison-awake", on ? "1" : "0");
        keepAwake(on && S.values[DP.POWER] > 0.5);
        closeSheet();
      } }, "Keep the screen on while it plays", el("small", {}, localStorage.getItem("ison-awake") === "0" ? "off" : "on")),
      el("button", { onclick: () => { for (let l = 0; l < LFOS; l++) for (let i = 0; i < COUNT; i++) if (S.mods[l * COUNT + i]) setMod(l, i, 0); closeSheet(); } },
        "Clear all LFO routes"),
      el("button", { onclick: () => { location.href = "../manual/"; } }, "The manual", el("small", {}, "↗")),
      el("button", { onclick: () => { location.href = "../#get"; } }, "Ison for the Mac, the plugins, the FM-1", el("small", {}, "↗"))));
  sheet("Settings", body);
};

// a sound that played before (this browser) starts on a tap; the first screen says what it is
$("start").hidden = false;
requestAnimationFrame(frameLoop);
if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});
