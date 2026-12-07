import DroneDSP
import SwiftUI

/// Remembers one cycle of an LFO (to draw the random shape as it goes).
final class LFOTrace {
    static let bins = 96
    var values = [Float](repeating: .nan, count: bins)
    var lastBin = -1
    var lastValue: Float = 0

    func record(phase: Float, value: Float) {
        let b = min(Int(phase * Float(Self.bins)), Self.bins - 1)
        if lastBin >= 0 && b != lastBin {
            var steps = b - lastBin
            if steps < 0 { steps += Self.bins }
            if steps < Self.bins / 2 {
                for s in 1...steps {
                    values[(lastBin + s) % Self.bins] = lastValue + (value - lastValue) * Float(s) / Float(steps)
                }
            }
        }
        values[b] = value
        lastBin = b
        lastValue = value
    }
}

private func text(_ s: String, _ size: CGFloat, _ color: Color, _ weight: Font.Weight = .bold) -> Text {
    Text(s).font(Theme.label(size, weight)).foregroundColor(color)
}

/// Animated canvas at 30 frames a second.
struct Live<Content: View>: View {
    @ViewBuilder var content: (Date) -> Content
    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 30.0)) { tl in content(tl.date) }
    }
}

// MARK: - A voice's wavetable, stacked in depth as in Serum

struct WavetableView: View {
    @EnvironmentObject var m: SynthModel
    let voice: Int

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date // (uses the tick: SwiftUI draws it again each one)
                drawGrid(&ctx, size)
                let ids = voice == 0 ? VA : VB
                let tint = Theme.voice(voice)
                let pos = m.effective(ids.pos)
                var wave = [Float](repeating: 0, count: 96)
                let frames = 8
                let w = size.width - 70, h = size.height - 40
                func trace(_ p: Float, _ k: CGFloat) -> (Path, Path) {
                    drone_get_voice_wave(m.dsp, Int32(voice), p, &wave, 96)
                    let peak = max(wave.map { abs($0) }.max() ?? 1, 1e-3)
                    let x0 = 16 + k * 44, y0 = size.height - 22 - k * 34
                    var line = Path(), area = Path()
                    area.move(to: CGPoint(x: x0, y: y0))
                    for i in 0..<wave.count {
                        let pt = CGPoint(x: x0 + CGFloat(i) / 95 * w, y: y0 - CGFloat(wave[i] / peak) * h * 0.32)
                        if i == 0 { line.move(to: pt) } else { line.addLine(to: pt) }
                        area.addLine(to: pt)
                    }
                    area.addLine(to: CGPoint(x: x0 + w, y: y0))
                    area.closeSubpath()
                    return (line, area)
                }
                for f in stride(from: frames - 1, through: 0, by: -1) {
                    let p = Float(f) / Float(frames - 1)
                    let (line, _) = trace(p, CGFloat(p))
                    ctx.stroke(line, with: .color(tint.opacity(0.22)), lineWidth: 1)
                }
                let (line, area) = trace(pos, CGFloat(pos))
                ctx.fill(area, with: .color(tint.opacity(0.22)))
                ctx.stroke(line, with: .color(tint), style: StrokeStyle(lineWidth: 2, lineJoin: .round))
                ctx.draw(text(Names.idx(Names.waves, m.effective(ids.wave)).uppercased(), 10, tint, .heavy),
                         at: CGPoint(x: 8, y: 10), anchor: .leading)
                ctx.draw(Text(Names.pct(pos)).font(Theme.mono(9)).foregroundColor(Theme.dim),
                         at: CGPoint(x: size.width - 8, y: 10), anchor: .trailing)
            }
        }
    }
}

// MARK: - The vowel: formants over voice B's overtones, and the morph between two vowels

