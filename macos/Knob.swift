import AppKit
import SwiftUI

enum Theme {
    static let bg = Color(red: 0.065, green: 0.065, blue: 0.075)
    static let panel = Color.white.opacity(0.035)
    static let stroke = Color.white.opacity(0.09)
    static let text = Color(white: 0.86)
    static let dim = Color(white: 0.48)
    static let a = Color(red: 0.98, green: 0.66, blue: 0.30)
    static let b = Color(red: 0.38, green: 0.84, blue: 0.86)
    static let lfo = Color(red: 0.80, green: 0.52, blue: 1.0)
    static let master = Color(white: 0.92)
}

/// Rotary control. Drag up/right to increase (⇧ = fine).
/// ⌥-drag, or drag while LFO ASSIGN is on, sets how much the LFO moves it.
/// Double-click resets (the value, or the LFO amount in assign mode).
struct Knob: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let label: String
    var size: CGFloat = 44
    var tint: Color = Theme.master
    var format: ((Float) -> String)?

    // (@State is a macro that needs Xcode's plugins; a small state object avoids it.)
    @StateObject private var st = KnobState()

    var body: some View {
        let (lo, hi) = m.range(id)
        let v = m.values[id]
        let norm = CGFloat((v - lo) / (hi - lo))
        let mod = CGFloat(m.mods[id])
        let st = self.st
        let editing = st.start != nil
        let modDrag = st.modDrag
        let hover = st.hover

        VStack(spacing: 2) {
            KnobFace(norm: norm, mod: mod, tint: tint, assign: m.lfoAssign, size: size)
                .frame(width: size + 14, height: size + 14)
                .overlay {
                    if mod != 0 && m.values[PID.lfoDepth] > 0 {
                        KnobModDot(id: id, size: size)
                    }
                }
                .contentShape(Circle())
                .gesture(
                    DragGesture(minimumDistance: 1)
                        .onChanged { g in
                            if st.start == nil {
                                st.modDrag = m.lfoAssign || NSEvent.modifierFlags.contains(.option)
                                st.start = st.modDrag ? m.mods[id] : Float(norm)
                            }
                            let s0 = st.start ?? 0
                            let fine: Float = NSEvent.modifierFlags.contains(.shift) ? 0.2 : 1
                            let d = Float(g.translation.width - g.translation.height) / 220 * fine
                            if st.modDrag {
                                m.setMod(id, s0 + d * 2)
                            } else {
                                m.set(id, lo + min(max(s0 + d, 0), 1) * (hi - lo))
                            }
                        }
                        .onEnded { _ in st.start = nil }
                )
                .onTapGesture(count: 2) {
                    if m.lfoAssign || NSEvent.modifierFlags.contains(.option) {
                        m.setMod(id, 0)
                    } else {
                        m.set(id, m.defaults[id])
                    }
                }
                .onHover { st.hover = $0 }

            Text(label)
                .font(.system(size: 9, weight: .bold))
                .tracking(1.1)
                .foregroundColor(Theme.text)
                .lineLimit(1)
                .fixedSize()

            Group {
                if editing && modDrag {
                    Text(String(format: "LFO %+d%%", Int((mod * 100).rounded())))
                        .foregroundColor(Theme.lfo)
                } else if let format {
                    Text(format(v)).foregroundColor(tint.opacity(0.9))
                } else {
                    Text(Names.pct(Float(norm)))
                        .foregroundColor(Theme.dim)
                        .opacity(hover || editing ? 1 : 0)
                }
            }
            .font(.system(size: 9, weight: .medium, design: .monospaced))
            .lineLimit(1)
            .fixedSize()
            .frame(height: 11)
        }
    }
}

final class KnobState: ObservableObject {
    @Published var start: Float?
    @Published var modDrag = false
    @Published var hover = false
}

struct KnobFace: View {
    let norm: CGFloat
    let mod: CGFloat
    let tint: Color
    let assign: Bool
    let size: CGFloat

    var body: some View {
        Canvas { ctx, sz in
            let c = CGPoint(x: sz.width / 2, y: sz.height / 2)
            let r = size / 2
            let a0 = 135.0, sweep = 270.0

            func arc(_ from: CGFloat, _ to: CGFloat, _ radius: CGFloat) -> Path {
                var p = Path()
                p.addArc(center: c, radius: radius,
                         startAngle: .degrees(a0 + sweep * Double(from)),
                         endAngle: .degrees(a0 + sweep * Double(to)), clockwise: false)
                return p
            }

            let track = StrokeStyle(lineWidth: 3, lineCap: .round)
            ctx.stroke(arc(0, 1, r + 1), with: .color(.white.opacity(0.08)), style: track)
            if norm > 0.002 {
                ctx.stroke(arc(0, norm, r + 1), with: .color(tint), style: track)
            }

            // LFO range ring
            let ring = StrokeStyle(lineWidth: 2, lineCap: .round)
            if assign {
                ctx.stroke(arc(0, 1, r + 5.5), with: .color(Theme.lfo.opacity(0.15)), style: ring)
            }
            if mod != 0 {
                let lo = max(0, norm - abs(mod) * 0.5), hi = min(1, norm + abs(mod) * 0.5)
                ctx.stroke(arc(lo, max(hi, lo + 0.01), r + 5.5), with: .color(Theme.lfo), style: ring)
            }

            // body
            let br = r - 4
            let body = Path(ellipseIn: CGRect(x: c.x - br, y: c.y - br, width: 2 * br, height: 2 * br))
            ctx.fill(body, with: .linearGradient(
                Gradient(colors: [Color(white: 0.25), Color(white: 0.11)]),
                startPoint: CGPoint(x: c.x, y: c.y - br), endPoint: CGPoint(x: c.x, y: c.y + br)))
            ctx.stroke(body, with: .color(.white.opacity(0.13)), lineWidth: 1)

            // pointer
            let ang = (a0 + sweep * Double(norm)) * .pi / 180
            let p1 = CGPoint(x: c.x + cos(ang) * br * 0.3, y: c.y + sin(ang) * br * 0.3)
            let p2 = CGPoint(x: c.x + cos(ang) * (br - 3), y: c.y + sin(ang) * (br - 3))
            var line = Path()
            line.move(to: p1)
            line.addLine(to: p2)
            ctx.stroke(line, with: .color(tint), style: StrokeStyle(lineWidth: 2.5, lineCap: .round))
        }
    }
}

/// Rounded "blob" grouping, as in the sketch.
struct Pod<Content: View>: View {
    var padding: CGFloat = 12
    var spacing: CGFloat = 16
    @ViewBuilder var content: Content

    var body: some View {
        HStack(alignment: .center, spacing: spacing) { content }
            .padding(.horizontal, padding + 4)
            .padding(.vertical, padding - 2)
            .background(RoundedRectangle(cornerRadius: 22, style: .continuous).fill(Theme.panel))
            .overlay(RoundedRectangle(cornerRadius: 22, style: .continuous).stroke(Theme.stroke))
    }
}

struct PillToggle: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let on: String
    let off: String
    var tint: Color

    var body: some View {
        let isOn = m.values[id] > 0.5
        Button { m.toggle(id) } label: {
            Text(isOn ? on : off)
                .font(.system(size: 9, weight: .heavy))
                .tracking(1)
                .foregroundColor(isOn ? .black : Theme.dim)
                .frame(width: 34, height: 18)
                .background(Capsule().fill(isOn ? tint : Color.white.opacity(0.06)))
                .overlay(Capsule().stroke(isOn ? Color.clear : Theme.stroke))
        }
        .buttonStyle(.plain)
    }
}
