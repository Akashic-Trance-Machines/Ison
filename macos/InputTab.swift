import DroneDSP
import SwiftUI

// MARK: - The INPUT tab: what you play over the drone (a flute, a voice), and its reverb

struct InputTab: View {
    var body: some View {
        HStack(alignment: .top, spacing: Layout.gap) {
            InputModule()
            ReverbModule()
        }
    }
}

/// The input reverb's knobs: as a deck's knob looks, on the reverb's own settings (no LFOs reach them).
struct InputKnob: View {
    @EnvironmentObject var m: SynthModel
    let id: Int
    let label: String
    var size: CGFloat = 38
    var tint: Color = Theme.text
    var format: ((Float) -> String)?
    @StateObject private var st = DragState()

    var body: some View {
        var lo: Float = 0, hi: Float = 1
        space_range(Int32(id), &lo, &hi)
        let v = m.inputFx[id]
        let norm = CGFloat((v - lo) / (hi - lo))
        let st = self.st
        return VStack(spacing: 1) {
            KnobFace(norm: norm, mods: [0, 0, 0], tint: tint, assign: -1, size: size, targeted: false)
                .frame(width: size + 30, height: size + 30)
                .padding(-6)
                .contentShape(Circle())
                .gesture(
                    DragGesture(minimumDistance: 1)
                        .onChanged { g in
                            if st.start == nil { st.start = Float(norm) }
                            let fine: Float = NSEvent.modifierFlags.contains(.shift) ? 0.2 : 1
                            let d = Float(g.translation.width - g.translation.height) / 220 * fine
                            m.setInputFx(id, lo + min(max((st.start ?? 0) + d, 0), 1) * (hi - lo))
                        }
                        .onEnded { _ in st.start = nil }
                )
                .onTapGesture(count: 2) { m.setInputFx(id, SP.defaults[id]) }
                .onHover { st.hover = $0 }
            Text(label).font(Theme.label(10, .heavy)).tracking(0.6).foregroundColor(Theme.p.deckText).lineLimit(1).fixedSize()
            Text(format?(v) ?? Names.pct(Float(norm)))
                .font(Theme.mono(9, .semibold)).foregroundColor(Theme.p.deckDim).lineLimit(1).fixedSize().frame(height: 11)
        }
    }
}

/// A round metal switch, its LED above.
struct RoundSwitch: View {
    let label: String
    let on: Bool
    var tint: Color = Theme.b
    let action: () -> Void

    var body: some View {
        VStack(spacing: 5) {
            Circle()
                .fill(on ? tint : Theme.p.field)
                .overlay(Circle().stroke(.black.opacity(0.4)))
                .shadow(color: on ? tint.opacity(0.9) : .clear, radius: 5)
                .frame(width: 10, height: 10)
            Button(action: action) {
                ZStack {
                    Circle().fill(LinearGradient(colors: [Color(white: 0.86), Color(white: 0.48)], startPoint: .top, endPoint: .bottom))
                    Circle().fill(LinearGradient(colors: [Color(white: 0.62), Color(white: 0.9)], startPoint: .top, endPoint: .bottom))
                        .padding(5)
                    Circle().stroke(.black.opacity(0.35), lineWidth: 1)
                }
                .frame(width: 44, height: 44)
                .shadow(color: .black.opacity(0.35), radius: 2, y: 2)
            }
            .buttonStyle(.plain)
            Text(label).font(Theme.label(10, .heavy)).tracking(0.8).foregroundColor(Theme.p.deckText)
        }
    }
}

// MARK: the input

