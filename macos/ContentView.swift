import AppKit
import DroneDSP
import SwiftUI

enum Layout {
    static let module: CGFloat = 280
    static let gap: CGFloat = 10
    static var total: CGFloat { module * 4 + gap * 3 }
    static let upperHeight: CGFloat = 418
    static let lowerHeight: CGFloat = 262
}

public struct ContentView: View {
    @EnvironmentObject var m: SynthModel

    public init() {}

    public var body: some View {
        VStack(spacing: Layout.gap) {
            TopBar()
            Group {
                switch m.tab {
                case .voices: VoicesTab()
                case .matrix: MatrixTab()
                case .seq: SeqTab()
                case .input: InputTab()
                }
            }
            .frame(width: Layout.total, height: Layout.upperHeight, alignment: .top)
            HStack(alignment: .top, spacing: Layout.gap) {
                ModulatorsModule().frame(width: 690, height: Layout.lowerHeight)
                KeyModule()
            }
        }
        .padding(.horizontal, 12)
        .padding(.bottom, 12)
        .fixedSize()
        .background(Theme.bg)
        .id(m.dark) // a theme change draws everything again
        .preferredColorScheme(m.dark ? .dark : .light)
        .sheet(isPresented: $m.showSettings) { SettingsView().environmentObject(m) }
    }
}

// MARK: - Top bar

struct TopBar: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        HStack(spacing: 14) {
            HStack(spacing: 0) {
                Text("ISON").font(Theme.label(19, .black)).foregroundColor(Theme.text)
                Text(" DRONE").font(Theme.label(19, .light)).foregroundColor(Theme.dim)
            }
            .tracking(1.5)
            .frame(width: 140, alignment: .leading)

            HStack(spacing: 2) {
                ForEach(Tab.allCases, id: \.self) { t in
                    Button { m.tab = t } label: {
                        VStack(spacing: 3) {
                            Circle().fill(m.tab == t ? Theme.b : Theme.p.line).frame(width: 5, height: 5)
                            Text(t.rawValue).font(Theme.label(11, .heavy)).tracking(0.8)
                                .foregroundColor(m.tab == t ? Theme.text : Theme.dim)
                        }
                        .frame(width: 92, height: 36)
                        .background(m.tab == t ? Theme.p.module : Color.clear)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                }
            }

            PresetField()
            Spacer(minLength: 0)
            if let err = m.audioError { Text(err).font(.system(size: 10)).foregroundColor(.red) }
            if !m.link.message.isEmpty && m.link.state != .none {
                Text(m.link.message).font(Theme.label(10, .semibold)).foregroundColor(Theme.dim).lineLimit(1)
            }
            FM1Badge()
            MacSoundButton()

            Button { m.dark.toggle() } label: {
                Image(systemName: m.dark ? "sun.max" : "moon")
                    .font(.system(size: 13, weight: .semibold)).foregroundColor(Theme.text)
                    .frame(width: 30, height: 26)
                    .background(RoundedRectangle(cornerRadius: 4).fill(Theme.p.module))
            }
            .buttonStyle(.plain)
            .help(m.dark ? "Light theme (desert)" : "Dark theme (warm grey)")

            Button { m.showSettings = true } label: {
                Image(systemName: "slider.horizontal.3")
                    .font(.system(size: 13, weight: .semibold)).foregroundColor(Theme.text)
                    .frame(width: 30, height: 26)
                    .background(RoundedRectangle(cornerRadius: 4).fill(Theme.p.module))
            }
            .buttonStyle(.plain)
            .keyboardShortcut(",", modifiers: .command)
            .help("Settings (⌘,)")

            PowerButton()
            Knob(id: PID.volume, label: "", size: 28, tint: Theme.text, onDeck: false)
                .help("Main volume")
            Meter().frame(width: 7, height: 38)
        }
        .padding(.horizontal, 10)
        .frame(height: 54)
        .background(Theme.p.bar)
        .padding(.horizontal, -12)
    }
}

struct PresetField: View {
    @EnvironmentObject var m: SynthModel
    @StateObject private var ask = NameAsk()

    /// The factory presets, then the app's own.
    private var all: [(name: String, make: () -> Patch)] {
        Presets.all + m.userPresets.map { u in (u.name, { u.patch }) }
    }

    private func step(_ d: Int) {
        let list = all, n = list.count
        let i = list.firstIndex { $0.name == m.presetName } ?? 0
        let p = list[(i + d + n) % n]
        m.load(p.make(), name: p.name, morph: true)
    }

