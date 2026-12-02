import SwiftUI

/// Fixed layout (about 1060 x 720 pt) so the window fits a 15" laptop screen.
enum Layout {
    static let side: CGFloat = 322
    static let center: CGFloat = 360
    static let gap: CGFloat = 18
    static var total: CGFloat { side * 2 + center + gap * 2 }
    static let knob: CGFloat = 40
}

struct ContentView: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        VStack(spacing: 10) {
            HeaderBar().frame(width: Layout.total)
            HStack(alignment: .top, spacing: Layout.gap) {
                VoiceColumn(voice: 0).frame(width: Layout.side)
                CenterColumn().frame(width: Layout.center)
                VoiceColumn(voice: 1).frame(width: Layout.side)
            }
            BottomBar()
        }
        .padding(.horizontal, 18)
        .padding(.top, 10)
        .padding(.bottom, 12)
        .fixedSize()
        .background(Theme.bg)
        .sheet(isPresented: $m.showSettings) {
            SettingsView().environmentObject(m)
        }
    }
}

// MARK: - Header

struct HeaderBar: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        HStack(spacing: 14) {
            VStack(alignment: .leading, spacing: 1) {
                Text("2 VOICE DRONE SYNTH")
                    .font(.system(size: 13, weight: .heavy))
                    .tracking(3)
                    .foregroundColor(Theme.text)
                Text("akashic trance machines")
                    .font(.system(size: 9, weight: .medium))
                    .foregroundColor(Theme.dim)
            }
            Spacer()
            if let err = m.audioError {
                Text(err).font(.system(size: 10)).foregroundColor(.red)
            }
            Menu {
                ForEach(Presets.all, id: \.name) { p in
                    Button(p.name) { m.load(p.make(), name: p.name) }
                }
            } label: {
                Text(m.presetName.isEmpty ? "Presets" : m.presetName)
                    .font(.system(size: 11, weight: .semibold))
            }
            .menuStyle(.borderlessButton)
            .fixedSize()
            .padding(.horizontal, 10)
            .padding(.vertical, 5)
            .background(Capsule().fill(Color.white.opacity(0.06)))

            Button { m.showSettings = true } label: {
                Image(systemName: "slider.horizontal.3")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundColor(Theme.text)
                    .frame(width: 30, height: 24)
                    .background(Capsule().fill(Color.white.opacity(0.06)))
            }
            .buttonStyle(.plain)
            .keyboardShortcut(",", modifiers: .command)
            .help("Settings (⌘,)")

            PowerButton()
        }
    }
}

struct PowerButton: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let on = m.values[PID.power] > 0.5
        Button { m.toggle(PID.power) } label: {
            HStack(spacing: 6) {
                Image(systemName: "power")
                    .font(.system(size: 12, weight: .bold))
                Text(on ? "ON" : "OFF")
                    .font(.system(size: 10, weight: .heavy))
                    .tracking(1)
            }
            .foregroundColor(on ? .black : Theme.dim)
            .padding(.horizontal, 12)
            .padding(.vertical, 6)
            .background(Capsule().fill(on ? Theme.master : Color.white.opacity(0.06)))
        }
        .buttonStyle(.plain)
        .keyboardShortcut(.space, modifiers: [])
        .help("Start / stop the drone (space)")
    }
}

// MARK: - Voices

struct VoiceColumn: View {
    @EnvironmentObject var m: SynthModel
    let voice: Int

    private var ids: VoiceIDs { voice == 0 ? VA : VB }
    private var tint: Color { voice == 0 ? Theme.a : Theme.b }

    /// Voice A puts the "inner" control on the right, voice B mirrors it.
    @ViewBuilder private func pair<A: View, B: View>(_ outer: A, _ inner: B) -> some View {
        if voice == 0 {
            Pod(padding: 10) { outer; inner }
        } else {
            Pod(padding: 10) { inner; outer }
        }
    }

    var body: some View {
        let ids = self.ids, tint = self.tint
        let k = Layout.knob
        VStack(spacing: 8) {
            VStack(spacing: 2) {
                Text(voice == 0 ? "VOICE A" : "VOICE B")
                    .font(.system(size: 15, weight: .heavy))
                    .tracking(3)
                    .foregroundColor(tint)
                Rectangle().fill(tint).frame(width: 84, height: 2)
                Text(voice == 0 ? "continuous swarm" : "choir · vowel")
                    .font(.system(size: 9, weight: .medium))
                    .foregroundColor(Theme.dim)
            }

            // chord sits on the inner side, flutter on the outer side (as in the sketch)
            HStack(alignment: .center, spacing: 14) {
                let chord = Knob(id: ids.chord, label: "CHORD", size: 50, tint: tint) { Names.idx(Names.chords, $0) }
                let flutter = Knob(id: ids.flutter, label: "FLUTTER", size: 28, tint: tint)
                let oct = Knob(id: ids.oct, label: "OCT", size: 32, tint: tint, format: Names.oct)
                let spread = Knob(id: ids.spread, label: "SPREAD", size: 32, tint: tint)
                if voice == 0 { flutter; oct; spread; chord } else { chord; oct; spread; flutter }
            }

            HStack(spacing: 8) {
                pair(Knob(id: ids.wave, label: "WAVE", size: k, tint: tint) { Names.idx(Names.waves, $0) },
                     Knob(id: ids.pos, label: "POSITION", size: k, tint: tint))
                pair(Knob(id: ids.swarm, label: voice == 0 ? "SWARM" : "CHOIR", size: k, tint: tint),
                     Knob(id: ids.detune, label: "DETUNE", size: k, tint: tint))
            }

            if voice == 1 { VowelPod() }

            HStack(spacing: 8) {
                pair(Knob(id: ids.res, label: "RES", size: k, tint: tint),
                     Knob(id: ids.lpf, label: "LPF", size: k, tint: tint, format: Names.lpfHz))
                pair(Knob(id: ids.drive, label: "DRIVE", size: k, tint: tint),
                     Knob(id: ids.vol, label: "VOL", size: k, tint: tint))
            }
        }
    }
}

