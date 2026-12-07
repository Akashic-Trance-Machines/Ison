import AVFoundation
import Combine
import AppKit
import DroneDSP
import SwiftUI

// MARK: - Parameter ids

enum PID {
    static func g<T: BinaryInteger>(_ x: T) -> Int { Int(x) }
    static let key = g(DP_KEY), scale = g(DP_SCALE)
    static let reverb = g(DP_REVERB), volume = g(DP_VOLUME), speed = g(DP_SPEED)
    static let tuneRef = g(DP_TUNE_REF), just = g(DP_JUST), glide = g(DP_GLIDE)
    static let revDecay = g(DP_REV_DECAY), voiceSize = g(DP_VOICE_SIZE), breath = g(DP_BREATH)
    static let width = g(DP_WIDTH), power = g(DP_POWER), shimmer = g(DP_SHIMMER)
    static let seqOn = g(DP_SEQ_ON), seqBpm = g(DP_SEQ_BPM), seqBeats = g(DP_SEQ_BEATS), seqLen = g(DP_SEQ_LEN)
    static let breathe = g(DP_BREATHE), brPhrase = g(DP_BR_PHRASE), brVariety = g(DP_BR_VARIETY)
    static let brInhale = g(DP_BR_INHALE), brAtOnce = g(DP_BR_ATONCE)
    static let count = g(DP_COUNT)
    /// Oscillators per voice (5 chord tones x the most singers a note the engine has): per-oscillator arrays.
    static let oscs = Int(drone_osc_per_voice())
    static let lfos = g(DRONE_NUM_LFOS)
    static let steps = g(DRONE_SEQ_STEPS)
    /// LFO n's shape (0), speed (1) or depth (2)
    static func lfo(_ n: Int, _ which: Int) -> Int { Int(drone_lfo_param(Int32(n), Int32(which))) }
    static func seqDeg(_ step: Int) -> Int { g(DP_SEQ_DEG0) + step }
    static func seqOct(_ step: Int) -> Int { g(DP_SEQ_OCT0) + step }
}

struct VoiceIDs {
    let voice: Int
    private func v<T: BinaryInteger>(_ x: T) -> Int { Int(DP_VOICE_BASE) + voice * Int(DV_COUNT) + Int(x) }
    var chord: Int { v(DV_CHORD) }
    var oct: Int { v(DV_OCT) }
    var spread: Int { v(DV_SPREAD) }
    var flutter: Int { v(DV_FLUTTER) }
    var wave: Int { v(DV_WAVE) }
    var pos: Int { v(DV_POS) }
    var swarm: Int { v(DV_SWARM) }
    var detune: Int { v(DV_DETUNE) }
    var lpf: Int { v(DV_LPF) }
    var res: Int { v(DV_RES) }
    var drive: Int { v(DV_DRIVE) }
    var vol: Int { v(DV_VOL) }
    var chorus: Int { v(DV_CHORUS) }
    var vowelOn: Int { v(DV_VOWEL_ON) }
    var vowel1: Int { v(DV_VOWEL1) }
    var vowel2: Int { v(DV_VOWEL2) }
    var vmix: Int { v(DV_VMIX) }
    var vres: Int { v(DV_VRES) }
    var lows: Int { v(DV_LOWS) }
    var stereo: Int { v(DV_STEREO) }
    var follow: Int { v(DV_FOLLOW) }
}

let VA = VoiceIDs(voice: 0)
let VB = VoiceIDs(voice: 1)

// MARK: - Names and formatting