    var body: some View {
        HStack(spacing: 0) {
            Menu {
                Section("Factory") {
                    ForEach(Presets.all, id: \.name) { p in
                        Button(p.name) { m.load(p.make(), name: p.name, morph: true) }
                    }
                }
                if !m.userPresets.isEmpty {
                    Section("My presets") {
                        ForEach(m.userPresets) { u in
                            Button(u.name) { m.load(u.patch, name: u.name, morph: true) }
                        }
                    }
                }
                Divider()
                if m.isUserPreset {
                    Button("Save “\(m.presetName)”") { m.saveUserPreset(m.presetName) }
                }
                Button("Save As…") { ask.start(m.isUserPreset ? m.presetName : m.presetName + " 2") }
                if m.isUserPreset {
                    Button("Delete “\(m.presetName)”") { m.deleteUserPreset(m.presetName) }
                }
                Divider()
                Menu("Save in the FM-1") {
                    ForEach(0..<max(m.link.slots.count, 8), id: \.self) { i in
                        let name = i < m.link.slots.count ? m.link.slots[i] : nil
                        Button("Slot \(i + 1)" + (name.map { ":  \($0)  (replace)" } ?? ":  empty")) { m.uploadToFM1(slot: i) }
                    }
                }
                .disabled(m.link.state != .linked)
            } label: {
                HStack {
                    Image(systemName: "waveform").font(.system(size: 10)).foregroundColor(Theme.b)
                    Text(m.presetName.isEmpty ? "Init" : m.presetName)
                        .font(Theme.label(13, .bold)).foregroundColor(Theme.p.fieldText)
                    Spacer()
                    Image(systemName: "chevron.down").font(.system(size: 8, weight: .bold)).foregroundColor(Theme.dim)
                }
                .padding(.horizontal, 8)
                .frame(width: 230, height: 26)
            }
            .menuStyle(.borderlessButton)
            .menuIndicator(.hidden)
            .fixedSize()
            ForEach([-1, 1], id: \.self) { d in
                Button { step(d) } label: {
                    Image(systemName: d < 0 ? "chevron.left" : "chevron.right")
                        .font(.system(size: 9, weight: .bold)).foregroundColor(Theme.text)
                        .frame(width: 24, height: 26)
                }
                .buttonStyle(.plain)
            }
        }
        .background(RoundedRectangle(cornerRadius: 4).fill(Theme.p.field))
        .overlay(RoundedRectangle(cornerRadius: 4).stroke(Theme.p.line))
        .help("A new preset moves there over the glide time")
        .alert("Save preset", isPresented: $ask.shown) {
            TextField("Name", text: $ask.name)
            Button("Save") { m.saveUserPreset(ask.name) }.keyboardShortcut(.defaultAction)
            Button("Cancel", role: .cancel) {}
        } message: {
            Text("The sound as it is now, kept in the app. The FM-1 keeps 15 characters of its name.")
        }
    }
}

/// The name asked for by Save As.
final class NameAsk: ObservableObject {
    @Published var shown = false
    @Published var name = ""
    func start(_ n: String) {
        name = n
        shown = true
    }
}

/// The Mac's own sound while the FM-1 is linked: on, or silent (the FM-1 plays it).
struct MacSoundButton: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let silent = m.muteWhenLinked, now = m.macMuted
        Button { m.muteWhenLinked.toggle() } label: {
            Image(systemName: silent ? "speaker.slash" : "speaker.wave.2")
                .font(.system(size: 12, weight: .semibold))
                .foregroundColor(now ? Theme.a : Theme.text)
                .frame(width: 30, height: 26)
                .background(RoundedRectangle(cornerRadius: 4).fill(Theme.p.module))
        }
        .buttonStyle(.plain)
        .help(silent
              ? (now ? "The Mac is silent: the FM-1 plays. Click: the Mac plays too"
                     : "The Mac goes silent while the FM-1 is linked. Click: the Mac always plays")
              : "The Mac plays while the FM-1 is linked too. Click: the Mac goes silent while linked")
    }
}

/// The FM-1 over USB: grey not there, amber found, teal connected (a click: the link on or off).
struct FM1Badge: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let st = m.link.state, on = m.link.enabled
        let c: Color = !on ? Theme.dim.opacity(0.5) : st == .linked ? Theme.b : st == .found ? Theme.a : Theme.dim
        Button { m.link.enabled.toggle() } label: {
            HStack(spacing: 5) {
                Circle().fill(c).frame(width: 7, height: 7)
                Text("FM-1").font(Theme.label(11, .heavy)).tracking(0.8)
                    .foregroundColor(st == .linked && on ? Theme.text : Theme.dim)
            }
            .frame(width: 58, height: 26)
            .background(RoundedRectangle(cornerRadius: 4).fill(Theme.p.module))
            .overlay(RoundedRectangle(cornerRadius: 4).stroke(st == .linked && on ? Theme.b.opacity(0.6) : Color.clear))
        }
        .buttonStyle(.plain)
        .help(!on ? "The FM-1 link is off: click to switch it on"
              : st == .linked ? "\(m.link.message). The FM-1 follows this app; its KEY, SCALE and OCT turns come back here. Click: link off"
              : st == .found ? "\(m.link.message.isEmpty ? "FM-1 found" : m.link.message): waiting for the Ison firmware to answer"
              : "No FM-1 on USB. Connect it with a cable (it runs the Ison firmware)")
    }
}

