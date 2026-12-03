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
    static let width = g(DP_WIDTH), power = g(DP_POWER), shimmer = g(DP_SHIMMER)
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
    var stereo: Int { v(DV_STEREO) }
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
}

// MARK: - Patches

struct Patch {
    var values: [Float]
    var mods: [Float]

    init() {
        values = [Float](repeating: 0, count: PID.count)
        mods = [Float](repeating: 0, count: PID.count)
    }
}

/// Factory presets live in the shared C core (core/drone_presets.c), so the
/// macOS app and the FM-1 firmware have the same ones.
enum Presets {
    static let all: [(name: String, make: () -> Patch)] = (0..<Int(drone_preset_count())).map { i in
        (String(cString: drone_preset_name(Int32(i))), {
            var v = [Float](repeating: 0, count: PID.count)
            var m = [Float](repeating: 0, count: PID.count)
            drone_preset_get(Int32(i), &v, &m)
            var p = Patch()
            p.values = v
            p.mods = m
            return p
        })
    }

    static func base() -> Patch { all[0].make() }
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

    private var idleTimer: Timer?

    init() {
        dsp = drone_create(48000)
        values = [Float](repeating: 0, count: PID.count)
        mods = [Float](repeating: 0, count: PID.count)
        defaults = Presets.base().values

        if !restore() { load(Presets.all[1].make(), name: Presets.all[1].name) }
        // build both voices' wavetables before the audio starts
        drone_prepare(dsp)

        do {
            host = try AudioHost(dsp: dsp)
        } catch {
            audioError = "Audio could not start: \(error.localizedDescription)"
        }

        // wavetable rebuilds (a voice's WAVE changed) happen here, never in the audio callback
        let dsp = self.dsp
        let t = Timer(timeInterval: 1.0 / 60.0, repeats: true) { _ in _ = drone_idle(dsp, 4) }
        RunLoop.main.add(t, forMode: .common)
        idleTimer = t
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
        store.set(true, forKey: "sizeUpIsBigger")
    }

    private func restore() -> Bool {
        guard let v = store.array(forKey: "values") as? [Double],
              let m = store.array(forKey: "mods") as? [Double], v.count == m.count
        else { return false }
        // an earlier version's sound is moved into this layout (core: drone_migrate)
        let inV = v.map(Float.init), inM = m.map(Float.init)
        var p = Patch()
        guard drone_migrate(inV, Int32(inV.count), &p.values, 0) == 1,
              drone_migrate(inM, Int32(inM.count), &p.mods, 1) == 1
        else { return false }
        // saved in this layout before SIZE was turned round (up is now a bigger voice): flip it once
        // (a 54-value set is flipped by drone_migrate)
        if inV.count == PID.count && !store.bool(forKey: "sizeUpIsBigger") {
            p.values[PID.voiceSize] = 1 - p.values[PID.voiceSize]
            p.mods[PID.voiceSize] = -p.mods[PID.voiceSize]
        }
        load(p, name: store.string(forKey: "preset") ?? "Init")
        return true
    }
}