enum Names {
    static let notes = ["C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"]
    static let scales = ["Major", "Minor", "Dorian", "Phrygian", "Lydian", "Mixolydian",
                         "Harm. Minor", "Bhairav", "Hijaz", "Todi"]
    static let chords = ["Unison", "Octave", "Fifth", "Fifth + 8va", "Triad", "Sus2", "Sus4",
                         "Sixth", "Seventh", "7 Sus4", "Add9", "Ninth", "Quartal"]
    static let waves = ["Classic", "Organ", "Vox", "Reed", "Glass"]
    static let vowels = ["A", "E", "I", "O", "U", "Ø", "Y", "Ɔ", "M"]
    static let vowelWords = ["ah", "eh", "ee", "oh", "oo", "eu", "uu", "aw", "hum"]
    static let lfoShapes = ["Sine", "Breath", "Shruti", "Drift", "Random"]
    static let romans = ["I", "II", "III", "IV", "V", "VI", "VII"]

    static func idx(_ list: [String], _ v: Float) -> String {
        let i = Int(v.rounded())
        return list.indices.contains(i) ? list[i] : "?"
    }

    /// The scale degree as a Roman numeral, by its triad: IV major, vi minor, vii° diminished, III+ augmented.
    static func roman(scale: Float, degree: Int) -> String {
        let d = ((degree % 7) + 7) % 7
        switch drone_triad_quality(Int32(scale.rounded()), Int32(d)) {
        case 1: return romans[d].lowercased()
        case 2: return romans[d].lowercased() + "°"
        case 3: return romans[d] + "+"
        default: return romans[d]
        }
    }

    static func noteNames(key: Float, semis: [Int]) -> String {
        let k = Int(key.rounded())
        var seen = Set<Int>()
        var names: [String] = []
        for s in semis {
            let pc = ((k + s) % 12 + 12) % 12
            if seen.insert(pc).inserted { names.append(notes[pc]) }
        }
        return names.joined(separator: " ")
    }

    /// The notes of a degree's chord in a scale, as a voice with this chord shape would play them.
    static func degreeNotes(key: Float, scale: Float, chord: Float, degree: Int) -> String {
        var out = [Int32](repeating: 0, count: 8)
        let n = Int(drone_degree_chord_semitones(Int32(scale.rounded()), Int32(chord.rounded()), Int32(degree), &out))
        return noteNames(key: key, semis: (0..<n).map { Int(out[$0]) })
    }

    static func hz(_ f: Float) -> String {
        f >= 1000 ? String(format: "%.1fk", f / 1000) : String(format: "%.0f", f)
    }

    static func lpfHz(_ x: Float) -> String { hz(30 * powf(2, x * 9.4)) }
    static func lowsHz(_ x: Float) -> String { hz(20 * powf(25, x)) + " Hz" }
    /// Voice size: how much bigger (+) or smaller (-) the singers are than neutral.
    static func size(_ x: Float) -> String {
        let p = Int(((powf(2, (x - 0.5) * 0.9) - 1) * 100).rounded())
        return p > 0 ? "+\(p)%" : "\(p)%"
    }
    static func lfoRate(_ x: Float) -> String {
        let f = 0.02 * powf(2, x * 9)
        return f < 1 ? String(format: "%.1f s", 1 / f) : String(format: "%.1f Hz", f)
    }
    static func oct(_ x: Float) -> String {
        let i = Int(x.rounded())
        return i > 0 ? "+\(i)" : "\(i)"
    }
    static func pct(_ x: Float) -> String { "\(Int((x * 100).rounded()))" }
    static func seconds(_ x: Float) -> String { String(format: "%.1f s", x) }
    static func decay(_ x: Float) -> String { String(format: "%.0f s", 2 * powf(20, x)) }