struct PowerButton: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let on = m.values[PID.power] > 0.5
        Button { m.toggle(PID.power) } label: {
            HStack(spacing: 6) {
                Image(systemName: "power").font(.system(size: 11, weight: .bold))
                Text(on ? "ON" : "OFF").font(Theme.label(11, .heavy)).tracking(1)
            }
            .foregroundColor(on ? Theme.p.display : Theme.dim)
            .frame(width: 64, height: 26)
            .background(RoundedRectangle(cornerRadius: 4).fill(on ? Theme.b : Theme.p.module))
        }
        .buttonStyle(.plain)
        .keyboardShortcut(.space, modifiers: [])
        .help("Start / stop the drone (space)")
    }
}

// MARK: - Voices

struct VoicesTab: View {
    var body: some View {
        HStack(alignment: .top, spacing: Layout.gap) {
            VoiceModule(voice: 0)
            VoiceModule(voice: 1)
            VowelModule()
            SpaceModule()
        }
    }
}

struct VoiceModule: View {
    @EnvironmentObject var m: SynthModel
    let voice: Int

    var body: some View {
        let ids = voice == 0 ? VA : VB, tint = Theme.voice(voice)
        Module(title: voice == 0 ? "SWARM A" : "CHOIR B", accent: tint, width: Layout.module) {
            MenuField(id: ids.wave, label: "", names: Names.waves.map { $0.uppercased() }, width: 92)
        } fields: {
            ValueField(id: ids.oct, label: "OCT", format: Names.oct, width: 62)
            MenuField(id: ids.chord, label: "CHORD", names: Names.chords, width: 128)
            LED(id: ids.follow, tint: Theme.p.seq, label: "SEQ")
                .help("This voice follows the chord sequencer (off: it holds the key's root)")
        } display: {
            WavetableView(voice: voice)
        } deck: {
            HStack(spacing: 12) {
                Knob(id: ids.pos, label: "POSITION", size: 32, tint: tint)
                Knob(id: ids.swarm, label: voice == 0 ? "SWARM" : "CHOIR", size: 32, tint: tint)
                Knob(id: ids.detune, label: "DETUNE", size: 32, tint: tint)
                Knob(id: ids.flutter, label: "FLUTTER", size: 32, tint: tint)
            }
            HStack(spacing: 12) {
                Knob(id: ids.spread, label: "SPREAD", size: 32, tint: tint)
                Knob(id: ids.lpf, label: "LPF", size: 32, tint: tint, format: Names.lpfHz)
                Knob(id: ids.res, label: "RES", size: 32, tint: tint)
                Knob(id: ids.chorus, label: "CHORUS", size: 32, tint: tint)
            }
            HStack(spacing: 12) {
                Knob(id: ids.drive, label: "DRIVE", size: 32, tint: tint)
                Knob(id: ids.vol, label: "VOL", size: 32, tint: tint)
                Knob(id: ids.stereo, label: "STEREO", size: 32, tint: tint)
                if voice == 1 {
                    Knob(id: PID.breathe, label: "BREATHE", size: 32, tint: tint)
                        .help("How deep the singers breathe, each in turn (0: never). The BREATHE tab below sets how.")
                }
            }
        }
    }
}

struct VowelModule: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let tint = Theme.b
        Module(title: "VOWEL", accent: tint, width: Layout.module) {
            LED(id: VB.vowelOn, tint: tint, label: "ON")
        } fields: {
            MenuField(id: VB.vowel1, label: "1", names: Names.vowels.indices.map { "\(Names.vowels[$0])  \(Names.vowelWords[$0])" }, width: 96)
            Image(systemName: "arrow.left.and.right").font(.system(size: 9)).foregroundColor(Theme.dim)
            MenuField(id: VB.vowel2, label: "2", names: Names.vowels.indices.map { "\(Names.vowels[$0])  \(Names.vowelWords[$0])" }, width: 96)
        } display: {
            VowelView()
        } deck: {
            HStack(spacing: 8) {
                Knob(id: VB.vowel1, label: "VOWEL 1", size: 30, tint: tint) { Names.idx(Names.vowels, $0) }
                Knob(id: VB.vmix, label: "MIX", size: 30, tint: tint)
                Knob(id: VB.vowel2, label: "VOWEL 2", size: 30, tint: tint) { Names.idx(Names.vowels, $0) }
                Knob(id: VB.vres, label: "RES", size: 30, tint: tint)
            }
            HStack(spacing: 8) {
                Knob(id: PID.voiceSize, label: "SIZE", size: 30, tint: tint, format: Names.size)
                Knob(id: VB.lows, label: "LOWS", size: 30, tint: tint, format: Names.lowsHz)
                Knob(id: PID.breath, label: "AIR", size: 30, tint: tint)
                    .help("A whisper of noise, shaped by the vowel")
            }
        }
    }
}