struct InputModule: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let tint = Theme.b
        let devices = InputDevices.all()
        Module(title: "INPUT", accent: tint, width: Layout.module, displayHeight: 150) {
            Button { m.setInput(!m.inputOn) } label: {
                HStack(spacing: 5) {
                    RoundedRectangle(cornerRadius: 2).fill(m.inputOn ? tint : Theme.p.field)
                        .shadow(color: m.inputOn ? tint.opacity(0.7) : .clear, radius: 3).frame(width: 10, height: 10)
                    Text(m.inputOn ? "ON" : "OFF").font(Theme.label(10, .heavy)).foregroundColor(m.inputOn ? Theme.text : Theme.dim)
                }
            }
            .buttonStyle(.plain)
            .help("Take the input: a microphone or an audio interface")
        } fields: {
            if m.isPlugin {
                Text("The host's side chain").font(Theme.label(11, .semibold)).foregroundColor(Theme.dim)
            } else {
                Menu {
                    Button("The Mac's default input") { m.inputDevice = "" }
                    Divider()
                    ForEach(devices, id: \.uid) { d in Button("\(d.name) (\(d.channels))") { m.inputDevice = d.uid } }
                } label: {
                    Text(devices.first { $0.uid == m.inputDevice }?.name ?? "Default input")
                        .font(Theme.label(11, .bold)).foregroundColor(Theme.p.fieldText).lineLimit(1)
                }
                .menuStyle(.borderlessButton).menuIndicator(.hidden).frame(width: 150).fixedSize(horizontal: false, vertical: true)
                Menu {
                    Button("Input 1") { m.inputChannel = 0 }
                    Button("Input 2") { m.inputChannel = 1 }
                    Button("Inputs 1 + 2 (stereo)") { m.inputChannel = 2 }
                } label: {
                    Text(["IN 1", "IN 2", "IN 1+2"][min(m.inputChannel, 2)])
                        .font(Theme.label(11, .bold)).foregroundColor(Theme.p.fieldText)
                }
                .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
            }
        } display: {
            InputMeters()
        } deck: {
            HStack(spacing: 14) {
                InputKnob(id: SP.gain, label: "GAIN", tint: tint) { v in
                    v <= 0.001 ? "off" : String(format: "%+.0f dB", 20 * log10(4 * v * v))
                }
            }
            Text(m.inputProblem ?? (m.inputOn ? "Use headphones: the speakers would ring back into the microphone."
                                    : (m.isPlugin ? "Send a track to Ison's side chain input." : "Switch it on to play over the drone.")))
                .font(Theme.label(10, .semibold))
                .foregroundColor(m.inputProblem == nil ? Theme.p.deckText : Theme.p.fx)
                .multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
                .padding(.horizontal, 10)
                .padding(.top, 6)
        }
    }
}

/// The input's level and its reverb's, scrolling.
final class LevelHistory: ObservableObject {
    var input: [Float] = []
    var wet: [Float] = []
    var last = Date.distantPast
}