    /// A parameter's name for the matrix: the voice first where it has one.
    static func param(_ id: Int) -> String {
        let base = Int(DP_VOICE_BASE)
        if id >= base {
            let v = (id - base) / Int(DV_COUNT), d = (id - base) % Int(DV_COUNT)
            let names = ["Chord", "Octave", "Spread", "Flutter", "Wave", "Position", v == 0 ? "Swarm" : "Choir",
                         "Detune", "LPF", "Resonance", "Drive", "Volume", "Chorus", "Vowel on", "Vowel 1", "Vowel 2",
                         "Vowel mix", "Vowel res", "Lows", "Stereo", "Follow"]
            return (v == 0 ? "A · " : "B · ") + (names.indices.contains(d) ? names[d] : "?")
        }
        if id >= PID.seqDeg(0) && id < PID.seqDeg(PID.steps) { return "Seq step \(id - PID.seqDeg(0) + 1)" }
        if id >= PID.seqOct(0) && id < PID.seqOct(PID.steps) { return "Seq oct \(id - PID.seqOct(0) + 1)" }
        if id >= PID.breathe && id <= PID.brAtOnce {
            return ["Breathe", "Breath phrase", "Breath variety", "Inhale", "Breathing at once"][id - PID.breathe]
        }
        let g = ["Key", "Scale", "LFO 1 shape", "LFO 1 speed", "LFO 1 depth", "Reverb", "Volume", "Motion",
                 "A4", "Tuning", "Glide", "Decay", "Size", "Air", "Width", "Power", "Shimmer",
                 "LFO 2 shape", "LFO 2 speed", "LFO 2 depth", "LFO 3 shape", "LFO 3 speed", "LFO 3 depth",
                 "Seq on", "Seq BPM", "Seq beats", "Seq length"]
        return g.indices.contains(id) ? g[id] : "?"
    }

    /// The parameters an LFO may move, in the order the matrix offers them.
    static let destinations: [Int] = {
        var d = [PID.voiceSize, PID.reverb, PID.shimmer, PID.revDecay, PID.width, PID.speed, PID.breath, PID.breathe,
                 PID.brPhrase,
                 PID.lfo(0, 1), PID.lfo(0, 2), PID.lfo(1, 1), PID.lfo(1, 2), PID.lfo(2, 1), PID.lfo(2, 2), PID.seqBpm]
        for v in [VA, VB] {
            d += [v.pos, v.swarm, v.detune, v.flutter, v.spread, v.stereo, v.lpf, v.res, v.drive, v.vol, v.chorus,
                  v.vmix, v.vres, v.lows]
        }
        return d
    }()
}

// MARK: - Patches

struct Patch {
    var values: [Float]
    var mods: [Float] // DRONE_NUM_LFOS x DP_COUNT, LFO 1's first

    init() {
        values = [Float](repeating: 0, count: PID.count)
        mods = [Float](repeating: 0, count: PID.lfos * PID.count)
    }
}

/// Factory presets live in the shared C core (core/drone_presets.c), so the
/// macOS app and the FM-1 firmware have the same ones.
enum Presets {
    static let all: [(name: String, make: () -> Patch)] = (0..<Int(drone_preset_count())).map { i in
        (String(cString: drone_preset_name(Int32(i))), {
            var p = Patch()
            drone_preset_get(Int32(i), &p.values, &p.mods)
            return p
        })
    }

    static func base() -> Patch { all[0].make() }
}

/// A sound saved in the app (its own presets, kept in ~/Library/Application Support/Ison/presets.json).
struct UserPreset: Codable, Identifiable, Equatable {
    var name: String
    var values: [Float]
    var mods: [Float]
    var id: String { name }

    var patch: Patch {
        var p = Patch()
        // a preset saved by an earlier version is moved into this layout (core: drone_migrate)
        if values.count == PID.count {
            p.values = values
        } else if drone_migrate(values, Int32(values.count), &p.values, 0) != 1 {
            p = Presets.base()
        }
        if mods.count == PID.lfos * PID.count { p.mods = mods }
        return p
    }
}

enum UserPresets {
    static var file: URL {
        let dir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Ison", isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let file = dir.appendingPathComponent("presets.json")
        // the presets kept before the synth was called Ison
        let old = dir.deletingLastPathComponent().appendingPathComponent("Drone Synth/presets.json")
        if !FileManager.default.fileExists(atPath: file.path) && FileManager.default.fileExists(atPath: old.path) {
            try? FileManager.default.copyItem(at: old, to: file)
        }
        return file
    }

    static func load() -> [UserPreset] {
        guard let d = try? Data(contentsOf: file) else { return [] }
        return (try? JSONDecoder().decode([UserPreset].self, from: d)) ?? []
    }