struct SpaceModule: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let tint = Theme.p.fx
        Module(title: "SPACE · FX", accent: tint, width: Layout.module) {
            Text("REVERB · SHIMMER · WIDTH").font(Theme.label(9, .bold)).foregroundColor(Theme.dim)
        } fields: {
            Text("Each dot an oscillator: left to right, low to high")
                .font(Theme.label(10, .medium)).foregroundColor(Theme.dim)
        } display: {
            SpaceView()
        } deck: {
            HStack(spacing: 8) {
                Knob(id: PID.reverb, label: "REVERB", size: 30, tint: tint)
                Knob(id: PID.revDecay, label: "DECAY", size: 30, tint: tint, format: Names.decay)
                Knob(id: PID.shimmer, label: "SHIMMER", size: 30, tint: tint)
                Knob(id: PID.width, label: "WIDTH", size: 30, tint: tint)
            }
            HStack(spacing: 8) {
                Knob(id: PID.speed, label: "MOTION", size: 30, tint: tint)
                Knob(id: PID.glide, label: "GLIDE", size: 30, tint: tint, format: Names.seconds)
            }
        }
    }
}

// MARK: - Modulators (always under the tabs)

struct ModulatorsModule: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let l = m.selectedLfo, tint = Theme.lfo(l)
        VStack(spacing: 0) {
            HStack(spacing: 0) {
                ForEach(0..<PID.lfos, id: \.self) { n in
                    let routes = m.routes.filter { $0.lfo == n }.count
                    let on = n == l && !m.showBreath
                    Button { m.selectedLfo = n; m.showBreath = false } label: {
                        HStack(spacing: 6) {
                            Text("LFO \(n + 1)").font(Theme.label(12, .heavy)).tracking(0.8)
                                .foregroundColor(on ? Theme.text : Theme.dim)
                            Text("\(routes)").font(Theme.mono(9)).foregroundColor(Theme.dim)
                            LFOLamp(lfo: n)
                                .padding(4)
                                .background(Circle().stroke(Theme.lfo(n).opacity(0.6)))
                                .onDrag { NSItemProvider(object: "lfo:\(n)" as NSString) }
                                .help("Drag onto a knob to let LFO \(n + 1) move it")
                        }
                        .padding(.horizontal, 12)
                        .frame(height: 28)
                        .background(on ? Theme.p.module : Theme.p.header)
                        .overlay(alignment: .bottom) { Rectangle().fill(on ? Theme.lfo(n) : .clear).frame(height: 2) }
                    }
                    .buttonStyle(.plain)
                }
                Button { m.showBreath = true } label: {
                    Text("BREATHE").font(Theme.label(12, .heavy)).tracking(0.8)
                        .foregroundColor(m.showBreath ? Theme.text : Theme.dim)
                        .padding(.horizontal, 12)
                        .frame(height: 28)
                        .background(m.showBreath ? Theme.p.module : Theme.p.header)
                        .overlay(alignment: .bottom) { Rectangle().fill(m.showBreath ? Theme.b : .clear).frame(height: 2) }
                }
                .buttonStyle(.plain)
                .help("How Choir B's singers breathe, each in turn")
                Spacer()
                Button { m.lfoAssign.toggle() } label: {
                    Text(m.lfoAssign ? "ASSIGNING LFO \(l + 1)" : "ASSIGN")
                        .font(Theme.label(10, .heavy)).tracking(0.8)
                        .foregroundColor(m.lfoAssign ? Theme.p.display : tint)
                        .padding(.horizontal, 10).frame(height: 20)
                        .background(RoundedRectangle(cornerRadius: 3).fill(m.lfoAssign ? tint : tint.opacity(0.15)))
                }
                .buttonStyle(.plain)
                .help("While on, dragging any knob sets how far the selected LFO moves it (same as ⌥-drag)")
                .padding(.trailing, 8)
            }
            .background(Theme.p.header)

            if m.showBreath {
                BreathePanel()
                    .frame(maxHeight: .infinity)
            } else {
            HStack(spacing: 0) {
                VStack(spacing: 4) {
                    ForEach(Names.lfoShapes.indices, id: \.self) { s in
                        let on = Int(m.values[PID.lfo(l, 0)].rounded()) == s
                        Button { m.set(PID.lfo(l, 0), Float(s)) } label: {
                            Text(Names.lfoShapes[s].uppercased()).font(Theme.label(11, .heavy))
                                .foregroundColor(on ? Theme.text : Theme.dim)
                                .frame(width: 86, height: 26)
                                .background(RoundedRectangle(cornerRadius: 3).fill(on ? tint.opacity(0.25) : Theme.p.field))
                                .overlay(RoundedRectangle(cornerRadius: 3).stroke(on ? tint : Theme.p.line))
                        }
                        .buttonStyle(.plain)
                    }
                    Spacer()
                }
                .padding(8)
                .frame(width: 104)
                .background(Theme.p.module)

                LFOGraph(lfo: l)
                    .background(Theme.p.display)

                VStack(spacing: 10) {
                    Knob(id: PID.lfo(l, 1), label: "RATE", size: 34, tint: tint, format: Names.lfoRate)
                    Knob(id: PID.lfo(l, 2), label: "DEPTH", size: 34, tint: tint)
                }
                .frame(width: 104)
                .frame(maxHeight: .infinity)
                .background(Theme.p.deck)
            }
            .frame(maxHeight: .infinity)
            }

            Text("Drag an LFO's dot onto a knob, or ⌥-drag a knob, to route it.  Right-click a knob to remove a route.  The MATRIX tab lists them all.")
                .font(Theme.label(10, .medium)).foregroundColor(Theme.dim)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, 10).frame(height: 22)
                .background(Theme.p.module)
        }
        .clipShape(RoundedRectangle(cornerRadius: 4))
        .overlay(RoundedRectangle(cornerRadius: 4).stroke(.black.opacity(0.35)))
    }
}