struct VowelView: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date // (uses the tick: SwiftUI draws it again each one)
                drawGrid(&ctx, size)
                let on = m.effective(VB.vowelOn) > 0.5
                var hz = [Float](repeating: 0, count: 5), amp = hz, q = hz
                drone_get_formants(m.dsp, 1, &hz, &amp, &q)
                let fLo: Float = 50, fHi: Float = 6000
                let top: CGFloat = 8, bottom = size.height - 34
                func fx(_ f: Float) -> CGFloat { 6 + CGFloat(log(f / fLo) / log(fHi / fLo)) * (size.width - 12) }
                func resp(_ f: Float) -> Float {
                    var s: Float = 0
                    for i in 0..<5 where hz[i] > 0 {
                        let r = f / hz[i] - hz[i] / f
                        s += amp[i] / sqrt(1 + q[i] * q[i] * r * r)
                    }
                    return s
                }
                func ry(_ s: Float) -> CGFloat {
                    let db = 20 * log10(max(s, 1e-4))
                    return bottom - CGFloat(max(0, min(1, (db + 42) / 44))) * (bottom - top)
                }
                var mid = [Float](repeating: 0, count: PID.oscs), gain = mid, cents = mid
                _ = drone_get_osc_state(m.dsp, 1, &mid, &gain, &cents)
                var root: Float = 200
                for i in 0..<PID.oscs where gain[i] > 0.05 { root = min(root, mid[i]) }
                let f0 = m.values[PID.tuneRef] * powf(2, (root - 69) / 12)
                if root < 200 {
                    var k: Float = 1
                    while f0 * k < fHi {
                        let f = f0 * k
                        if f > fLo {
                            let y = on ? ry(resp(f)) : bottom - 20
                            ctx.fill(Path(CGRect(x: fx(f) - 0.6, y: y, width: 1.2, height: bottom - y)),
                                     with: .color(Theme.b.opacity(on ? 0.5 : 0.18)))
                        }
                        k += 1
                    }
                }
                if on {
                    var curve = Path(), area = Path()
                    area.move(to: CGPoint(x: fx(fLo), y: bottom))
                    for i in 0...140 {
                        let f = fLo * powf(fHi / fLo, Float(i) / 140)
                        let p = CGPoint(x: fx(f), y: ry(resp(f)))
                        if i == 0 { curve.move(to: p) } else { curve.addLine(to: p) }
                        area.addLine(to: p)
                    }
                    area.addLine(to: CGPoint(x: fx(fHi), y: bottom))
                    area.closeSubpath()
                    ctx.fill(area, with: .color(Theme.b.opacity(0.2)))
                    ctx.stroke(curve, with: .color(Theme.b), lineWidth: 1.6)
                } else {
                    ctx.draw(text("VOWEL FILTER OFF", 11, Theme.dim, .heavy), at: CGPoint(x: size.width / 2, y: size.height / 2 - 14))
                }
                // the morph
                let v1 = m.effective(VB.vowel1), v2 = m.effective(VB.vowel2), mix = m.effective(VB.vmix)
                let y = size.height - 16, box: CGFloat = 22
                for (i, v) in [v1, v2].enumerated() {
                    let r = CGRect(x: i == 0 ? 6 : size.width - 6 - box, y: y - box / 2, width: box, height: box)
                    ctx.fill(Path(roundedRect: r, cornerRadius: 3), with: .color(Theme.b.opacity(on ? 0.9 : 0.3)))
                    ctx.draw(text(Names.idx(Names.vowels, v), 13, Theme.p.display, .heavy), at: CGPoint(x: r.midX, y: r.midY))
                }
                let x0 = 6 + box + 10, x1 = size.width - 6 - box - 10
                ctx.fill(Path(CGRect(x: x0, y: y - 0.5, width: x1 - x0, height: 1)), with: .color(Theme.p.line))
                let dx = x0 + CGFloat(mix) * (x1 - x0)
                var d = Path()
                d.move(to: CGPoint(x: dx, y: y - 6))
                d.addLine(to: CGPoint(x: dx + 5, y: y))
                d.addLine(to: CGPoint(x: dx, y: y + 6))
                d.addLine(to: CGPoint(x: dx - 5, y: y))
                d.closeSubpath()
                ctx.fill(d, with: .color(Theme.text))
            }
        }
    }
}

// MARK: - Space: where every oscillator sits, and the reverb's tail