    static func save(_ all: [UserPreset]) {
        let enc = JSONEncoder()
        enc.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let d = try? enc.encode(all) { try? d.write(to: file, options: .atomic) }
    }
}

/// One LFO route, for the matrix.
struct Route: Identifiable, Hashable {
    let lfo: Int
    let param: Int
    var amount: Float
    var id: Int { lfo * 10000 + param }
}

enum Tab: String, CaseIterable {
    case voices = "VOICES", matrix = "MATRIX", seq = "SEQUENCER", input = "INPUT"
}

/// The input reverb's parameters (core/include/ison_space.h).
enum SP {
    static let on = Int(SP_ON), gain = Int(SP_GAIN), model = Int(SP_MODEL), time = Int(SP_TIME), predelay = Int(SP_PREDELAY)
    static let color = Int(SP_COLOR), mod = Int(SP_MOD), mix = Int(SP_MIX), param = Int(SP_PARAM), hold = Int(SP_HOLD)
    static let shift = Int(SP_SHIFT)
    static let count = Int(SP_COUNT)
    static let shifts = (0..<Int(SPACE_NUM_SHIFTS)).map { String(cString: space_shift_name(Int32($0))) }
    /// Saved values from before a parameter was added: the new ones at their defaults.
    static func fill(_ p: [Float]) -> [Float]? {
        p.count >= Int(SP_SHIFT) && p.count <= count ? p + defaults[p.count...] : nil
    }
    static let models = (0..<Int(SPACE_NUM_MODELS)).map { String(cString: space_model_name(Int32($0))) }
    static func paramName(_ model: Int) -> String { String(cString: space_param_name(Int32(model))) }
    static let defaults: [Float] = {
        var v = [Float](repeating: 0, count: Int(SP_COUNT))
        space_defaults(&v)
        return v
    }()
}

// MARK: - Model

public final class SynthModel: ObservableObject {
    let dsp: OpaquePointer
    private var host: AudioHost?
    /// Inside a plugin (Ison.clap, .vst3, .component): the host runs the engine and keeps the sound.
    public let isPlugin: Bool
    /// In the plugin: the output silent or not (the FM-1 linked and playing).
    public var onMute: ((Bool) -> Void)?

    @Published private(set) var values: [Float]
    @Published private(set) var mods: [Float]
    @Published var lfoAssign = false
    @Published var selectedLfo = 0
    /// The modulators' BREATHE tab is shown (instead of the selected LFO).
    @Published var showBreath = false
    /// Singers per chord tone: the SWARM / CHOIR knobs fade them in up to this many (1..DRONE_MAX_LAYERS).
    @Published var voices: Int {
        didSet {
            drone_set_max_layers(dsp, Int32(voices))
            store.set(voices, forKey: "voices")
        }
    }
    @Published var tab: Tab = .voices
    @Published var showSettings = false
    @Published var presetName = ""
    @Published var audioError: String?
    /// The presets saved in the app, by name.
    @Published private(set) var userPresets: [UserPreset] = UserPresets.load()
    /// The FM-1 over USB MIDI (FM1Link.swift).
    let link: FM1Link
    private var linkWatch: AnyCancellable?
    /// Installs the Ison firmware (or another package) on a connected FM-1 (the app only).
    let flasher = FM1Flasher()
    private var flasherWatch: AnyCancellable?
    /// The Mac silent while the FM-1 is linked (it plays the sound then).
    @Published var muteWhenLinked: Bool {
        didSet {
            store.set(muteWhenLinked, forKey: "muteWhenLinked")
            updateMute()
        }
    }
    /// The Mac is silent now (linked, with muteWhenLinked on).
    var macMuted: Bool { muteWhenLinked && link.enabled && link.state == .linked }

    private var mutedNow = false
    private func updateMute() {
        let m = macMuted
        if host?.muted != m { host?.muted = m }
        if m != mutedNow {
            mutedNow = m
            onMute?(m)
        }
    }
    @Published var dark: Bool {
        didSet {
            ThemeStore.dark = dark
            store.set(dark, forKey: "dark")
        }
    }