struct InputMeters: View {
    @EnvironmentObject var m: SynthModel
    @StateObject private var h = LevelHistory()

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date
                drawGrid(&ctx, size, cols: 8, rows: 4)
                let (pi, pw) = m.inputLevels()
                if Date().timeIntervalSince(h.last) > 0.03 {
                    h.last = Date()
                    h.input.append(pi)
                    h.wet.append(pw)
                    if h.input.count > 200 { h.input.removeFirst(); h.wet.removeFirst() }
                }
                let n = h.input.count, cw = size.width / 200
                func y(_ v: Float) -> CGFloat {
                    let db = 20 * log10(max(v, 1e-4)) // -80 .. 0 dB over the height
                    return size.height - CGFloat(max(0, min(1, (db + 60) / 60))) * (size.height - 6)
                }
                for (k, arr) in [h.wet, h.input].enumerated() {
                    var p = Path()
                    p.move(to: CGPoint(x: size.width - CGFloat(n) * cw, y: size.height))
                    for (i, v) in arr.enumerated() { p.addLine(to: CGPoint(x: size.width - CGFloat(n - i) * cw, y: y(v))) }
                    p.addLine(to: CGPoint(x: size.width, y: size.height))
                    ctx.fill(p, with: .color((k == 0 ? Theme.lfo(0) : Theme.b).opacity(k == 0 ? 0.35 : 0.55)))
                }
                ctx.draw(Text("IN").font(Theme.label(10, .heavy)).foregroundColor(Theme.b), at: CGPoint(x: 16, y: 12))
                ctx.draw(Text("REVERB").font(Theme.label(10, .heavy)).foregroundColor(Theme.lfo(0)), at: CGPoint(x: 62, y: 12))
                if m.inputOn, let st = m.inputStats() {
                    let gaps = st.dropouts + st.skips
                    ctx.draw(Text("BLOCK \(st.block) · \(gaps == 0 ? "NO GAPS" : "\(gaps) GAPS")")
                                .font(Theme.label(9, .heavy)).foregroundColor(gaps == 0 ? Theme.dim : Theme.p.fx),
                             at: CGPoint(x: size.width - 60, y: 12))
                }
                if (h.input.last ?? 0) > 0.95 {
                    ctx.draw(Text("TOO LOUD · TURN GAIN DOWN").font(Theme.label(10, .heavy)).foregroundColor(Theme.p.fx),
                             at: CGPoint(x: size.width / 2, y: size.height / 2))
                } else if !m.inputOn && !m.isPlugin {
                    ctx.draw(Text("INPUT OFF").font(Theme.label(11, .heavy)).foregroundColor(Theme.dim),
                             at: CGPoint(x: size.width / 2, y: size.height / 2))
                }
            }
        }
    }
}

// MARK: the reverb

struct ReverbModule: View {
    @EnvironmentObject var m: SynthModel

    static let about = [
        "A small room, close around you.",
        "A concert hall: an even, open tail.",
        "Stone and height: a pause, then a long dark tail.",
        "A bright, dense plate. LOW CUT keeps the low end clear.",
        "Your notes an octave up in the tail. RISE: it climbs as it rings.",
        "A fifth over your notes, and the octave. RISE: the octave climbs.",
        "A long tail that drifts and wavers. MOD RATE sets how fast.",
        "The tail blooms slowly after the note. BLOOM sets how slowly.",
        "Each new note swells in from silence (SWELL sets how slowly), then rings.",
        "The tail played backwards, rising into the next note. LENGTH sets the swells.",
    ]

    static func paramText(_ model: Int, _ v: Float) -> String {
        switch model {
        case 0, 1, 2: return String(format: "%.0f%%", 60 + 80 * v)
        case 3: return Names.hz(20 * powf(50, v)) + " Hz"
        case 6: return String(format: "%.1f Hz", 0.1 * powf(70, v))
        case 9: return String(format: "%.1f s", 0.25 + 1.75 * v)
        default: return Names.pct(v)
        }
    }

