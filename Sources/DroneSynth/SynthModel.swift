import AppKit
import DroneDSP
import SwiftUI

// MARK: - Parameter ids

enum PID {
    static func g<T: BinaryInteger>(_ x: T) -> Int { Int(x) }
    static let key = g(DP_KEY), scale = g(DP_SCALE)
    static let lfoShape = g(DP_LFO_SHAPE), lfoSpeed = g(DP_LFO_SPEED), lfoDepth = g(DP_LFO_DEPTH)
    static let reverb = g(DP_REVERB), volume = g(DP_VOLUME), speed = g(DP_SPEED)
    static let tuneRef = g(DP_TUNE_REF), just = g(DP_JUST), glide = g(DP_GLIDE)
    static let revDecay = g(DP_REV_DECAY), voiceSize = g(DP_VOICE_SIZE), breath = g(DP_BREATH)
    static let width = g(DP_WIDTH), power = g(DP_POWER)
    static let count = g(DP_COUNT)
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
    static let lfoShapes = ["Sine", "Breath", "Shruti", "Random"]

    static func idx(_ list: [String], _ v: Float) -> String {
        let i = Int(v.rounded())
        return list.indices.contains(i) ? list[i] : "?"
    }

    static func chordNotes(key: Float, scale: Float, chord: Float) -> String {
        var out = [Int32](repeating: 0, count: 8)
        let n = Int(drone_chord_semitones(Int32(scale.rounded()), Int32(chord.rounded()), &out))
        let k = Int(key.rounded())
        var seen = Set<Int>()
        var names: [String] = []
        for i in 0..<n {
            let pc = (k + Int(out[i])) % 12
            if seen.insert(pc).inserted { names.append(notes[pc]) }
        }
        return names.joined(separator: " ")
    }

    static func hz(_ f: Float) -> String {
        f >= 1000 ? String(format: "%.1fk", f / 1000) : String(format: "%.0f", f)
    }

    static func lpfHz(_ x: Float) -> String { hz(30 * powf(2, x * 9.4)) }
    static func lowsHz(_ x: Float) -> String { hz(20 * powf(25, x)) + " Hz" }
    static func lfoRate(_ x: Float) -> String {
        let f = 0.02 * powf(2, x * 9)
        return f < 1 ? String(format: "%.1f s", 1 / f) : String(format: "%.1f Hz", f)
    }
    static func oct(_ x: Float) -> String {
        let i = Int(x.rounded())
        return i > 0 ? "+\(i)" : "\(i)"
    }
    static func pct(_ x: Float) -> String { "\(Int((x * 100).rounded()))" }
}

// MARK: - Patches

struct Patch {
    var values: [Float]
    var mods: [Float]

    init() {
        values = [Float](repeating: 0, count: PID.count)
        mods = [Float](repeating: 0, count: PID.count)
    }

    subscript(id: Int) -> Float {
        get { values[id] }
        set { values[id] = newValue }
    }

    mutating func mod(_ id: Int, _ a: Float) { mods[id] = a }

    mutating func voice(_ v: VoiceIDs, _ settings: [(KeyPath<VoiceIDs, Int>, Float)]) {
        for (kp, x) in settings { values[v[keyPath: kp]] = x }
    }
}