struct KeyModule: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        Module(title: "KEY · CHORDS", accent: Theme.p.key, width: 450, height: Layout.lowerHeight, displayHeight: 112) {
            LED(id: PID.just, tint: Theme.p.seq, label: "JUST")
                .help("Just intonation (off: equal temperament)")
        } fields: {
            MenuField(id: PID.key, label: "KEY", names: Names.notes, width: 76)
            MenuField(id: PID.scale, label: "SCALE", names: Names.scales, width: 150)
            LED(id: PID.seqOn, tint: Theme.p.seq, label: "SEQUENCER")
        } display: {
            KeyView()
        } deck: {
            HStack(spacing: 16) {
                Knob(id: PID.key, label: "KEY", size: 30, tint: Theme.p.key) { Names.idx(Names.notes, $0) }
                Knob(id: PID.scale, label: "SCALE", size: 30, tint: Theme.p.key) { Names.idx(Names.scales, $0) }
                Knob(id: PID.glide, label: "GLIDE", size: 30, tint: Theme.p.key, format: Names.seconds)
                Knob(id: PID.seqBpm, label: "BPM", size: 30, tint: Theme.p.seq) { String(format: "%.0f", $0) }
            }
        }
    }
}

// MARK: - Matrix

struct MatrixTab: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        VStack(spacing: 0) {
            HStack {
                Text("MOD MATRIX").font(Theme.label(12, .heavy)).tracking(1).foregroundColor(Theme.text)
                Text("\(m.routes.count) routes").font(Theme.mono(10)).foregroundColor(Theme.dim)
                Spacer()
                Button { m.addRoute() } label: {
                    Label("ADD ROUTE · LFO \(m.selectedLfo + 1)", systemImage: "plus")
                        .font(Theme.label(10, .heavy)).foregroundColor(Theme.lfo(m.selectedLfo))
                }
                .buttonStyle(.plain)
                Button { m.clearMods() } label: {
                    Text("CLEAR ALL").font(Theme.label(10, .heavy)).foregroundColor(Theme.dim)
                }
                .buttonStyle(.plain)
                .padding(.leading, 12)
            }
            .padding(.horizontal, 10).frame(height: 26)
            .background(Theme.p.header)

            HStack(spacing: 0) {
                col("SOURCE", 130)
                col("AMOUNT", 400)
                col("DESTINATION", 250)
                col("OUTPUT", 300)
                Spacer()
            }
            .frame(height: 22)
            .background(Theme.p.deck)