    var body: some View {
        let tint = Theme.lfo(0)
        let model = Int(m.inputFx[SP.model])
        let on = m.inputFx[SP.on] > 0.5, hold = m.inputFx[SP.hold] > 0.5
        Module(title: "INPUT REVERB", accent: tint, width: Layout.total - Layout.module - Layout.gap, displayHeight: 150) {
            EmptyView()
        } fields: {
            ForEach(0..<SP.models.count, id: \.self) { i in
                Button { m.setInputFx(SP.model, Float(i)) } label: {
                    Text(SP.models[i]).font(Theme.label(10, .heavy)).tracking(0.4)
                        .foregroundColor(i == model ? Theme.p.display : Theme.dim)
                        .padding(.horizontal, 6).frame(height: 20)
                        .background(RoundedRectangle(cornerRadius: 3).fill(i == model ? tint : Theme.p.field))
                }
                .buttonStyle(.plain)
            }
        } display: {
            ZStack(alignment: .leading) {
                ReverbTail()
                VStack(alignment: .leading, spacing: 4) {
                    Text(SP.models[model]).font(Theme.label(40, .black)).tracking(3).foregroundColor(on ? tint : Theme.dim)
                    Text(Self.about[min(model, Self.about.count - 1)]).font(Theme.label(13, .semibold)).foregroundColor(Theme.text)
                    if space_has_shift(Int32(model)) != 0 { ShiftPicker(tint: tint) }
                    Text(on ? (hold ? "HOLD: the tail stays, the input plays on dry" : "") : "REVERB OFF: the input as it is, the tail rings out")
                        .font(Theme.label(11, .heavy)).foregroundColor(hold ? tint : Theme.dim)
                }
                .padding(.horizontal, 16)
            }
        } deck: {
            HStack(alignment: .bottom, spacing: 18) {
                InputKnob(id: SP.param, label: SP.paramName(model), tint: tint) { Self.paramText(model, $0) }
                InputKnob(id: SP.time, label: "TIME", tint: tint) { String(format: "%.1f s", space_time_seconds(Int32(model), $0)) }
                InputKnob(id: SP.predelay, label: model == Int(SPACE_SWELL) ? "SWELL" : "PRE-DELAY", tint: tint) {
                    let ms = space_predelay_ms(Int32(model), $0)
                    return ms >= 1000 ? String(format: "%.1f s", ms / 1000) : String(format: "%.0f ms", ms)
                }
                InputKnob(id: SP.color, label: "COLOR", tint: tint) { String(format: "%+.0f", ($0 - 0.5) * 20) }
                InputKnob(id: SP.mod, label: "MOD", tint: tint)
                InputKnob(id: SP.mix, label: "MIX", tint: tint)
                Spacer().frame(width: 20)
                RoundSwitch(label: on ? "REVERB ON" : "REVERB OFF", on: on, tint: tint) { m.toggleInputFx(SP.on) }
                RoundSwitch(label: "HOLD", on: hold, tint: Theme.p.seq) { m.toggleInputFx(SP.hold) }
            }
        }
    }
}

/// The shimmer's mode: an octave once, an octave on every pass (it climbs), or an octave up and down.
struct ShiftPicker: View {
    @EnvironmentObject var m: SynthModel
    let tint: Color

    var body: some View {
        let shift = Int(m.inputFx[SP.shift])
        HStack(spacing: 6) {
            ForEach(0..<SP.shifts.count, id: \.self) { i in
                Button { m.setInputFx(SP.shift, Float(i)) } label: {
                    Text(SP.shifts[i]).font(Theme.label(10, .heavy)).tracking(0.4)
                        .foregroundColor(i == shift ? Theme.p.display : Theme.dim)
                        .padding(.horizontal, 8).frame(height: 20)
                        .background(RoundedRectangle(cornerRadius: 3).fill(i == shift ? tint : Theme.p.field))
                }
                .buttonStyle(.plain)
            }
        }
        .padding(.top, 2)
    }
}

/// The reverb's level over the last seconds, behind the model's name.
struct ReverbTail: View {
    @EnvironmentObject var m: SynthModel
    @StateObject private var h = LevelHistory()

    var body: some View {
        Live { date in
            Canvas { ctx, size in
                _ = date
                drawGrid(&ctx, size, cols: 16, rows: 4)
                // (InputMeters takes the peaks; this one follows the reverb's tail through the model's last look)
                var p = Path()
                let pts = h.wet
                p.move(to: CGPoint(x: 0, y: size.height))
                for (i, v) in pts.enumerated() {
                    let db = 20 * log10(max(v, 1e-4))
                    p.addLine(to: CGPoint(x: CGFloat(i) / 200 * size.width,
                                          y: size.height - CGFloat(max(0, min(1, (db + 60) / 60))) * size.height * 0.8))
                }
                p.addLine(to: CGPoint(x: CGFloat(pts.count) / 200 * size.width, y: size.height))
                ctx.fill(p, with: .color(Theme.lfo(0).opacity(0.18)))
                if Date().timeIntervalSince(h.last) > 0.05 {
                    h.last = Date()
                    h.wet.append(m.lastWet)
                    if h.wet.count > 200 { h.wet.removeFirst() }
                }
            }
        }
    }
}
