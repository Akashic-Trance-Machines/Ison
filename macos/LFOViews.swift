import DroneDSP
import SwiftUI

/// Remembers one cycle of the LFO (used to draw the random shape).
final class LFOTrace {
    static let bins = 96
    var values = [Float](repeating: .nan, count: bins)
    var lastBin = -1
    var lastValue: Float = 0

    func record(phase: Float, value: Float) {
        let b = min(Int(phase * Float(Self.bins)), Self.bins - 1)
        if lastBin >= 0 && b != lastBin {
            // fill bins skipped since the last frame (wrapping at the cycle end)
            var steps = b - lastBin
            if steps < 0 { steps += Self.bins }
            if steps < Self.bins / 2 {
                for s in 1...steps {
                    let t = Float(s) / Float(steps)
                    values[(lastBin + s) % Self.bins] = lastValue + (value - lastValue) * t
                }
            }
        }
        values[b] = value
        lastBin = b
        lastValue = value
    }
}

/// Small scope in the LFO pod: one cycle of the shape scaled by depth,
/// a playhead at the current phase, and a lamp that pulses with the LFO.
struct LFOScope: View {
    @EnvironmentObject var m: SynthModel
    let trace: LFOTrace

    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 40.0)) { tl in
            Canvas { ctx, size in
                draw(&ctx, size)
                _ = tl.date
            }
        }
        .background(RoundedRectangle(cornerRadius: 7).fill(Color.black.opacity(0.55)))
        .overlay(RoundedRectangle(cornerRadius: 7).stroke(Theme.lfo.opacity(0.25)))
    }

    private func draw(_ ctx: inout GraphicsContext, _ size: CGSize) {
        let dsp = m.dsp
        let phase = drone_get_lfo_phase(dsp)
        let value = drone_get_lfo(dsp)
        let depth = m.values[PID.lfoDepth]
        let shape = Int(m.values[PID.lfoShape].rounded())
        trace.record(phase: phase, value: value)

        let inset: CGFloat = 5
        let w = size.width - 2 * inset, h = size.height - 2 * inset
        let midY = size.height / 2
        let amp = h / 2 - 1
        func pt(_ ph: Float, _ v: Float) -> CGPoint {
            CGPoint(x: inset + CGFloat(ph) * w, y: midY - CGFloat(v) * amp)
        }

        // centre line
        ctx.fill(Path(CGRect(x: inset, y: midY - 0.25, width: w, height: 0.5)), with: .color(.white.opacity(0.12)))

        // full-scale shape (dim) and depth-scaled shape (bright)
        let n = 64
        for (scale, alpha, lw) in [(Float(1), 0.18, 1.0), (max(depth, 0.03), 0.95, 1.6)] {
            var path = Path()
            var started = false
            for i in 0...n {
                let ph = Float(i) / Float(n)
                var v: Float
                if shape == 3 {
                    let b = min(i * LFOTrace.bins / n, LFOTrace.bins - 1)
                    v = trace.values[b]
                    // leave a gap just ahead of the playhead (old cycle)
                    let ahead = ph - phase
                    if v.isNaN || (ahead > 0 && ahead < 0.06) { started = false; continue }
                } else {
                    v = drone_lfo_shape(Int32(shape), ph)
                }
                let p = pt(ph, v * scale)
                if started { path.addLine(to: p) } else { path.move(to: p); started = true }
            }
            ctx.stroke(path, with: .color(Theme.lfo.opacity(alpha)), style: StrokeStyle(lineWidth: lw, lineJoin: .round))
        }

        // playhead and dot
        let x = inset + CGFloat(phase) * w
        ctx.fill(Path(CGRect(x: x - 0.5, y: inset, width: 1, height: h)), with: .color(.white.opacity(0.25)))
        let p = pt(phase, value * max(depth, 0.03))
        ctx.fill(Path(ellipseIn: CGRect(x: p.x - 3, y: p.y - 3, width: 6, height: 6)), with: .color(.white))

        // lamp
        let lamp = 0.15 + 0.85 * Double((value + 1) / 2) * Double(0.3 + 0.7 * depth)
        let lr = CGRect(x: size.width - 11, y: 4, width: 6, height: 6)
        ctx.fill(Path(ellipseIn: lr.insetBy(dx: -3, dy: -3)), with: .color(Theme.lfo.opacity(lamp * 0.35)))
        ctx.fill(Path(ellipseIn: lr), with: .color(Theme.lfo.opacity(lamp)))
    }
}

/// Moving dot on a knob's arc showing where the LFO has pushed it right now.
struct KnobModDot: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let size: CGFloat

    var body: some View {
        TimelineView(.animation(minimumInterval: 1.0 / 30.0)) { tl in
            Canvas { ctx, sz in
                let (lo, hi) = m.range(id)
                let norm = CGFloat((m.effective(id) - lo) / (hi - lo))
                let c = CGPoint(x: sz.width / 2, y: sz.height / 2)
                let ang = (135.0 + 270.0 * Double(norm)) * .pi / 180
                let r = size / 2 + 5.5
                let p = CGPoint(x: c.x + cos(ang) * r, y: c.y + sin(ang) * r)
                ctx.fill(Path(ellipseIn: CGRect(x: p.x - 3.2, y: p.y - 3.2, width: 6.4, height: 6.4)),
                         with: .color(.white))
                ctx.fill(Path(ellipseIn: CGRect(x: p.x - 2, y: p.y - 2, width: 4, height: 4)),
                         with: .color(Theme.lfo))
                _ = tl.date
            }
        }
        .allowsHitTesting(false)
    }
}