            ScrollView {
                VStack(spacing: 1) {
                    if m.routes.isEmpty {
                        Text("No routes yet. Drag an LFO's dot (below) onto a knob, ⌥-drag a knob, or press ADD ROUTE.")
                            .font(Theme.label(12, .medium)).foregroundColor(Theme.dim).padding(30)
                    }
                    ForEach(m.routes) { r in MatrixRow(route: r) }
                }
            }
            .background(Theme.p.display)
        }
        .frame(height: Layout.upperHeight)
        .clipShape(RoundedRectangle(cornerRadius: 4))
        .overlay(RoundedRectangle(cornerRadius: 4).stroke(.black.opacity(0.35)))
    }

    private func col(_ s: String, _ w: CGFloat) -> some View {
        Text(s).font(Theme.label(10, .heavy)).tracking(1).foregroundColor(Theme.p.deckText).frame(width: w)
    }
}

struct MatrixRow: View {
    @EnvironmentObject var m: SynthModel
    let route: Route
    @StateObject private var st = DragState()

    var body: some View {
        let tint = Theme.lfo(route.lfo)
        HStack(spacing: 0) {
            Menu {
                ForEach(0..<PID.lfos, id: \.self) { l in Button("LFO \(l + 1)") { m.moveRoute(route, lfo: l) } }
            } label: {
                HStack {
                    Circle().fill(tint).frame(width: 8, height: 8)
                    Text("LFO \(route.lfo + 1)").font(Theme.label(12, .bold)).foregroundColor(Theme.text)
                    Image(systemName: "chevron.down").font(.system(size: 7, weight: .bold)).foregroundColor(Theme.dim)
                }
                .frame(height: 30)
            }
            .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
            .frame(width: 130)

            // the amount: a bipolar slider from the middle
            GeometryReader { g in
                let w = g.size.width - 24, x0 = 12 + w / 2
                let a = CGFloat(route.amount)
                ZStack(alignment: .leading) {
                    Rectangle().fill(Theme.p.line).frame(width: w, height: 3).offset(x: 12)
                    Rectangle().fill(tint).frame(width: abs(a) * w / 2, height: 3).offset(x: a >= 0 ? x0 : x0 + a * w / 2)
                    Rectangle().fill(Theme.dim).frame(width: 1, height: 12).offset(x: x0)
                    Capsule().fill(Theme.p.pointer).frame(width: 18, height: 10)
                        .overlay(Capsule().stroke(tint, lineWidth: 1.5))
                        .offset(x: x0 + a * w / 2 - 9)
                    Text(String(format: "%+d%%", Int((route.amount * 100).rounded())))
                        .font(Theme.mono(9)).foregroundColor(Theme.dim).offset(x: g.size.width - 40, y: -9)
                }
                .frame(maxHeight: .infinity)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 0).onChanged { v in
                    let x = (v.location.x - x0) / (w / 2)
                    m.setMod(route.lfo, route.param, Float(max(-1, min(1, x))))
                })
            }
            .frame(width: 400, height: 30)

            Menu {
                Section("Voice A") { ForEach(Names.destinations.filter { $0 >= Int(DP_VOICE_BASE) && $0 < Int(DP_VOICE_BASE) + Int(DV_COUNT) }, id: \.self) { d in Button(Names.param(d)) { m.moveRoute(route, param: d) } } }
                Section("Voice B") { ForEach(Names.destinations.filter { $0 >= Int(DP_VOICE_BASE) + Int(DV_COUNT) }, id: \.self) { d in Button(Names.param(d)) { m.moveRoute(route, param: d) } } }
                Section("Global") { ForEach(Names.destinations.filter { $0 < Int(DP_VOICE_BASE) }, id: \.self) { d in Button(Names.param(d)) { m.moveRoute(route, param: d) } } }
            } label: {
                HStack {
                    Text(Names.param(route.param)).font(Theme.label(12, .bold)).foregroundColor(Theme.text)
                    Image(systemName: "chevron.down").font(.system(size: 7, weight: .bold)).foregroundColor(Theme.dim)
                }
                .frame(height: 30)
            }
            .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize()
            .frame(width: 250)

            Live { date in
                Canvas { ctx, size in
                    _ = date // (uses the tick: SwiftUI draws it again each one)
                    let (lo, hi) = m.range(route.param)
                    let base = CGFloat((m.values[route.param] - lo) / (hi - lo))
                    let eff = CGFloat((m.effective(route.param) - lo) / (hi - lo))
                    let y = size.height / 2 - 2
                    ctx.fill(Path(CGRect(x: 0, y: y, width: size.width, height: 4)), with: .color(Theme.p.line))
                    ctx.fill(Path(CGRect(x: 0, y: y, width: size.width * eff, height: 4)), with: .color(tint.opacity(0.8)))
                    ctx.fill(Path(CGRect(x: size.width * base - 1, y: y - 4, width: 2, height: 12)), with: .color(Theme.dim))
                }
            }
            .frame(width: 280, height: 30)
            .padding(.horizontal, 10)