    let defaults: [Float]
    /// Smoothed output peak for the meter (written by the display, not published).
    var meter: Float = 0
    /// The last cycle of each LFO, for its graph.
    let lfoTraces = (0..<Int(DRONE_NUM_LFOS)).map { _ in LFOTrace() }

    private let store: UserDefaults
    private var idleTimer: Timer?

    /// The app's model, with its own engine and audio output.
    public convenience init() { self.init(engine: nil) }

    /// engine: a plugin's engine, which the plugin renders (nil: the app's own); space: its input reverb.
    public init(engine: OpaquePointer?, space: OpaquePointer? = nil) {
        isPlugin = engine != nil
        self.space = space ?? space_create(192000, 48000)
        // a plugin's settings are its own (UserDefaults.standard there is the host's)
        store = isPlugin ? (UserDefaults(suiteName: "com.akashictrancemachines.ison.plugin") ?? .standard) : .standard
        if !isPlugin { Self.takeOldSettings() }
        dsp = engine ?? drone_create(48000)
        link = FM1Link(store: store, defaultOn: !isPlugin)
        values = [Float](repeating: 0, count: PID.count)
        mods = [Float](repeating: 0, count: PID.lfos * PID.count)
        defaults = Presets.base().values
        let saved = store
        let isDark = saved.object(forKey: "dark") as? Bool ?? true
        let singers = max(1, min(Int(DRONE_MAX_LAYERS), saved.object(forKey: "voices") as? Int ?? Int(DRONE_DEFAULT_LAYERS)))
        dark = isDark
        voices = singers
        // the input reverb, as it was left (its own settings, apart from the drone's presets)
        let p = (saved.array(forKey: "inputReverb") as? [Double])?.map(Float.init) ?? SP.defaults
        inputFx = SP.fill(p) ?? SP.defaults
        inputChannel = saved.object(forKey: "inputChannel") as? Int ?? 0
        inputDevice = saved.string(forKey: "inputDevice") ?? ""
        muteWhenLinked = saved.object(forKey: "muteWhenLinked") as? Bool ?? true
        ThemeStore.dark = isDark
        drone_set_max_layers(dsp, Int32(singers))

        if isPlugin || !restore() { load(Presets.all[1].make(), name: Presets.all[1].name, morph: false) }
        if !isPlugin {
            // build both voices' wavetables before the audio starts
            drone_prepare(dsp)
            do {
                host = try AudioHost(dsp: dsp, space: self.space)
            } catch {
                audioError = "Audio could not start: \(error.localizedDescription)"
            }
        }

        // the FM-1: its KEY / SCALE / OCT turns come here; linked, it gets the whole sound
        link.onSet = { [weak self] id, v in self?.set(id, v, fromLink: true) }
        link.onLinked = { [weak self] in
            guard let self else { return }
            self.link.patch(values: self.values, mods: self.mods, name: self.presetName, play: true)
        }
        linkWatch = link.objectWillChange.sink { [weak self] _ in
            self?.objectWillChange.send()
            DispatchQueue.main.async { self?.updateMute() } // (after the link's change has landed)
        }
        if link.enabled { link.start() }
        for i in 0..<SP.count { space_set(self.space, Int32(i), inputFx[i]) } // (self.space: the parameter `space` is nil in the app)
        if !isPlugin && store.bool(forKey: "inputOn") && AVCaptureDevice.authorizationStatus(for: .audio) == .authorized {
            startInput()
        }
        flasher.onBusy = { [weak self] busy in self?.link.suspended = busy }
        flasherWatch = flasher.objectWillChange.sink { [weak self] _ in self?.objectWillChange.send() }

        // wavetable rebuilds (a voice's WAVE changed) happen here, never in the audio callback; in a plugin, the
        // host's automation is taken into the knobs here too
        let dsp = self.dsp
        let t = Timer(timeInterval: 1.0 / 60.0, repeats: true) { [weak self] _ in
            _ = drone_idle(dsp, 2)
            self?.followEngine()
        }
        RunLoop.main.add(t, forMode: .common)
        idleTimer = t
    }