struct SpaceView: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date // (uses the tick: SwiftUI draws it again each one)
                drawGrid(&ctx, size, cols: 4, rows: 4)
                // the reverb's tail over 20 s, as wide as the decay
                let decay = 2 * powf(20, m.values[PID.revDecay]), rv = m.values[PID.reverb]
                var tail = Path()
                tail.move(to: CGPoint(x: 0, y: size.height))
                for i in 0...60 {
                    let t = Float(i) / 60 * 20
                    let a = powf(10, -3 * t / decay) * (0.25 + 0.75 * rv)
                    tail.addLine(to: CGPoint(x: CGFloat(i) / 60 * size.width, y: size.height - CGFloat(a) * size.height * 0.7))
                }
                tail.addLine(to: CGPoint(x: size.width, y: size.height))
                tail.closeSubpath()
                ctx.fill(tail, with: .color(Theme.p.fx.opacity(0.14)))
                // shimmer: rising octaves
                let sh = m.values[PID.shimmer]
                for k in 1...3 where sh > Float(k) * 0.25 - 0.2 {
                    let w = size.width * CGFloat(k) * 0.22
                    ctx.fill(Path(CGRect(x: size.width / 2 - w / 2, y: 10 + CGFloat(3 - k) * 7, width: w, height: 1.5)),
                             with: .color(Theme.lfo(0).opacity(0.5)))
                }
                ctx.fill(Path(CGRect(x: size.width / 2, y: 0, width: 1, height: size.height)), with: .color(Theme.p.line))
                ctx.draw(text("L", 9, Theme.dim), at: CGPoint(x: 9, y: 10))
                ctx.draw(text("R", 9, Theme.dim), at: CGPoint(x: size.width - 9, y: 10))
                var mid = [Float](repeating: 0, count: PID.oscs), gain = mid, cents = mid, pan = mid
                for v in 0..<2 {
                    _ = drone_get_osc_state(m.dsp, Int32(v), &mid, &gain, &cents)
                    drone_get_osc_pan(m.dsp, Int32(v), &pan)
                    for i in 0..<PID.oscs where gain[i] > 0.03 {
                        let g = CGFloat(min(gain[i], 1))
                        let x = size.width / 2 + CGFloat(pan[i]) * (size.width / 2 - 12)
                        let y = size.height - 8 - CGFloat((mid[i] - 24) / 72) * (size.height - 16)
                        let r = 1.5 + g * 3.5
                        ctx.fill(Path(ellipseIn: CGRect(x: x - r, y: y - r, width: 2 * r, height: 2 * r)),
                                 with: .color(Theme.voice(v).opacity(Double(0.45 + 0.55 * g))))
                    }
                }
            }
        }
    }
}

// MARK: - Key and chords

struct KeyView: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date // (uses the tick: SwiftUI draws it again each one)
                drawGrid(&ctx, size)
                let key = m.effective(PID.key), scale = m.effective(PID.scale)
                ctx.draw(Text(Names.idx(Names.notes, key) + "  " + Names.idx(Names.scales, scale).uppercased())
                    .font(Theme.label(26, .heavy)).foregroundColor(Theme.p.key),
                         at: CGPoint(x: 12, y: 24), anchor: .leading)
                let step = Int(drone_get_seq_step(m.dsp))
                for v in 0..<2 {
                    var out = [Int32](repeating: 0, count: 8)
                    let n = Int(drone_voice_semitones(m.dsp, Int32(v), &out))
                    let ids = v == 0 ? VA : VB
                    let y: CGFloat = 52 + CGFloat(v) * 16
                    ctx.draw(text(v == 0 ? "A" : "B", 11, Theme.voice(v), .heavy), at: CGPoint(x: 12, y: y), anchor: .leading)
                    ctx.draw(text(Names.idx(Names.chords, m.effective(ids.chord)).uppercased(), 11, Theme.voice(v)),
                             at: CGPoint(x: 26, y: y), anchor: .leading)
                    ctx.draw(Text(Names.noteNames(key: key, semis: (0..<n).map { Int(out[$0]) }))
                        .font(Theme.mono(10, .semibold)).foregroundColor(Theme.dim),
                             at: CGPoint(x: 120, y: y), anchor: .leading)
                }
                if step >= 0 {
                    let deg = Int(m.values[PID.seqDeg(step)])
                    ctx.draw(text(Names.roman(scale: scale, degree: deg), 24, Theme.p.seq, .heavy),
                             at: CGPoint(x: size.width - 14, y: 24), anchor: .trailing)
                    let prog = CGFloat(drone_get_seq_progress(m.dsp))
                    ctx.fill(Path(CGRect(x: size.width - 74, y: 42, width: 60, height: 3)), with: .color(Theme.p.line))
                    ctx.fill(Path(CGRect(x: size.width - 74, y: 42, width: 60 * prog, height: 3)), with: .color(Theme.p.seq))
                }
                // the note strip: every oscillator of both voices, on keys
                let strip = CGRect(x: 8, y: size.height - 34, width: size.width - 16, height: 28)
                func nx(_ midi: Float) -> CGFloat { strip.minX + CGFloat((midi - 24) / 72) * strip.width }
                for midi in 24...96 where [1, 3, 6, 8, 10].contains(midi % 12) {
                    ctx.fill(Path(CGRect(x: nx(Float(midi)) - 1.2, y: strip.minY, width: 2.4, height: strip.height)),
                             with: .color(Theme.p.grid))
                }
                var mid = [Float](repeating: 0, count: PID.oscs), gain = mid, cents = mid
                for v in 0..<2 {
                    _ = drone_get_osc_state(m.dsp, Int32(v), &mid, &gain, &cents)
                    let y0 = v == 0 ? strip.minY : strip.midY + 1, h = strip.height / 2 - 1
                    for i in 0..<PID.oscs where gain[i] > 0.01 {
                        let g = CGFloat(min(gain[i], 1))
                        ctx.fill(Path(CGRect(x: nx(mid[i] + cents[i] / 100) - 0.8, y: y0 + h * (1 - g), width: 1.6, height: h * g)),
                                 with: .color(Theme.voice(v).opacity(Double(0.35 + 0.65 * g))))
                    }
                }
            }
        }
    }
}