            Spacer()
            Button { m.setMod(route.lfo, route.param, 0) } label: {
                Image(systemName: "xmark").font(.system(size: 10, weight: .bold)).foregroundColor(Theme.dim)
                    .frame(width: 30, height: 30)
            }
            .buttonStyle(.plain)
            .help("Remove this route")
        }
        .background(Theme.p.module.opacity(0.6))
    }
}

// MARK: - Sequencer

struct SeqTab: View {
    @EnvironmentObject var m: SynthModel

    static let patterns: [[Int]] = [[0, 3, 4, 5], [0, 4, 5, 3], [5, 3, 0, 4], [1, 4, 0], [0, 5, 2, 6], [0, 3], [0, 6, 5, 4], [0]]

    var body: some View {
        let scale = m.values[PID.scale]
        VStack(spacing: 0) {
            HStack {
                Text("CHORD SEQUENCER").font(Theme.label(12, .heavy)).tracking(1).foregroundColor(Theme.p.seq)
                Spacer()
                LED(id: PID.seqOn, tint: Theme.p.seq, label: "RUN")
            }
            .padding(.horizontal, 10).frame(height: 26)
            .background(Theme.p.header)

            HStack(alignment: .top, spacing: 18) {
                VStack(spacing: 6) {
                    SectionTitle(text: "TIME")
                    HStack(spacing: 10) {
                        Knob(id: PID.seqBpm, label: "BPM", size: 30, tint: Theme.p.seq, onDeck: false) { String(format: "%.0f", $0) }
                        Knob(id: PID.seqBeats, label: "BEATS", size: 30, tint: Theme.p.seq, onDeck: false) { "\(Int($0.rounded()))" }
                        Knob(id: PID.seqLen, label: "STEPS", size: 30, tint: Theme.p.seq, onDeck: false) { "\(Int($0.rounded()))" }
                        Knob(id: PID.glide, label: "GLIDE", size: 30, tint: Theme.p.seq, onDeck: false, format: Names.seconds)
                    }
                }
                .frame(width: 250)
                VStack(alignment: .leading, spacing: 8) {
                    SectionTitle(text: "FOLLOW")
                    LED(id: VA.follow, tint: Theme.a, label: "SWARM A")
                    LED(id: VB.follow, tint: Theme.b, label: "CHOIR B")
                    Text("A voice that does not follow holds the key's root.")
                        .font(Theme.label(10, .medium)).foregroundColor(Theme.dim).fixedSize(horizontal: false, vertical: true)
                }
                .frame(width: 170)
                VStack(spacing: 6) {
                    SectionTitle(text: "PATTERNS")
                    LazyVGrid(columns: Array(repeating: GridItem(.fixed(150), spacing: 6), count: 4), spacing: 6) {
                        ForEach(Self.patterns.indices, id: \.self) { i in
                            let p = Self.patterns[i]
                            Button {
                                for (s, d) in p.enumerated() {
                                    m.set(PID.seqDeg(s), Float(d))
                                    m.set(PID.seqOct(s), 0)
                                }
                                m.set(PID.seqLen, Float(p.count))
                            } label: {
                                Text(p.map { Names.roman(scale: scale, degree: $0) }.joined(separator: " · "))
                                    .font(Theme.label(12, .bold)).foregroundColor(Theme.text)
                                    .frame(width: 150, height: 26)
                                    .background(RoundedRectangle(cornerRadius: 3).fill(Theme.p.field))
                                    .overlay(RoundedRectangle(cornerRadius: 3).stroke(Theme.p.line))
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }
            }
            .padding(10)
            .frame(height: 120, alignment: .top)
            .background(Theme.p.module)

            HStack(spacing: 6) {
                ForEach(0..<PID.steps, id: \.self) { s in StepCell(step: s) }
            }
            .padding(8)
            .frame(maxHeight: .infinity)
            .background(Theme.p.display)
        }
        .frame(height: Layout.upperHeight)
        .clipShape(RoundedRectangle(cornerRadius: 4))
        .overlay(RoundedRectangle(cornerRadius: 4).stroke(.black.opacity(0.35)))
    }
}

struct StepCell: View {
    @EnvironmentObject var m: SynthModel
    let step: Int

    var body: some View {
        let len = Int(m.values[PID.seqLen].rounded())
        let inLoop = step < len
        let deg = Int(m.values[PID.seqDeg(step)].rounded())
        let oct = Int(m.values[PID.seqOct(step)].rounded())
        let scale = m.values[PID.scale]
        VStack(spacing: 6) {
            Button { m.set(PID.seqLen, Float(step + 1)) } label: {
                Text("STEP \(step + 1)").font(Theme.label(10, .heavy)).tracking(0.8)
                    .foregroundColor(inLoop ? Theme.dim : Theme.dim.opacity(0.6))
            }
            .buttonStyle(.plain)
            .help("End the loop here")
            HStack(spacing: 4) {
                Button { m.set(PID.seqDeg(step), Float((deg + 6) % 7)) } label: { Image(systemName: "chevron.left") }
                    .buttonStyle(.plain).foregroundColor(Theme.dim)
                Text(Names.roman(scale: scale, degree: deg))
                    .font(Theme.label(30, .heavy)).foregroundColor(inLoop ? Theme.p.seq : Theme.dim)
                    .frame(width: 70)
                Button { m.set(PID.seqDeg(step), Float((deg + 1) % 7)) } label: { Image(systemName: "chevron.right") }
                    .buttonStyle(.plain).foregroundColor(Theme.dim)
            }
            Text(Names.degreeNotes(key: m.values[PID.key], scale: scale, chord: m.values[VB.chord], degree: deg))
                .font(Theme.mono(10, .semibold)).foregroundColor(Theme.dim).lineLimit(1)
            HStack(spacing: 2) {
                ForEach([-1, 0, 1], id: \.self) { o in
                    Button { m.set(PID.seqOct(step), Float(o)) } label: {
                        Text(o == 0 ? "0" : (o < 0 ? "−8" : "+8"))
                            .font(Theme.label(11, .heavy))
                            .foregroundColor(o == oct ? Theme.p.display : Theme.dim)
                            .frame(width: 34, height: 20)
                            .background(RoundedRectangle(cornerRadius: 3).fill(o == oct ? Theme.p.seq : Theme.p.field))
                    }
                    .buttonStyle(.plain)
                    .help(o < 0 ? "Pull this chord an octave down" : o > 0 ? "Push this chord an octave up" : "As it is")
                }
            }
            Live { _ in
                let cur = Int(drone_get_seq_step(m.dsp)) == step
                let prog = cur ? CGFloat(drone_get_seq_progress(m.dsp)) : 0
                ZStack(alignment: .leading) {
                    Rectangle().fill(Theme.p.line)
                    Rectangle().fill(Theme.p.seq).frame(width: 120 * prog)
                }
                .frame(width: 120, height: 3)
            }
        }
        .padding(.vertical, 10)
        .frame(width: 134)
        .background(RoundedRectangle(cornerRadius: 4).fill(Theme.p.module))
        .overlay(StepHighlight(step: step))
        .opacity(inLoop ? 1 : 0.45)
    }
}

/// The step playing now: a lit border.
struct StepHighlight: View {
    @EnvironmentObject var m: SynthModel
    let step: Int
    var body: some View {
        Live { _ in
            RoundedRectangle(cornerRadius: 4)
                .stroke(Int(drone_get_seq_step(m.dsp)) == step ? Theme.p.seq : Theme.p.line, lineWidth: 1.5)
        }
    }
}

// MARK: - Breathing (Choir B)

struct BreathePanel: View {
    @EnvironmentObject var m: SynthModel

    var body: some View {
        let tint = Theme.b
        HStack(spacing: 0) {
            VStack(alignment: .leading, spacing: 6) {
                Text("Each singer of Choir B sings a phrase, lets go, breathes in and comes in again, each at its own moment.")
                    .font(Theme.label(10, .medium)).foregroundColor(Theme.dim)
                    .fixedSize(horizontal: false, vertical: true)
                Spacer()
                Knob(id: PID.breathe, label: "BREATHE", size: 32, tint: tint, onDeck: false)
            }
            .padding(8)
            .frame(width: 104)
            .background(Theme.p.module)

            BreathView().background(Theme.p.display)

            VStack(spacing: 6) {
                HStack(spacing: 6) {
                    Knob(id: PID.brPhrase, label: "PHRASE", size: 28, tint: tint, format: Names.seconds)
                    Knob(id: PID.brVariety, label: "VARIETY", size: 28, tint: tint)
                }
                HStack(spacing: 6) {
                    Knob(id: PID.brInhale, label: "INHALE", size: 28, tint: tint, format: Names.seconds)
                    Knob(id: PID.brAtOnce, label: "AT ONCE", size: 28, tint: tint)
                }
            }
            .frame(width: 140)
            .frame(maxHeight: .infinity)
            .background(Theme.p.deck)
        }
    }
}