    deinit {
        idleTimer?.invalidate()
        if !isPlugin {
            host = nil
            drone_destroy(dsp)
            space_destroy(space)
        }
    }

    /// The plugin goes: no more timer or MIDI (its engine is freed after this).
    public func shutdown() {
        idleTimer?.invalidate()
        idleTimer = nil
        link.stop()
    }

    private var followTick = 0
    /// In the plugin: parameters the host moved (automation, a preset of the host's) into the knobs, 20 times a second.
    private func followEngine() {
        guard isPlugin else { return }
        followTick += 1
        if followTick % 3 != 0 { return }
        for i in 0..<PID.count {
            let x = drone_get_param(dsp, Int32(i))
            if values[i] != x {
                values[i] = x
                link.set(i, x)
            }
        }
    }

    /// The sound and settings the app kept before it was called Ison (another bundle identifier), once.
    private static func takeOldSettings() {
        let now = UserDefaults.standard
        guard now.object(forKey: "values") == nil, !now.bool(forKey: "tookOldSettings"),
              let old = UserDefaults(suiteName: "com.akashictrancemachines.dronesynth") else { return }
        for k in ["values", "mods3", "mods", "preset", "sizeUpIsBigger", "voices", "dark", "fm1Link", "muteWhenLinked"] {
            if let v = old.object(forKey: k) { now.set(v, forKey: k) }
        }
        now.set(true, forKey: "tookOldSettings")
    }

    // MARK: parameters

    func range(_ id: Int) -> (Float, Float) {
        var lo: Float = 0, hi: Float = 1
        drone_param_range(Int32(id), &lo, &hi)
        return (lo, hi)
    }

    func stepped(_ id: Int) -> Bool { drone_param_stepped(Int32(id)) != 0 }

    func set(_ id: Int, _ v: Float, fromLink: Bool = false) {
        let (lo, hi) = range(id)
        var x = min(max(v, lo), hi)
        if stepped(id) { x = x.rounded() }
        if values[id] != x {
            values[id] = x
            if !fromLink { link.set(id, x) }
        }
        drone_set_param(dsp, Int32(id), x)
    }

    func mod(_ lfo: Int, _ id: Int) -> Float { mods[lfo * PID.count + id] }

    func setMod(_ lfo: Int, _ id: Int, _ a: Float) {
        var x = min(max(a, -1), 1)
        if abs(x) < 0.02 { x = 0 }
        let key = lfo * 10000 + id
        if x != 0 { if !routeOrder.contains(key) { routeOrder.append(key) } } else { routeOrder.removeAll { $0 == key } }
        if mods[lfo * PID.count + id] != x {
            mods[lfo * PID.count + id] = x
            link.mod(lfo, id, x)
        }
        drone_set_lfo_mod(dsp, Int32(lfo), Int32(id), x)
    }

    /// The matrix's rows in the order they were made: a route keeps its row when its LFO or destination changes.
    private var routeOrder: [Int] = []

    func toggle(_ id: Int) { set(id, values[id] > 0.5 ? 0 : 1) }

    func effective(_ id: Int) -> Float { drone_get_effective(dsp, Int32(id)) }

    func binding(_ id: Int) -> Binding<Double> {
        Binding(get: { Double(self.values[id]) }, set: { self.set(id, Float($0)) })
    }

    func boolBinding(_ id: Int) -> Binding<Bool> {
        Binding(get: { self.values[id] > 0.5 }, set: { self.set(id, $0 ? 1 : 0) })
    }

    func clearMods() {
        for l in 0..<PID.lfos { for i in 0..<PID.count where mod(l, i) != 0 { setMod(l, i, 0) } }
    }