enum Presets {
    static func base() -> Patch {
        var p = Patch()
        p[PID.key] = 2
        p[PID.scale] = 2
        p[PID.lfoShape] = 3
        p[PID.lfoSpeed] = 0.3
        p[PID.lfoDepth] = 0.6
        p[PID.reverb] = 0.55
        p[PID.volume] = 0.7
        p[PID.speed] = 0.5
        p[PID.tuneRef] = 440
        p[PID.just] = 1
        p[PID.glide] = 3
        p[PID.revDecay] = 0.6
        p[PID.voiceSize] = 0.5
        p[PID.breath] = 0.2
        p[PID.width] = 0.7
        p[PID.power] = 1
        p.voice(VA, [(\.chord, 2), (\.oct, -1), (\.spread, 0.25), (\.flutter, 0.3), (\.wave, 1),
                     (\.pos, 0.4), (\.swarm, 0.5), (\.detune, 0.3), (\.lpf, 0.55), (\.res, 0.15),
                     (\.drive, 0.15), (\.vol, 0.6), (\.chorus, 0.3), (\.vowelOn, 0), (\.vowel1, 3),
                     (\.vowel2, 0), (\.vmix, 0.5), (\.vres, 0.5), (\.lows, 0.5)])
        p.voice(VB, [(\.chord, 0), (\.oct, 0), (\.spread, 0.2), (\.flutter, 0.35), (\.wave, 2),
                     (\.pos, 0.65), (\.swarm, 0.5), (\.detune, 0.25), (\.lpf, 0.85), (\.res, 0.1),
                     (\.drive, 0.1), (\.vol, 0.7), (\.chorus, 0.25), (\.vowelOn, 1), (\.vowel1, 3),
                     (\.vowel2, 0), (\.vmix, 0.4), (\.vres, 0.55), (\.lows, 0.5)])
        p.mod(VB.vmix, 0.8)
        return p
    }

