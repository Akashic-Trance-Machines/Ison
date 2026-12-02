import SwiftUI

struct ContentView: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        VStack(spacing: 14) {
            HeaderBar()
            HStack(alignment: .top, spacing: 18) {
                VoiceColumn(voice: 0).frame(width: 300)
                CenterColumn().frame(width: 360)
                VoiceColumn(voice: 1).frame(width: 330)
            }
            BottomBar()
        }
        .padding(.horizontal, 22)
        .padding(.top, 14)
        .padding(.bottom, 18)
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
                    .font(.system(size: 14, weight: .heavy))
                    .tracking(3)
                    .foregroundColor(Theme.text)
                Text("akashic trance machines")
                    .font(.system(size: 10, weight: .medium))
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
            Pod { outer; inner }
        } else {
            Pod { inner; outer }
        }
    }

    var body: some View {
        let ids = self.ids, tint = self.tint
        VStack(spacing: 10) {
            VStack(spacing: 2) {
                Text(voice == 0 ? "VOICE A" : "VOICE B")
                    .font(.system(size: 16, weight: .heavy))
                    .tracking(3)
                    .foregroundColor(tint)
                Rectangle().fill(tint).frame(width: 90, height: 2)
                Text(voice == 0 ? "continuous swarm" : "choir · vowel")
                    .font(.system(size: 9, weight: .medium))
                    .foregroundColor(Theme.dim)
                    .padding(.top, 2)
            }

            HStack(alignment: .center, spacing: 18) {
                if voice == 1 { Spacer(minLength: 0) }
                let chord = Knob(id: ids.chord, label: "CHORD", size: 56, tint: tint) { Names.idx(Names.chords, $0) }
                let flutter = Knob(id: ids.flutter, label: "FLUTTER", size: 30, tint: tint)
                if voice == 0 { flutter; chord } else { chord; flutter }
                if voice == 0 { Spacer(minLength: 0) }
            }
            .padding(.horizontal, 8)

            HStack(spacing: 22) {
                Knob(id: ids.oct, label: "OCT", size: 36, tint: tint, format: Names.oct)
                Knob(id: ids.spread, label: "SPREAD", size: 36, tint: tint)
            }

            pair(Knob(id: ids.wave, label: "WAVE", tint: tint) { Names.idx(Names.waves, $0) },
                 Knob(id: ids.pos, label: "POSITION", tint: tint))
            pair(Knob(id: ids.swarm, label: voice == 0 ? "SWARM" : "CHOIR", tint: tint),
                 Knob(id: ids.detune, label: "DETUNE", tint: tint))

            if voice == 1 { VowelPod() }

            pair(Knob(id: ids.res, label: "RES", tint: tint),
                 Knob(id: ids.lpf, label: "LPF", tint: tint, format: Names.lpfHz))
            pair(Knob(id: ids.drive, label: "DRIVE", tint: tint),
                 Knob(id: ids.vol, label: "VOL", tint: tint))
        }
    }
}

struct VowelPod: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        Pod(padding: 10) {
            VStack(spacing: 4) {
                PillToggle(id: VB.vowelOn, on: "ON", off: "OFF", tint: Theme.b)
                Text("VOWEL").font(.system(size: 7, weight: .heavy)).foregroundColor(Theme.dim)
            }
            Knob(id: VB.vowel1, label: "VOWEL 1", size: 40, tint: Theme.b) { Names.idx(Names.vowels, $0) }
            VStack(spacing: 0) {
                Knob(id: VB.vmix, label: "MIX", size: 26, tint: Theme.b)
                Knob(id: VB.vres, label: "RES", size: 26, tint: Theme.b)
            }
            Knob(id: VB.vowel2, label: "VOWEL 2", size: 40, tint: Theme.b) { Names.idx(Names.vowels, $0) }
        }
        .opacity(m.values[VB.vowelOn] > 0.5 ? 1 : 0.6)
    }
}

// MARK: - Centre

struct CenterColumn: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        VStack(spacing: 12) {
            Pod {
                Knob(id: PID.key, label: "KEY", size: 40) { Names.idx(Names.notes, $0) }
                Knob(id: PID.scale, label: "SCALE", size: 40) { Names.idx(Names.scales, $0) }
            }
            DisplayView().frame(width: 344, height: 324)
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
                .frame(width: 290, height: 150)
                .offset(y: 4)
            VStack(spacing: -10) {
                Knob(id: PID.lfoShape, label: "LFO", size: 40, tint: Theme.lfo) { Names.idx(Names.lfoShapes, $0) }
                HStack(alignment: .bottom, spacing: 8) {
                    Knob(id: PID.lfoSpeed, label: "SPEED", size: 40, tint: Theme.lfo, format: Names.lfoRate)
                    LFOScope(trace: m.lfoTrace)
                        .frame(width: 84, height: 40)
                        .padding(.bottom, 24)
                    Knob(id: PID.lfoDepth, label: "DEPTH", size: 40, tint: Theme.lfo)
                }
            }
            .offset(y: 8)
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
            .offset(x: 128, y: -58)
        }
        .frame(height: 162)
    }
}

// MARK: - Bottom

struct BottomBar: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        HStack(alignment: .center, spacing: 18) {
            HStack {
                Spacer()
                Knob(id: VA.chorus, label: "CHORUS", size: 38, tint: Theme.a)
            }
            .frame(width: 300)

            HStack(spacing: 34) {
                Knob(id: PID.reverb, label: "REVERB", size: 44)
                Knob(id: PID.volume, label: "VOLUME", size: 58)
                Knob(id: PID.speed, label: "SPEED", size: 44)
            }
            .frame(width: 360)

            HStack {
                Knob(id: VB.chorus, label: "CHORUS", size: 38, tint: Theme.b)
                Spacer()
                Button { m.showSettings = true } label: {
                    Label("Settings", systemImage: "slider.horizontal.3")
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundColor(Theme.text)
                        .padding(.horizontal, 10)
                        .padding(.vertical, 6)
                        .background(Capsule().fill(Color.white.opacity(0.06)))
                }
                .buttonStyle(.plain)
                .keyboardShortcut(",", modifiers: .command)
            }
            .frame(width: 330)
        }
    }
}