    /// Every route with an amount, in the order the rows were made (a preset's own routes LFO by LFO).
    var routes: [Route] {
        var all: [Int] = []
        for l in 0..<PID.lfos {
            for i in 0..<PID.count where mods[l * PID.count + i] != 0 { all.append(l * 10000 + i) }
        }
        routeOrder.removeAll { !all.contains($0) }
        for k in all where !routeOrder.contains(k) { routeOrder.append(k) }
        return routeOrder.map { Route(lfo: $0 / 10000, param: $0 % 10000, amount: mods[($0 / 10000) * PID.count + $0 % 10000]) }
    }

    /// A new route from the selected LFO to the first destination it does not move yet.
    func addRoute() {
        let l = selectedLfo
        if let id = Names.destinations.first(where: { mod(l, $0) == 0 }) { setMod(l, id, 0.5) }
    }

    func moveRoute(_ r: Route, lfo: Int? = nil, param: Int? = nil) {
        let nl = lfo ?? r.lfo, np = param ?? r.param
        if nl == r.lfo && np == r.param { return }
        let row = routeOrder.firstIndex(of: r.id)
        setMod(r.lfo, r.param, 0)
        setMod(nl, np, r.amount)
        if let row { // the same row as before
            routeOrder.removeAll { $0 == nl * 10000 + np }
            routeOrder.insert(nl * 10000 + np, at: min(row, routeOrder.count))
        }
    }

    // MARK: patches

    /// A preset: with morph, every setting moves there over the glide time (stepped ones crossfade).
    func load(_ p: Patch, name: String, morph: Bool) {
        let power = values[PID.power]
        if morph {
            var target = p.values
            target[PID.power] = power
            drone_morph(dsp, target, p.mods, max(0.05, values[PID.glide])) // over the glide time set now
            for i in 0..<PID.count where i != PID.power { values[i] = target[i] }
            mods = p.mods
            link.patch(values: values, mods: mods, name: name, play: true) // the FM-1 moves there too
        } else {
            for i in 0..<PID.count { set(i, p.values[i]) }
            for l in 0..<PID.lfos { for i in 0..<PID.count { setMod(l, i, p.mods[l * PID.count + i]) } }
            // A preset never switches the sound on or off.
            if presetName != "" { set(PID.power, power) }
        }
        presetName = name
    }

    // MARK: the input and its reverb

    /// The input reverb (core/space.c): the app's own, or the plugin's.
    let space: OpaquePointer
    @Published private(set) var inputFx: [Float] = SP.defaults {
        didSet { for i in 0..<SP.count { space_set(space, Int32(i), inputFx[i]) } }
    }
    /// The input taken (the app: a microphone or an interface; the plugin: the host's side chain, always there).
    @Published private(set) var inputOn = false
    @Published var inputChannel: Int = 0 {
        didSet { store.set(inputChannel, forKey: "inputChannel"); if inputOn { startInput() } }
    }
    /// The input device's UID ("": the Mac's default input).
    @Published var inputDevice: String = "" {
        didSet { store.set(inputDevice, forKey: "inputDevice"); if inputOn { startInput() } }
    }
    @Published private(set) var inputProblem: String?

    func setInputFx(_ id: Int, _ v: Float) {
        var lo: Float = 0, hi: Float = 1
        space_range(Int32(id), &lo, &hi)
        var x = min(max(v, lo), hi)
        if space_stepped(Int32(id)) != 0 { x = x.rounded() }
        if inputFx[id] != x { inputFx[id] = x }
        store.set(inputFx.map(Double.init), forKey: "inputReverb")
    }

    func toggleInputFx(_ id: Int) { setInputFx(id, inputFx[id] > 0.5 ? 0 : 1) }

