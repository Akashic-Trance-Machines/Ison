import DroneDSP
import SwiftUI

/// The centre screen: key/scale, the notes both swarms are playing, both
/// wavetables, the formant curve of voice B over its overtones, and the vowel morph.
struct DisplayView: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 30.0)) { tl in
            Canvas { ctx, size in
                draw(&ctx, size, tl.date)
            }
        }
        .background(
            RoundedRectangle(cornerRadius: 12, style: .continuous)
                .fill(LinearGradient(colors: [Color(white: 0.02), Color(white: 0.045)],
                                     startPoint: .top, endPoint: .bottom))
        )
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).stroke(Theme.stroke, lineWidth: 1.5))
    }

    private func text(_ s: String, _ size: CGFloat, _ color: Color, weight: Font.Weight = .semibold,
                      mono: Bool = false) -> Text {
        Text(s).font(.system(size: size, weight: weight, design: mono ? .monospaced : .default))
            .foregroundColor(color)
    }

    private func frame(_ ctx: inout GraphicsContext, _ r: CGRect) {
        let p = Path(roundedRect: r, cornerRadius: 6)
        ctx.fill(p, with: .color(.white.opacity(0.025)))
        ctx.stroke(p, with: .color(.white.opacity(0.07)), lineWidth: 1)
    }

    private func draw(_ ctx: inout GraphicsContext, _ size: CGSize, _ date: Date) {
        let W = size.width
        let pad: CGFloat = 12
        let inner = W - 2 * pad
        let dsp = m.dsp
        let power = m.values[PID.power] > 0.5

        // ---- header ------------------------------------------------------
        let key = m.effective(PID.key), scale = m.effective(PID.scale)
        let title = Names.idx(Names.notes, key) + "  " + Names.idx(Names.scales, scale).uppercased()
        ctx.draw(text(title, 19, Theme.text, weight: .heavy), at: CGPoint(x: W / 2, y: 22), anchor: .center)

        let ca = m.effective(VA.chord), cb = m.effective(VB.chord)
        ctx.draw(text("A  " + Names.idx(Names.chords, ca), 9, Theme.a, weight: .bold),
                 at: CGPoint(x: pad, y: 44), anchor: .leading)
        ctx.draw(text(Names.chordNotes(key: key, scale: scale, chord: ca), 9, Theme.a.opacity(0.7), mono: true),
                 at: CGPoint(x: pad, y: 56), anchor: .leading)
        ctx.draw(text(Names.idx(Names.chords, cb) + "  B", 9, Theme.b, weight: .bold),
                 at: CGPoint(x: W - pad, y: 44), anchor: .trailing)
        ctx.draw(text(Names.chordNotes(key: key, scale: scale, chord: cb), 9, Theme.b.opacity(0.7), mono: true),
                 at: CGPoint(x: W - pad, y: 56), anchor: .trailing)

        // meter
        let peak = drone_get_peak(dsp)
        m.meter = max(peak, m.meter * 0.88)
        let mw: CGFloat = 46
        let mr = CGRect(x: W - pad - mw, y: 10, width: mw, height: 4)
        ctx.fill(Path(roundedRect: mr, cornerRadius: 2), with: .color(.white.opacity(0.08)))
        let db = 20 * log10(max(m.meter, 1e-5))
        let lvl = CGFloat(max(0, min(1, (db + 48) / 48)))
        ctx.fill(Path(roundedRect: CGRect(x: mr.minX, y: mr.minY, width: mw * lvl, height: 4), cornerRadius: 2),
                 with: .color(db > -1.5 ? .red : Theme.master.opacity(0.75)))
        if !power {
            ctx.draw(text("STANDBY", 8, Theme.dim, weight: .heavy), at: CGPoint(x: pad, y: 14), anchor: .leading)
        }

        // ---- note strip --------------------------------------------------
        let ns = CGRect(x: pad, y: 66, width: inner, height: 34)
        frame(&ctx, ns)
        let lowMidi: Float = 24, highMidi: Float = 96
        func nx(_ midi: Float) -> CGFloat { ns.minX + 4 + CGFloat((midi - lowMidi) / (highMidi - lowMidi)) * (ns.width - 8) }
        var scaleSet = Set<Int>()
        var degs = [Int32](repeating: 0, count: 8)
        let nd = Int(drone_chord_semitones(Int32(scale.rounded()), 11, &degs)) // 9th chord spans 1,3,5,7,9
        for i in 0..<nd { scaleSet.insert((Int(key.rounded()) + Int(degs[i])) % 12) }
        for midi in Int(lowMidi)...Int(highMidi) {
            let pc = midi % 12
            let black = [1, 3, 6, 8, 10].contains(pc)
            let x = nx(Float(midi))
            if black {
                ctx.fill(Path(CGRect(x: x - 1.2, y: ns.minY + 3, width: 2.4, height: ns.height - 6)),
                         with: .color(.white.opacity(0.035)))
            }
            if pc == Int(key.rounded()) {
                ctx.fill(Path(CGRect(x: x - 0.5, y: ns.minY + 2, width: 1, height: ns.height - 4)),
                         with: .color(.white.opacity(0.18)))
            } else if scaleSet.contains(pc) {
                ctx.fill(Path(ellipseIn: CGRect(x: x - 1, y: ns.maxY - 5, width: 2, height: 2)),
                         with: .color(.white.opacity(0.22)))
            }
        }
        var mid = [Float](repeating: 0, count: 32), gain = mid, cents = mid
        for v in 0..<2 {
            _ = drone_get_osc_state(dsp, Int32(v), &mid, &gain, &cents)
            let color = v == 0 ? Theme.a : Theme.b
            let y0 = v == 0 ? ns.minY + 4 : ns.midY + 1
            let h = ns.height / 2 - 5
            for i in 0..<30 where gain[i] > 0.01 {
                let x = nx(mid[i] + cents[i] / 100)
                ctx.fill(Path(CGRect(x: x - 0.8, y: y0 + h * CGFloat(1 - min(gain[i], 1)), width: 1.6,
                                     height: h * CGFloat(min(gain[i], 1)))),
                         with: .color(color.opacity(Double(0.35 + 0.65 * min(gain[i], 1)))))
            }
        }

        // ---- wavetables --------------------------------------------------
        let wy: CGFloat = 108, wh: CGFloat = 62, gap: CGFloat = 8
        let ww = (inner - gap) / 2
        var wave = [Float](repeating: 0, count: 120)
        for v in 0..<2 {
            let ids = v == 0 ? VA : VB
            let r = CGRect(x: pad + CGFloat(v) * (ww + gap), y: wy, width: ww, height: wh)
            frame(&ctx, r)
            let table = m.effective(ids.wave), pos = m.effective(ids.pos)
            drone_get_wave(Int32(table.rounded()), pos, &wave, Int32(wave.count))
            let peakW = max(wave.map { abs($0) }.max() ?? 1, 1e-3)
            var path = Path()
            for i in 0..<wave.count {
                let x = r.minX + 6 + CGFloat(i) / CGFloat(wave.count - 1) * (r.width - 12)
                let y = r.midY + 4 - CGFloat(wave[i] / peakW) * (r.height / 2 - 12)
                if i == 0 { path.move(to: CGPoint(x: x, y: y)) } else { path.addLine(to: CGPoint(x: x, y: y)) }
            }
            let color = v == 0 ? Theme.a : Theme.b
            ctx.stroke(path, with: .color(color), style: StrokeStyle(lineWidth: 1.6, lineJoin: .round))
            ctx.draw(text(Names.idx(Names.waves, table).uppercased(), 8, color.opacity(0.8), weight: .heavy),
                     at: CGPoint(x: r.minX + 6, y: r.minY + 8), anchor: .leading)
            ctx.draw(text(Names.pct(pos), 8, Theme.dim, mono: true),
                     at: CGPoint(x: r.maxX - 6, y: r.minY + 8), anchor: .trailing)
            // position marker along the bottom edge
            let px = r.minX + 6 + CGFloat(pos) * (r.width - 12)
            ctx.fill(Path(ellipseIn: CGRect(x: px - 2, y: r.maxY - 4, width: 4, height: 4)), with: .color(color))
        }

        // ---- formant curve of voice B over its overtones ----------------
        let fr = CGRect(x: pad, y: 178, width: inner, height: 84)
        frame(&ctx, fr)
        let vowelOn = m.effective(VB.vowelOn) > 0.5
        var fhz = [Float](repeating: 0, count: 5), famp = fhz, fq = fhz
        drone_get_formants(dsp, 1, &fhz, &famp, &fq)
        let fLo: Float = 50, fHi: Float = 6000
        func fx(_ f: Float) -> CGFloat { fr.minX + 4 + CGFloat(log(f / fLo) / log(fHi / fLo)) * (fr.width - 8) }
        func resp(_ f: Float) -> Float {
            var s: Float = 0
            for i in 0..<5 where fhz[i] > 0 {
                let r = f / fhz[i] - fhz[i] / f
                s += famp[i] / sqrt(1 + fq[i] * fq[i] * r * r)
            }
            return s
        }
        func ry(_ s: Float) -> CGFloat {
            let db = 20 * log10(max(s, 1e-4))
            let t = CGFloat(max(0, min(1, (db + 42) / 44)))
            return fr.maxY - 6 - t * (fr.height - 20)
        }
        for f in [100, 200, 500, 1000, 2000, 5000] as [Float] {
            let x = fx(f)
            ctx.fill(Path(CGRect(x: x, y: fr.minY + 14, width: 0.6, height: fr.height - 18)),
                     with: .color(.white.opacity(0.05)))
            ctx.draw(text(Names.hz(f), 7, Theme.dim.opacity(0.7), mono: true),
                     at: CGPoint(x: x + 2, y: fr.maxY - 5), anchor: .leading)
        }
        // overtones of voice B's lowest active note
        _ = drone_get_osc_state(dsp, 1, &mid, &gain, &cents)
        var root: Float = 200
        for i in 0..<30 where gain[i] > 0.05 { root = min(root, mid[i]) }
        let tune = m.values[PID.tuneRef]
        let f0 = tune * powf(2, (root - 69) / 12)
        if root < 200 {
            var k: Float = 1
            while f0 * k < fHi {
                let f = f0 * k
                if f > fLo {
                    let x = fx(f)
                    let top = vowelOn ? ry(resp(f)) : fr.minY + 40
                    ctx.fill(Path(CGRect(x: x - 0.6, y: top, width: 1.2, height: fr.maxY - 6 - top)),
                             with: .color(Theme.b.opacity(vowelOn ? 0.55 : 0.2)))
                }
                k += 1
            }
        }
        if vowelOn {
            var curve = Path()
            var area = Path()
            area.move(to: CGPoint(x: fx(fLo), y: fr.maxY - 6))
            for i in 0...140 {
                let f = fLo * powf(fHi / fLo, Float(i) / 140)
                let p = CGPoint(x: fx(f), y: ry(resp(f)))
                if i == 0 { curve.move(to: p) } else { curve.addLine(to: p) }
                area.addLine(to: p)
            }
            area.addLine(to: CGPoint(x: fx(fHi), y: fr.maxY - 6))
            area.closeSubpath()
            ctx.fill(area, with: .linearGradient(Gradient(colors: [Theme.b.opacity(0.28), Theme.b.opacity(0.0)]),
                                                 startPoint: CGPoint(x: 0, y: fr.minY),
                                                 endPoint: CGPoint(x: 0, y: fr.maxY)))
            ctx.stroke(curve, with: .color(Theme.b), lineWidth: 1.4)
        }
        ctx.draw(text(vowelOn ? "FORMANTS · OVERTONES" : "VOWEL FILTER OFF", 8, Theme.b.opacity(0.8), weight: .heavy),
                 at: CGPoint(x: fr.minX + 6, y: fr.minY + 8), anchor: .leading)

        // ---- vowel morph -------------------------------------------------
        let vr = CGRect(x: pad, y: 270, width: inner, height: 44)
        frame(&ctx, vr)
        let v1 = m.effective(VB.vowel1), v2 = m.effective(VB.vowel2), mix = m.effective(VB.vmix)
        let box: CGFloat = 32
        let alpha = vowelOn ? 1.0 : 0.35
        for (i, v) in [v1, v2].enumerated() {
            let bx = i == 0 ? vr.minX + 6 : vr.maxX - 6 - box
            let br = CGRect(x: bx, y: vr.midY - box / 2, width: box, height: box)
            ctx.fill(Path(roundedRect: br, cornerRadius: 5), with: .color(Theme.b.opacity(0.85 * alpha)))
            ctx.draw(text(Names.idx(Names.vowels, v), 17, .black, weight: .heavy), at: CGPoint(x: br.midX, y: br.midY),
                     anchor: .center)
        }
        let tx0 = vr.minX + 6 + box + 14, tx1 = vr.maxX - 6 - box - 14
        ctx.fill(Path(CGRect(x: tx0, y: vr.midY - 0.5, width: tx1 - tx0, height: 1)),
                 with: .color(.white.opacity(0.18)))
        let dx = tx0 + CGFloat(mix) * (tx1 - tx0)
        var diamond = Path()
        diamond.move(to: CGPoint(x: dx, y: vr.midY - 8))
        diamond.addLine(to: CGPoint(x: dx + 7, y: vr.midY))
        diamond.addLine(to: CGPoint(x: dx, y: vr.midY + 8))
        diamond.addLine(to: CGPoint(x: dx - 7, y: vr.midY))
        diamond.closeSubpath()
        ctx.fill(diamond, with: .color(Theme.text.opacity(alpha)))
        let word = Names.idx(Names.vowelWords, mix < 0.5 ? v1 : v2)
        ctx.draw(text("\(word)", 8, Theme.dim, mono: true), at: CGPoint(x: (tx0 + tx1) / 2, y: vr.maxY - 6),
                 anchor: .center)

        _ = date
    }
}