    static let all: [(name: String, make: () -> Patch)] = [
        ("Init", base),
        ("Monks in a Cave", {
            var p = base()
            p[PID.key] = 2; p[PID.scale] = 2
            p[PID.lfoShape] = 3; p[PID.lfoSpeed] = 0.22; p[PID.lfoDepth] = 0.9
            p[PID.reverb] = 0.85; p[PID.revDecay] = 0.85; p[PID.speed] = 0.35; p[PID.breath] = 0.3
            p.voice(VA, [(\.chord, 1), (\.oct, -1), (\.wave, 1), (\.pos, 0.25), (\.swarm, 0.3),
                         (\.detune, 0.15), (\.lpf, 0.4), (\.vol, 0.45), (\.chorus, 0.2)])
            p.voice(VB, [(\.chord, 0), (\.oct, 0), (\.wave, 2), (\.pos, 0.75), (\.swarm, 0.6),
                         (\.detune, 0.2), (\.flutter, 0.45), (\.vowelOn, 1), (\.vowel1, 3),
                         (\.vowel2, 0), (\.vmix, 0.5), (\.vres, 0.75), (\.lows, 0.6), (\.lpf, 0.9),
                         (\.vol, 0.8), (\.chorus, 0.2)])
            p.mod(VB.vmix, 1.0)
            return p
        }),
        ("Overtone Singer", {
            var p = base()
            p[PID.key] = 9; p[PID.scale] = 5
            p[PID.lfoShape] = 0; p[PID.lfoSpeed] = 0.12; p[PID.lfoDepth] = 1
            p[PID.reverb] = 0.7; p[PID.revDecay] = 0.7
            p.voice(VA, [(\.chord, 1), (\.oct, -1), (\.wave, 0), (\.pos, 0.1), (\.vol, 0.3),
                         (\.lpf, 0.35)])
            p.voice(VB, [(\.chord, 0), (\.oct, -1), (\.wave, 2), (\.pos, 0.9), (\.swarm, 0.2),
                         (\.detune, 0.1), (\.flutter, 0.2), (\.vowelOn, 1), (\.vowel1, 4),
                         (\.vowel2, 2), (\.vmix, 0.5), (\.vres, 0.95), (\.lows, 0.55),
                         (\.lpf, 1), (\.vol, 0.85), (\.drive, 0.25)])
            p.mod(VB.vmix, 1.0)
            return p
        }),
        ("Shruti Box", {
            var p = base()
            p[PID.key] = 0; p[PID.scale] = 0
            p[PID.lfoShape] = 2; p[PID.lfoSpeed] = 0.28; p[PID.lfoDepth] = 0.5
            p[PID.reverb] = 0.45
            p.voice(VA, [(\.chord, 3), (\.oct, -1), (\.wave, 3), (\.pos, 0.35), (\.swarm, 0.4),
                         (\.detune, 0.3), (\.lpf, 0.6), (\.vol, 0.7)])
            p.voice(VB, [(\.chord, 2), (\.oct, 0), (\.wave, 3), (\.pos, 0.6), (\.vowelOn, 0),
                         (\.lpf, 0.7), (\.vol, 0.5)])
            p.mods = [Float](repeating: 0, count: PID.count)
            p.mod(VA.vol, 0.35)
            p.mod(VB.vol, 0.35)
            p.mod(VA.lpf, 0.2)
            return p
        }),
        ("Glass Choir", {
            var p = base()
            p[PID.key] = 4; p[PID.scale] = 4
            p[PID.lfoShape] = 1; p[PID.lfoSpeed] = 0.25
            p[PID.reverb] = 0.75; p[PID.revDecay] = 0.75; p[PID.width] = 1
            p.voice(VA, [(\.chord, 4), (\.oct, 0), (\.spread, 0.5), (\.wave, 4), (\.pos, 0.3),
                         (\.swarm, 0.6), (\.lpf, 0.7), (\.vol, 0.45), (\.chorus, 0.5)])
            p.voice(VB, [(\.chord, 10), (\.oct, 0), (\.spread, 0.6), (\.wave, 2), (\.pos, 0.5),
                         (\.swarm, 0.9), (\.detune, 0.35), (\.vowel1, 2), (\.vowel2, 1),
                         (\.vres, 0.4), (\.chorus, 0.4)])
            p.mod(VA.pos, 0.6)
            return p
        }),
        // Accompaniment presets: only root, fifth and octave, so the drone never
        // clashes with the flute; everything sits below the flute's register.
        ("Kaval D · Hijaz", {
            var p = base()
            p[PID.key] = 2; p[PID.scale] = 8; p[PID.just] = 1
            p[PID.lfoShape] = 3; p[PID.lfoSpeed] = 0.25; p[PID.lfoDepth] = 0.7
            p[PID.reverb] = 0.55; p[PID.revDecay] = 0.65; p[PID.speed] = 0.4; p[PID.breath] = 0.2
            // tanpura-like buzz on D-A
            p.voice(VA, [(\.chord, 2), (\.oct, -1), (\.spread, 0.15), (\.flutter, 0.25), (\.wave, 3),
                         (\.pos, 0.55), (\.swarm, 0.45), (\.detune, 0.2), (\.lpf, 0.6), (\.res, 0.15),
                         (\.drive, 0.2), (\.vol, 0.55), (\.chorus, 0.2)])
            // low choir on D2 + D3, slowly changing vowel
            p.voice(VB, [(\.chord, 1), (\.oct, 0), (\.spread, 0), (\.flutter, 0.35), (\.wave, 2),
                         (\.pos, 0.6), (\.swarm, 0.5), (\.detune, 0.2), (\.vowelOn, 1), (\.vowel1, 3),
                         (\.vowel2, 0), (\.vmix, 0.45), (\.vres, 0.6), (\.lows, 0.55), (\.lpf, 0.8),
                         (\.res, 0.05), (\.drive, 0.1), (\.vol, 0.6), (\.chorus, 0.2)])
            p.mods = [Float](repeating: 0, count: PID.count)
            p.mod(VB.vmix, 0.8)
            p.mod(VA.pos, 0.25)
            return p
        }),
        ("Flute G minor", {
            var p = base()
            // G minor pentatonic = G Bb C D F: drone on G-D, all five notes fit
            p[PID.key] = 7; p[PID.scale] = 1; p[PID.just] = 1
            p[PID.lfoShape] = 1; p[PID.lfoSpeed] = 0.2; p[PID.lfoDepth] = 0.5
            p[PID.reverb] = 0.65; p[PID.revDecay] = 0.75; p[PID.speed] = 0.35; p[PID.breath] = 0.25
            // soft, round fifth G1-D2
            p.voice(VA, [(\.chord, 2), (\.oct, -1), (\.spread, 0), (\.flutter, 0.2), (\.wave, 0),
                         (\.pos, 0.15), (\.swarm, 0.5), (\.detune, 0.25), (\.lpf, 0.5), (\.res, 0.1),
                         (\.drive, 0.05), (\.vol, 0.6), (\.chorus, 0.35)])
            // humming choir on G2, breathing between "oo" and "oh"
            p.voice(VB, [(\.chord, 0), (\.oct, 0), (\.spread, 0), (\.flutter, 0.3), (\.wave, 2),
                         (\.pos, 0.45), (\.swarm, 0.6), (\.detune, 0.25), (\.vowelOn, 1), (\.vowel1, 4),
                         (\.vowel2, 3), (\.vmix, 0.5), (\.vres, 0.45), (\.lows, 0.5), (\.lpf, 0.7),
                         (\.res, 0.05), (\.drive, 0.05), (\.vol, 0.55), (\.chorus, 0.3)])
            p.mods = [Float](repeating: 0, count: PID.count)
            p.mod(VB.vmix, 0.9)
            p.mod(VB.vol, 0.15)
            return p
        }),
    ]
}

