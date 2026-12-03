import AppKit
import DroneDSP
import SwiftUI
import UniformTypeIdentifiers

// MARK: - Knob

final class DragState: ObservableObject {
    @Published var start: Float?
    @Published var modDrag = false
    @Published var hover = false
    @Published var targeted = false
}

/// A rotary control on a module's deck. Drag up or right (⇧ fine); double-click resets.
/// ⌥-drag, or drag while ASSIGN is on, sets how far the selected LFO moves it.
/// Drop an LFO's handle on it to route that LFO; right-click to remove routes.
struct Knob: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let label: String
    var size: CGFloat = 34
    var tint: Color = Theme.text
    var onDeck = true
    var format: ((Float) -> String)?

    @StateObject private var st = DragState()

    var body: some View {
        let (lo, hi) = m.range(id)
        let v = m.values[id]
        let norm = CGFloat((v - lo) / (hi - lo))
        let mods = (0..<PID.lfos).map { CGFloat(m.mod($0, id)) }
        let st = self.st
        let editing = st.start != nil
        let labelColor = onDeck ? Theme.p.deckText : Theme.p.text
        let valueColor = onDeck ? Theme.p.deckDim : Theme.p.dim

        VStack(spacing: 1) {
            KnobFace(norm: norm, mods: mods, tint: tint, assign: m.lfoAssign ? m.selectedLfo : -1, size: size,
                     targeted: st.targeted)
                .frame(width: size + 30, height: size + 30) // room for all three LFO rings (LFO 3's is outermost)
                .overlay {
                    if mods.contains(where: { $0 != 0 }) && (0..<PID.lfos).contains(where: { m.values[PID.lfo($0, 2)] > 0 }) {
                        KnobModDot(id: id, size: size)
                    }
                }
                .padding(-6) // (the rings may reach past the knob's place in the row; it keeps its old footprint)
                .contentShape(Circle())
                .gesture(
                    DragGesture(minimumDistance: 1)
                        .onChanged { g in
                            if st.start == nil {
                                st.modDrag = m.lfoAssign || NSEvent.modifierFlags.contains(.option)
                                st.start = st.modDrag ? m.mod(m.selectedLfo, id) : Float(norm)
                            }
                            let s0 = st.start ?? 0
                            let fine: Float = NSEvent.modifierFlags.contains(.shift) ? 0.2 : 1
                            let d = Float(g.translation.width - g.translation.height) / 220 * fine
                            if st.modDrag {
                                m.setMod(m.selectedLfo, id, s0 + d * 2)
                            } else {
                                m.set(id, lo + min(max(s0 + d, 0), 1) * (hi - lo))
                            }
                        }
                        .onEnded { _ in st.start = nil }
                )
                .onTapGesture(count: 2) {
                    if m.lfoAssign || NSEvent.modifierFlags.contains(.option) {
                        m.setMod(m.selectedLfo, id, 0)
                    } else {
                        m.set(id, m.defaults[id])
                    }
                }
                .onHover { st.hover = $0 }
                .onDrop(of: [UTType.text], isTargeted: Binding(get: { st.targeted }, set: { st.targeted = $0 })) { items in
                    lfoDrop(items) { lfo in
                        m.selectedLfo = lfo
                        if m.mod(lfo, id) == 0 { m.setMod(lfo, id, 0.5) }
                    }
                }
                .contextMenu {
                    ForEach(0..<PID.lfos, id: \.self) { l in
                        if m.mod(l, id) != 0 {
                            Button("Remove LFO \(l + 1) (\(Int((m.mod(l, id) * 100).rounded()))%)") { m.setMod(l, id, 0) }
                        } else {
                            Button("Route LFO \(l + 1)") {
                                m.selectedLfo = l
                                m.setMod(l, id, 0.5)
                            }
                        }
                    }
                    Divider()
                    Button("Reset value") { m.set(id, m.defaults[id]) }
                }

            if !label.isEmpty {
                Text(label)
                    .font(Theme.label(10, .heavy))
                    .tracking(0.6)
                    .foregroundColor(labelColor)
                    .lineLimit(1)
                    .fixedSize()
            }

            if !label.isEmpty { Group {
                if editing && st.modDrag {
                    Text(String(format: "LFO %d %+d%%", m.selectedLfo + 1, Int((mods[m.selectedLfo] * 100).rounded())))
                        .foregroundColor(Theme.lfo(m.selectedLfo))
                } else if let format {
                    Text(format(v)).foregroundColor(valueColor)
                } else {
                    Text(Names.pct(Float(norm)))
                        .foregroundColor(valueColor)
                        .opacity(st.hover || editing ? 1 : 0)
                }
            }
            .font(Theme.mono(9, .semibold))
            .lineLimit(1)
            .fixedSize()
            .frame(height: 11) }
        }
    }
}