// MARK: - An LFO's graph: one cycle at its depth, a dot where it is

struct LFOGraph: View {
    @EnvironmentObject var m: SynthModel
    let lfo: Int

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date // (uses the tick: SwiftUI draws it again each one)
                drawGrid(&ctx, size, cols: 8, rows: 4)
                let phase = drone_get_lfo_phase_n(m.dsp, Int32(lfo)), value = drone_get_lfo_n(m.dsp, Int32(lfo))
                let depth = max(m.values[PID.lfo(lfo, 2)], 0.04)
                let shape = Int(m.values[PID.lfo(lfo, 0)].rounded())
                let trace = m.lfoTraces[lfo]
                trace.record(phase: phase, value: value)
                let tint = Theme.lfo(lfo)
                let inset: CGFloat = 8, mid = size.height / 2, amp = size.height / 2 - 12
                func pt(_ ph: Float, _ v: Float) -> CGPoint {
                    CGPoint(x: inset + CGFloat(ph) * (size.width - 2 * inset), y: mid - CGFloat(v) * amp)
                }
                var line = Path(), area = Path()
                var started = false
                area.move(to: pt(0, 0))
                for i in 0...120 {
                    let ph = Float(i) / 120
                    var v: Float
                    if shape >= Int(DRONE_LFO_RANDOM_FIRST) { // (random: the trace of what it did)
                        let b = min(i * LFOTrace.bins / 120, LFOTrace.bins - 1)
                        v = trace.values[b]
                        let ahead = ph - phase
                        if v.isNaN || (ahead > 0 && ahead < 0.05) { started = false; continue }
                    } else {
                        v = drone_lfo_shape(Int32(shape), ph)
                    }
                    let p = pt(ph, v * depth)
                    if started { line.addLine(to: p) } else { line.move(to: p); started = true }
                    area.addLine(to: p)
                }
                area.addLine(to: pt(1, 0))
                area.closeSubpath()
                if shape < Int(DRONE_LFO_RANDOM_FIRST) { ctx.fill(area, with: .color(tint.opacity(0.16))) }
                ctx.stroke(line, with: .color(tint), style: StrokeStyle(lineWidth: 2, lineJoin: .round))
                let x = pt(phase, 0).x
                ctx.fill(Path(CGRect(x: x, y: 4, width: 1, height: size.height - 8)), with: .color(Theme.p.line))
                let dot = pt(phase, value * depth)
                ctx.fill(Path(ellipseIn: CGRect(x: dot.x - 4, y: dot.y - 4, width: 8, height: 8)), with: .color(Theme.p.pointer))
                ctx.stroke(Path(ellipseIn: CGRect(x: dot.x - 4, y: dot.y - 4, width: 8, height: 8)), with: .color(tint), lineWidth: 1.5)
            }
        }
    }
}

/// A small live dot in an LFO's colour that pulses with it.
struct LFOLamp: View {
    @EnvironmentObject var m: SynthModel
    let lfo: Int
    var body: some View {
        Live { _ in
            let v = drone_get_lfo_n(m.dsp, Int32(lfo))
            Circle().fill(Theme.lfo(lfo).opacity(Double(0.3 + 0.7 * (v + 1) / 2)))
                .frame(width: 9, height: 9)
        }
    }
}

// MARK: - The output meter

