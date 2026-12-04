import AppKit
import DroneDSP
import SwiftUI

// The plugins' Swift side (plugin/clap/ison_clap.c and plugin/auv3 call these): a plugin's model, its window, its
// saved state, and the names of its parameters. All of it on the main thread, as CLAP asks of these calls.

/// A plugin instance's model, for the plugin's engine. setMuted(plugin, 1/0): the output silent or not.
@_cdecl("ison_model_new")
public func isonModelNew(_ engine: OpaquePointer, _ space: OpaquePointer, _ plugin: UnsafeMutableRawPointer?,
                         _ setMuted: (@convention(c) (UnsafeMutableRawPointer?, Int32) -> Void)?) -> UnsafeMutableRawPointer {
    let m = SynthModel(engine: engine, space: space)
    m.onMute = { on in setMuted?(plugin, on ? 1 : 0) }
    return Unmanaged.passRetained(m).toOpaque()
}

@_cdecl("ison_model_free")
public func isonModelFree(_ model: UnsafeMutableRawPointer) {
    let m = Unmanaged<SynthModel>.fromOpaque(model)
    m.takeUnretainedValue().shutdown()
    m.release()
}

private func modelOf(_ p: UnsafeMutableRawPointer) -> SynthModel { Unmanaged<SynthModel>.fromOpaque(p).takeUnretainedValue() }

/// The plugin's window: the app's whole face, the same size.
@_cdecl("ison_gui_new")
public func isonGuiNew(_ model: UnsafeMutableRawPointer) -> UnsafeMutableRawPointer {
    let m = modelOf(model)
    let view = NSHostingView(rootView: ContentView().environmentObject(m))
    view.frame.size = view.fittingSize
    return Unmanaged.passRetained(view as NSView).toOpaque()
}

@_cdecl("ison_gui_size")
public func isonGuiSize(_ view: UnsafeMutableRawPointer, _ w: UnsafeMutablePointer<UInt32>, _ h: UnsafeMutablePointer<UInt32>) {
    let v = Unmanaged<NSView>.fromOpaque(view).takeUnretainedValue()
    let s = v.fittingSize
    w.pointee = UInt32(s.width.rounded(.up))
    h.pointee = UInt32(s.height.rounded(.up))
}

@_cdecl("ison_gui_attach")
public func isonGuiAttach(_ view: UnsafeMutableRawPointer, _ parent: UnsafeMutableRawPointer) {
    let v = Unmanaged<NSView>.fromOpaque(view).takeUnretainedValue()
    let p = Unmanaged<NSView>.fromOpaque(parent).takeUnretainedValue()
    v.frame = NSRect(origin: .zero, size: v.fittingSize)
    p.addSubview(v)
}

@_cdecl("ison_gui_show")
public func isonGuiShow(_ view: UnsafeMutableRawPointer, _ show: Int32) {
    Unmanaged<NSView>.fromOpaque(view).takeUnretainedValue().isHidden = show == 0
}

@_cdecl("ison_gui_free")
public func isonGuiFree(_ view: UnsafeMutableRawPointer) {
    let v = Unmanaged<NSView>.fromOpaque(view)
    v.takeUnretainedValue().removeFromSuperview()
    v.release()
}

/// The sound as the host keeps it (JSON), in bytes the caller frees with free().
@_cdecl("ison_state_save")
public func isonStateSave(_ model: UnsafeMutableRawPointer, _ out: UnsafeMutablePointer<UnsafeMutableRawPointer?>) -> Int {
    let data = modelOf(model).stateData()
    guard let mem = malloc(max(1, data.count)) else { return 0 }
    data.copyBytes(to: mem.assumingMemoryBound(to: UInt8.self), count: data.count)
    out.pointee = mem
    return data.count
}

@_cdecl("ison_state_load")
public func isonStateLoad(_ model: UnsafeMutableRawPointer, _ bytes: UnsafeRawPointer, _ n: Int) -> Int32 {
    modelOf(model).setState(Data(bytes: bytes, count: n)) ? 1 : 0
}

/// A factory preset (core/drone_presets.c) chosen in the host (the AUv3's factory presets), at once.
@_cdecl("ison_preset_load")
public func isonPresetLoad(_ model: UnsafeMutableRawPointer, _ index: Int32) {
    let i = Int(index)
    guard i >= 0, i < Presets.all.count else { return }
    modelOf(model).load(Presets.all[i].make(), name: Presets.all[i].name, morph: false)
}

private func put(_ s: String, _ buf: UnsafeMutablePointer<CChar>, _ n: UInt32) {
    guard n > 0 else { return }
    let bytes = Array(s.utf8.prefix(Int(n) - 1))
    for (i, b) in bytes.enumerated() { buf[i] = CChar(bitPattern: b) }
    buf[bytes.count] = 0
}

@_cdecl("ison_param_name")
public func isonParamName(_ id: Int32, _ buf: UnsafeMutablePointer<CChar>, _ n: UInt32) {
    put(Names.param(Int(id)), buf, n)
}

@_cdecl("ison_param_text")
public func isonParamText(_ id: Int32, _ value: Double, _ buf: UnsafeMutablePointer<CChar>, _ n: UInt32) {
    let i = Int(id), v = Float(value)
    var lo: Float = 0, hi: Float = 1
    drone_param_range(id, &lo, &hi)
    let s: String
    if i == PID.key {
        s = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][max(0, min(11, Int(v.rounded())))]
    } else if drone_param_stepped(id) != 0 {
        s = "\(Int(v.rounded()))"
    } else if lo == 0 && hi == 1 {
        s = Names.pct(v) + " %"
    } else {
        s = String(format: abs(hi - lo) >= 20 ? "%.1f" : "%.2f", v)
    }
    put(s, buf, n)
}

extension SynthModel {
    struct State: Codable {
        var name: String
        var values: [Float]
        var mods: [Float]
        var voices: Int?
        var inputReverb: [Float]?
    }

    /// The sound as it is now: every value as the engine has it (the host's automation too), the LFO routes, the name.
    func stateData() -> Data {
        let v = (0..<PID.count).map { drone_get_param(dsp, Int32($0)) }
        let s = State(name: presetName, values: v, mods: mods, voices: voices, inputReverb: inputFx)
        return (try? JSONEncoder().encode(s)) ?? Data()
    }

    func setState(_ data: Data) -> Bool {
        guard let s = try? JSONDecoder().decode(State.self, from: data) else { return false }
        let p = UserPreset(name: s.name, values: s.values, mods: s.mods).patch
        let power = values[PID.power]
        load(p, name: s.name, morph: false)
        set(PID.power, s.values.count == PID.count ? s.values[PID.power] : power)
        if let n = s.voices, n >= 1, n <= Int(DRONE_MAX_LAYERS) { voices = n }
        if let p = s.inputReverb.flatMap(SP.fill) { for i in 0..<SP.count { setInputFx(i, p[i]) } }
        return true
    }
}