/// An LFO's handle dropped somewhere: "lfo:N".
func lfoDrop(_ items: [NSItemProvider], _ apply: @escaping (Int) -> Void) -> Bool {
    guard let item = items.first else { return false }
    _ = item.loadObject(ofClass: NSString.self) { obj, _ in
        guard let s = obj as? String, s.hasPrefix("lfo:"), let n = Int(s.dropFirst(4)), (0..<PID.lfos).contains(n)
        else { return }
        DispatchQueue.main.async { apply(n) }
    }
    return true
}

struct KnobFace: View {
    let norm: CGFloat
    let mods: [CGFloat]
    let tint: Color
    let assign: Int
    let size: CGFloat
    let targeted: Bool

    var body: some View {
        Canvas { ctx, sz in
            let c = CGPoint(x: sz.width / 2, y: sz.height / 2)
            let r = size / 2
            let a0 = 135.0, sweep = 270.0
            func arc(_ from: CGFloat, _ to: CGFloat, _ radius: CGFloat) -> Path {
                var p = Path()
                p.addArc(center: c, radius: radius, startAngle: .degrees(a0 + sweep * Double(from)),
                         endAngle: .degrees(a0 + sweep * Double(to)), clockwise: false)
                return p
            }
            let track = StrokeStyle(lineWidth: 3, lineCap: .round)
            ctx.stroke(arc(0, 1, r + 1), with: .color(Theme.p.knobTrack), style: track)
            if norm > 0.002 { ctx.stroke(arc(0, norm, r + 1), with: .color(tint), style: track) }

            // each LFO's range, a ring of its colour
            for l in 0..<mods.count {
                let rr = r + 5 + CGFloat(l) * 2.6
                if assign == l {
                    ctx.stroke(arc(0, 1, rr), with: .color(Theme.lfo(l).opacity(0.18)), style: StrokeStyle(lineWidth: 1.6))
                }
                let md = mods[l]
                if md != 0 {
                    let lo = max(0, norm - abs(md) * 0.5), hi = min(1, norm + abs(md) * 0.5)
                    ctx.stroke(arc(lo, max(hi, lo + 0.01), rr), with: .color(Theme.lfo(l)),
                               style: StrokeStyle(lineWidth: 1.8, lineCap: .round))
                }
            }
            if targeted {
                ctx.stroke(Path(ellipseIn: CGRect(x: c.x - r - 8, y: c.y - r - 8, width: 2 * r + 16, height: 2 * r + 16)),
                           with: .color(Theme.text.opacity(0.6)), style: StrokeStyle(lineWidth: 1, dash: [3, 3]))
            }

            // body: a dark disc lit from above, a thin rim
            let br = r - 3
            let body = Path(ellipseIn: CGRect(x: c.x - br, y: c.y - br, width: 2 * br, height: 2 * br))
            ctx.fill(body, with: .linearGradient(Gradient(colors: [Theme.p.knobTop, Theme.p.knobBottom]),
                                                 startPoint: CGPoint(x: c.x, y: c.y - br),
                                                 endPoint: CGPoint(x: c.x, y: c.y + br)))
            ctx.stroke(body, with: .color(.black.opacity(0.35)), lineWidth: 1)
            let ang = (a0 + sweep * Double(norm)) * .pi / 180
            var line = Path()
            line.move(to: CGPoint(x: c.x + cos(ang) * br * 0.25, y: c.y + sin(ang) * br * 0.25))
            line.addLine(to: CGPoint(x: c.x + cos(ang) * (br - 2.5), y: c.y + sin(ang) * (br - 2.5)))
            ctx.stroke(line, with: .color(Theme.p.pointer), style: StrokeStyle(lineWidth: 2.2, lineCap: .round))
        }
    }
}

/// Where the LFOs have moved a knob just now: a dot on its outer ring.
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
                let r = size / 2 + 1
                let p = CGPoint(x: c.x + cos(ang) * r, y: c.y + sin(ang) * r)
                ctx.fill(Path(ellipseIn: CGRect(x: p.x - 3, y: p.y - 3, width: 6, height: 6)), with: .color(Theme.p.pointer))
                _ = tl.date
            }
        }
        .allowsHitTesting(false)
    }
}

// MARK: - Small controls

/// A small dark field with a label and a value: drag up/down to change it, or click its arrows.
struct ValueField: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let label: String
    var format: (Float) -> String = Names.pct
    var width: CGFloat = 70
    @StateObject private var st = DragState()

    var body: some View {
        let (lo, hi) = m.range(id)
        let v = m.values[id]
        let step: Float = m.stepped(id) ? 1 : (hi - lo) / 100
        HStack(spacing: 4) {
            Text(label).font(Theme.label(9, .heavy)).foregroundColor(Theme.p.dim)
            Spacer(minLength: 0)
            Text(format(v)).font(Theme.mono(10, .semibold)).foregroundColor(Theme.p.fieldText)
            if m.stepped(id) {
                VStack(spacing: 0) {
                    Button { m.set(id, v + step) } label: { Image(systemName: "chevron.up").font(.system(size: 6, weight: .bold)) }
                    Button { m.set(id, v - step) } label: { Image(systemName: "chevron.down").font(.system(size: 6, weight: .bold)) }
                }
                .buttonStyle(.plain)
                .foregroundColor(Theme.p.dim)
            }
        }
        .padding(.horizontal, 6)
        .frame(width: width, height: 20)
        .background(RoundedRectangle(cornerRadius: 3).fill(Theme.p.field))
        .overlay(RoundedRectangle(cornerRadius: 3).stroke(Theme.p.line))
        .contentShape(Rectangle())
        .gesture(DragGesture(minimumDistance: 2)
            .onChanged { g in
                if st.start == nil { st.start = v }
                let d = Float(-g.translation.height) / (m.stepped(id) ? 14 : 120)
                m.set(id, (st.start ?? v) + (m.stepped(id) ? d.rounded() : d * (hi - lo)))
            }
            .onEnded { _ in st.start = nil })
        .onTapGesture(count: 2) { m.set(id, m.defaults[id]) }
    }
}