// MARK: - Model

final class SynthModel: ObservableObject {
    let dsp: OpaquePointer
    private var host: AudioHost?

    @Published private(set) var values: [Float]
    @Published private(set) var mods: [Float]
    @Published var lfoAssign = false
    @Published var showSettings = false
    @Published var presetName = ""
    @Published var audioError: String?

    let defaults: [Float]
    /// Smoothed output peak for the meter (written by the display, not published).
    var meter: Float = 0
    /// Last LFO cycle, for the scope.
    let lfoTrace = LFOTrace()

    private let store = UserDefaults.standard

    init() {
        dsp = drone_create(48000)
        values = [Float](repeating: 0, count: PID.count)
        mods = [Float](repeating: 0, count: PID.count)
        defaults = Presets.base().values

        if !restore() { load(Presets.all[1].make(), name: Presets.all[1].name) }

        do {
            host = try AudioHost(dsp: dsp)
        } catch {
            audioError = "Audio could not start: \(error.localizedDescription)"
        }
    }

    deinit { drone_destroy(dsp) }

    // MARK: parameters

    func range(_ id: Int) -> (Float, Float) {
        var lo: Float = 0, hi: Float = 1
        drone_param_range(Int32(id), &lo, &hi)
        return (lo, hi)
    }

    func stepped(_ id: Int) -> Bool { drone_param_stepped(Int32(id)) != 0 }

    func set(_ id: Int, _ v: Float) {
        let (lo, hi) = range(id)
        var x = min(max(v, lo), hi)
        if stepped(id) { x = x.rounded() }
        if values[id] != x { values[id] = x }
        drone_set_param(dsp, Int32(id), x)
    }

    func setMod(_ id: Int, _ a: Float) {
        var x = min(max(a, -1), 1)
        if abs(x) < 0.02 { x = 0 }
        if mods[id] != x { mods[id] = x }
        drone_set_mod(dsp, Int32(id), x)
    }

    func toggle(_ id: Int) { set(id, values[id] > 0.5 ? 0 : 1) }

    func effective(_ id: Int) -> Float { drone_get_effective(dsp, Int32(id)) }

    func binding(_ id: Int) -> Binding<Double> {
        Binding(get: { Double(self.values[id]) }, set: { self.set(id, Float($0)) })
    }

    func boolBinding(_ id: Int) -> Binding<Bool> {
        Binding(get: { self.values[id] > 0.5 }, set: { self.set(id, $0 ? 1 : 0) })
    }

    func clearMods() {
        for i in 0..<PID.count { setMod(i, 0) }
    }

    // MARK: patches

    func load(_ p: Patch, name: String) {
        let power = values[PID.power]
        for i in 0..<PID.count {
            set(i, p.values[i])
            setMod(i, p.mods[i])
        }
        // A preset never switches the sound on or off.
        if presetName != "" { set(PID.power, power) }
        presetName = name
    }

    func save() {
        store.set(values.map(Double.init), forKey: "values")
        store.set(mods.map(Double.init), forKey: "mods")
        store.set(presetName, forKey: "preset")
    }

    private func restore() -> Bool {
        guard let v = store.array(forKey: "values") as? [Double], v.count == PID.count,
              let m = store.array(forKey: "mods") as? [Double], m.count == PID.count
        else { return false }
        var p = Patch()
        p.values = v.map(Float.init)
        p.mods = m.map(Float.init)
        load(p, name: store.string(forKey: "preset") ?? "Init")
        return true
    }
}