struct VowelPod: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        Pod(padding: 10, spacing: 10) {
            VStack(spacing: 4) {
                PillToggle(id: VB.vowelOn, on: "ON", off: "OFF", tint: Theme.b)
                Text("VOWEL").font(.system(size: 7, weight: .heavy)).foregroundColor(Theme.dim)
            }
            Knob(id: VB.vowel1, label: "VOWEL 1", size: 38, tint: Theme.b) { Names.idx(Names.vowels, $0) }
            Knob(id: VB.vmix, label: "MIX", size: 30, tint: Theme.b)
            Knob(id: VB.vres, label: "RES", size: 30, tint: Theme.b)
            Knob(id: VB.vowel2, label: "VOWEL 2", size: 38, tint: Theme.b) { Names.idx(Names.vowels, $0) }
        }
        .opacity(m.values[VB.vowelOn] > 0.5 ? 1 : 0.6)
    }
}

// MARK: - Centre

struct CenterColumn: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        VStack(spacing: 8) {
            Pod(padding: 8, spacing: 24) {
                Knob(id: PID.key, label: "KEY", size: 34) { Names.idx(Names.notes, $0) }
                Knob(id: PID.scale, label: "SCALE", size: 34) { Names.idx(Names.scales, $0) }
            }
            DisplayView().frame(width: 344, height: 300)
            LFOPod()
        }
    }
}

struct Triangle: Shape {
    func path(in r: CGRect) -> Path {
        var p = Path()
        p.move(to: CGPoint(x: r.midX, y: r.minY))
        p.addLine(to: CGPoint(x: r.maxX, y: r.maxY))
        p.addLine(to: CGPoint(x: r.minX, y: r.maxY))
        p.closeSubpath()
        return p
    }
}

struct LFOPod: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        ZStack {
            Triangle()
                .fill(Theme.panel)
                .overlay(Triangle().stroke(Theme.stroke, style: StrokeStyle(lineWidth: 1, lineJoin: .round)))
                .frame(width: 300, height: 132)
                .offset(y: 2)
            VStack(spacing: -12) {
                Knob(id: PID.lfoShape, label: "LFO", size: 34, tint: Theme.lfo) { Names.idx(Names.lfoShapes, $0) }
                HStack(alignment: .bottom, spacing: 8) {
                    Knob(id: PID.lfoSpeed, label: "SPEED", size: 36, tint: Theme.lfo, format: Names.lfoRate)
                    LFOScope(trace: m.lfoTrace)
                        .frame(width: 84, height: 38)
                        .padding(.bottom, 24)
                    Knob(id: PID.lfoDepth, label: "DEPTH", size: 36, tint: Theme.lfo)
                }
            }
            .offset(y: 6)
            Button { m.lfoAssign.toggle() } label: {
                Text(m.lfoAssign ? "ASSIGNING" : "ASSIGN")
                    .font(.system(size: 8, weight: .heavy))
                    .tracking(1)
                    .foregroundColor(m.lfoAssign ? .black : Theme.lfo)
                    .padding(.horizontal, 8)
                    .padding(.vertical, 4)
                    .background(Capsule().fill(m.lfoAssign ? Theme.lfo : Theme.lfo.opacity(0.12)))
            }
            .buttonStyle(.plain)
            .help("While on, dragging any knob sets how far the LFO moves it. Same as ⌥-drag.")
            .offset(x: 132, y: -50)
        }
        .frame(width: Layout.center, height: 140)
    }
}

// MARK: - Bottom

struct BottomBar: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        HStack(alignment: .center, spacing: Layout.gap) {
            HStack {
                Spacer()
                Knob(id: VA.chorus, label: "CHORUS", size: 34, tint: Theme.a)
            }
            .frame(width: Layout.side)

            HStack(spacing: 34) {
                Knob(id: PID.reverb, label: "REVERB", size: 38)
                Knob(id: PID.volume, label: "VOLUME", size: 48)
                Knob(id: PID.speed, label: "SPEED", size: 38)
            }
            .frame(width: Layout.center)

            HStack {
                Knob(id: VB.chorus, label: "CHORUS", size: 34, tint: Theme.b)
                Spacer()
            }
            .frame(width: Layout.side)
        }
    }
}