struct Meter: View {
    @EnvironmentObject var m: SynthModel
    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date // (uses the tick: SwiftUI draws it again each one)
                let peak = drone_get_peak(m.dsp)
                m.meter = max(peak, m.meter * 0.88)
                let db = 20 * log10(max(m.meter, 1e-5))
                let lvl = CGFloat(max(0, min(1, (db + 48) / 48)))
                ctx.fill(Path(roundedRect: CGRect(origin: .zero, size: size), cornerRadius: 2), with: .color(Theme.p.field))
                let h = size.height * lvl
                ctx.fill(Path(CGRect(x: 1, y: size.height - h, width: size.width - 2, height: h)),
                         with: .linearGradient(Gradient(colors: [Theme.b, Theme.p.seq, Theme.p.fx]),
                                               startPoint: CGPoint(x: 0, y: size.height), endPoint: CGPoint(x: 0, y: 0)))
            }
        }
    }
}

// MARK: - Breathing: each singer of Choir B, a row; the last seconds scrolling

/// Each singer's (oscillator slot's) breath over the last seconds, kept per slot, and whether it sounded then:
/// a chord change never starts the picture again, it only greys a row while that singer is between notes.
final class BreathHistory {
    static let length = 240
    var rows: [[Float]] = Array(repeating: [], count: PID.oscs)
    var heard: [[Bool]] = Array(repeating: [], count: PID.oscs)
    var last = Date.distantPast

    func record(_ breath: [Float], _ gain: [Float]) {
        for k in 0..<PID.oscs {
            rows[k].append(breath[k])
            heard[k].append(gain[k] > 0.01)
            if rows[k].count > Self.length {
                rows[k].removeFirst(rows[k].count - Self.length)
                heard[k].removeFirst(heard[k].count - Self.length)
            }
        }
    }
}

struct BreathView: View {
    @EnvironmentObject var m: SynthModel
    @StateObject private var holder = BreathHolder()

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date
                drawGrid(&ctx, size, cols: 8, rows: 2)
                let h = holder.history
                var br = [Float](repeating: 0, count: PID.oscs), mid = br, gain = br, cents = br
                drone_get_osc_breath(m.dsp, 1, &br)
                _ = drone_get_osc_state(m.dsp, 1, &mid, &gain, &cents)
                if Date().timeIntervalSince(h.last) > 0.08 { // a column every 80 ms
                    h.last = Date()
                    h.record(br, gain)
                }
                // every singer the chord type and CHOIR can use, a row each, in a fixed order: the rows change
                // only when CHOIR (or the chord type) is turned; a singer between notes is drawn grey
                var slots = [Int32](repeating: 0, count: PID.oscs)
                let n = Int(drone_breath_slots(m.dsp, 1, &slots))
                let singers = slots.prefix(n).map(Int.init)
                let rowH = (size.height - 8) / CGFloat(max(1, singers.count)), cw = (size.width - 12) / CGFloat(BreathHistory.length)
                let gap: CGFloat = rowH > 4 ? 1 : 0
                for (r, k) in singers.enumerated() {
                    let y = 4 + CGFloat(r) * rowH, row = h.rows[k], heard = h.heard[k]
                    for (i, v) in row.enumerated() {
                        let x = 6 + CGFloat(BreathHistory.length - row.count + i) * cw
                        let on = heard[i]
                        if v < 0 {
                            ctx.fill(Path(CGRect(x: x, y: y + rowH - 2, width: cw + 0.5, height: min(2, rowH))),
                                     with: .color(on ? Theme.p.fx.opacity(0.7) : Theme.dim.opacity(0.35)))
                        } else {
                            let bh = CGFloat(v) * (rowH - gap)
                            let c = on ? Theme.b.opacity(v > 0.99 ? 0.75 : 0.4) : Theme.dim.opacity(0.28)
                            ctx.fill(Path(CGRect(x: x, y: y + rowH - bh, width: cw + 0.5, height: bh)), with: .color(c))
                        }
                    }
                }
                if m.values[PID.breathe] <= 0 {
                    ctx.draw(Text("BREATHE IS OFF  ·  TURN IT UP IN CHOIR B").font(Theme.label(11, .heavy)).foregroundColor(Theme.text),
                             at: CGPoint(x: size.width / 2, y: size.height / 2))
                }
            }
        }
    }
}

final class BreathHolder: ObservableObject {
    let history = BreathHistory()
}