    /// The input on or off. On asks for the microphone the first time (macOS asks the user).
    func setInput(_ on: Bool) {
        guard !isPlugin else { return }
        if !on {
            host?.stopInput()
            inputOn = false
            inputProblem = nil
            store.set(false, forKey: "inputOn")
            return
        }
        switch AVCaptureDevice.authorizationStatus(for: .audio) {
        case .authorized:
            startInput()
        case .notDetermined:
            AVCaptureDevice.requestAccess(for: .audio) { ok in
                DispatchQueue.main.async {
                    if ok { self.startInput() } else { self.inputProblem = "Ison may not use the microphone: allow it in System Settings → Privacy & Security → Microphone" }
                }
            }
        default:
            inputProblem = "Ison may not use the microphone: allow it in System Settings → Privacy & Security → Microphone"
        }
    }

    private func startInput() {
        guard let host else { return }
        let dev = InputDevices.all().first { $0.uid == inputDevice }?.id
        inputProblem = host.startInput(device: dev, channel: inputChannel)
        inputOn = true
        store.set(true, forKey: "inputOn")
    }

    /// The input's level and its reverb's, since the last look (the meters).
    func inputLevels() -> (Float, Float) {
        let i = space_input_peak(space), w = space_wet_peak(space)
        lastWet = w
        return (i, w)
    }
    /// The reverb's level at the last look (for a second picture of it).
    var lastWet: Float = 0

    /// The input's way to the output (the app): gaps, jumps, the input device's block size.
    func inputStats() -> (dropouts: Int, skips: Int, block: Int)? { isPlugin ? nil : host?.inputStats() }

    // MARK: the app's own presets

    var isUserPreset: Bool { userPresets.contains { $0.name == presetName } }

    /// The sound as it is now, kept under name (a preset of that name is replaced).
    func saveUserPreset(_ name: String) {
        let n = name.trimmingCharacters(in: .whitespaces)
        guard !n.isEmpty else { return }
        let p = UserPreset(name: n, values: values, mods: mods)
        if let i = userPresets.firstIndex(where: { $0.name == n }) { userPresets[i] = p } else { userPresets.append(p) }
        UserPresets.save(userPresets)
        presetName = n
    }

    func deleteUserPreset(_ name: String) {
        userPresets.removeAll { $0.name == name }
        UserPresets.save(userPresets)
    }

    /// The sound as it is now into the FM-1's user slot (0..7), under the preset's name.
    func uploadToFM1(slot: Int) {
        link.patch(values: values, mods: mods, name: presetName, play: true, slot: slot)
    }

    public func save() {
        if isPlugin { return } // (the host keeps a plugin's sound)
        store.set(values.map(Double.init), forKey: "values")
        store.set(mods.map(Double.init), forKey: "mods3")
        store.set(presetName, forKey: "preset")
        store.set(true, forKey: "sizeUpIsBigger")
    }

    private func restore() -> Bool {
        guard let v = store.array(forKey: "values") as? [Double] else { return false }
        // an earlier version's sound is moved into this layout (core: drone_migrate)
        let inV = v.map(Float.init)
        var p = Patch()
        guard drone_migrate(inV, Int32(inV.count), &p.values, 0) == 1 else { return false }
        if let m3 = store.array(forKey: "mods3") as? [Double], m3.count == PID.lfos * PID.count {
            p.mods = m3.map(Float.init)
        } else if let m = store.array(forKey: "mods") as? [Double] {
            // the one LFO of earlier versions becomes LFO 1
            var m1 = [Float](repeating: 0, count: PID.count)
            if drone_migrate(m.map(Float.init), Int32(m.count), &m1, 1) == 1 {
                for i in 0..<PID.count { p.mods[i] = m1[i] }
            }
        }
        // saved with 57 parameters before SIZE was turned round (up is now a bigger voice): flip it once
        // (a 54-value set is flipped by drone_migrate)
        if inV.count == Int(DRONE_COUNT_V2) && !store.bool(forKey: "sizeUpIsBigger") {
            p.values[PID.voiceSize] = 1 - p.values[PID.voiceSize]
            p.mods[PID.voiceSize] = -p.mods[PID.voiceSize]
        }
        load(p, name: store.string(forKey: "preset") ?? "Init", morph: false)
        return true
    }
}