/// A menu in a field, for a stepped parameter with names.
struct MenuField: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let label: String
    let names: [String]
    var width: CGFloat = 110

    var body: some View {
        Menu {
            ForEach(names.indices, id: \.self) { i in
                Button(names[i]) { m.set(id, Float(i)) }
            }
        } label: {
            // (a macOS menu shows one Text of its label: the label and the value are one Text)
            (Text(label.isEmpty ? "" : label + "  ").font(Theme.label(9, .heavy)).foregroundColor(Theme.p.dim)
                + Text(Names.idx(names, m.values[id])).font(Theme.label(11, .bold)).foregroundColor(Theme.p.fieldText))
        }
        .menuStyle(.borderlessButton)
        .padding(.horizontal, 4)
        .frame(width: width, height: 20, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 3).fill(Theme.p.field))
        .overlay(RoundedRectangle(cornerRadius: 3).stroke(Theme.p.line))
    }
}

/// Serum's square power light: a parameter on or off.
struct LED: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    var tint: Color = Theme.a
    var label: String = ""

    var body: some View {
        let on = m.values[id] > 0.5
        Button { m.toggle(id) } label: {
            HStack(spacing: 5) {
                RoundedRectangle(cornerRadius: 2)
                    .fill(on ? tint : Theme.p.field)
                    .overlay(RoundedRectangle(cornerRadius: 2).stroke(.black.opacity(0.35)))
                    .shadow(color: on ? tint.opacity(0.7) : .clear, radius: 3)
                    .frame(width: 10, height: 10)
                if !label.isEmpty {
                    Text(label).font(Theme.label(10, .heavy)).foregroundColor(on ? Theme.text : Theme.dim)
                }
            }
        }
        .buttonStyle(.plain)
    }
}

/// A module: a header strip, an optional row of fields, a dark display, and a lighter deck of knobs.
struct Module<Header: View, Fields: View, Display: View, Deck: View>: View {
    let title: String
    var accent: Color = Theme.text
    var width: CGFloat
    var height: CGFloat = Layout.upperHeight
    var displayHeight: CGFloat = 120
    @ViewBuilder var header: Header
    @ViewBuilder var fields: Fields
    @ViewBuilder var display: Display
    @ViewBuilder var deck: Deck

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                Text(title).font(Theme.label(12, .heavy)).tracking(1).foregroundColor(accent)
                Spacer(minLength: 4)
                header
            }
            .padding(.horizontal, 8)
            .frame(height: 26)
            .background(Theme.p.header)
            HStack(spacing: 6) { fields }
                .padding(.horizontal, 6)
                .frame(maxWidth: .infinity, alignment: .leading)
                .frame(height: 28)
                .background(Theme.p.module)
            display
                .frame(height: displayHeight)
                .frame(maxWidth: .infinity)
                .background(Theme.p.display)
                .clipped()
            VStack(spacing: 2) { deck }
                .padding(.vertical, 8)
                .frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(Theme.p.deck)
        }
        .frame(width: width, height: height)
        .clipShape(RoundedRectangle(cornerRadius: 4))
        .overlay(RoundedRectangle(cornerRadius: 4).stroke(.black.opacity(0.35)))
    }
}

/// A section title in Serum's way: a word between two thin rules.
struct SectionTitle: View {
    let text: String
    var body: some View {
        HStack(spacing: 6) {
            Rectangle().fill(Theme.p.line).frame(height: 1)
            Text(text).font(Theme.label(10, .heavy)).tracking(1.2).foregroundColor(Theme.p.dim).fixedSize()
            Rectangle().fill(Theme.p.line).frame(height: 1)
        }
    }
}

/// A faint grid behind a display.
func drawGrid(_ ctx: inout GraphicsContext, _ size: CGSize, cols: Int = 8, rows: Int = 4) {
    for i in 1..<cols {
        let x = size.width * CGFloat(i) / CGFloat(cols)
        ctx.fill(Path(CGRect(x: x, y: 0, width: 1, height: size.height)), with: .color(Theme.p.grid))
    }
    for j in 1..<rows {
        let y = size.height * CGFloat(j) / CGFloat(rows)
        ctx.fill(Path(CGRect(x: 0, y: y, width: size.width, height: 1)), with: .color(Theme.p.grid))
    }
}
