import AVFoundation
import CoreAudio
import DroneDSP

/// Runs the C engine inside an AVAudioSourceNode and follows output-device changes. With the input on, a second
/// engine takes an input device (a flute's microphone, an interface) and hands its audio over a lock-free ring to the
/// output, where the input reverb (core/space.c) adds it, with its reverb, to the drone.
final class AudioHost {
    private let engine = AVAudioEngine()
    private var source: AVAudioSourceNode?
    private let dsp: OpaquePointer
    private let space: OpaquePointer
    private let ring: OpaquePointer
    private var observer: NSObjectProtocol?
    private var inputObserver: NSObjectProtocol?
    private var inputEngine: AVAudioEngine?
    /// [0] the drone's level to reach (1, or 0 muted), [1] its level now, [2] the input on (1/0)
    private let flags = UnsafeMutablePointer<Float>.allocate(capacity: 3)
    private let inBuf = UnsafeMutablePointer<Float>.allocate(capacity: 2 * 8192)
    private(set) var sampleRate: Double = 48000

    /// The Mac's drone silent (the engine runs on, so the pictures keep moving). The input and its reverb still play.
    var muted = false {
        didSet { flags[0] = muted ? 0 : 1 }
    }

    init(dsp: OpaquePointer, space: OpaquePointer) throws {
        self.dsp = dsp
        self.space = space
        guard let r = space_ring_create(16384) else {
            throw NSError(domain: "Ison", code: 2, userInfo: [NSLocalizedDescriptionKey: "No memory for the input"])
        }
        ring = r
        flags[0] = 1
        flags[1] = 1
        flags[2] = 0
        inBuf.initialize(repeating: 0, count: 2 * 8192)
        try build()
        observer = NotificationCenter.default.addObserver(
            forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main
        ) { [weak self] _ in
            try? self?.rebuild()
        }
    }

    deinit {
        if let observer { NotificationCenter.default.removeObserver(observer) }
        stopInput()
        engine.stop()
    }

    private func build() throws {
        let hw = engine.outputNode.outputFormat(forBus: 0)
        let sr = hw.sampleRate > 0 ? hw.sampleRate : 48000
        sampleRate = sr
        // Safe: the engine is not rendering yet.
        drone_set_sample_rate(dsp, Float(sr))
        space_set_rate(space, Float(sr))

        guard let format = AVAudioFormat(standardFormatWithSampleRate: sr, channels: 2) else {
            throw NSError(domain: "Ison", code: 1,
                          userInfo: [NSLocalizedDescriptionKey: "No stereo format at \(sr) Hz"])
        }
        let dsp = self.dsp, space = self.space, ring = self.ring, flags = self.flags, inBuf = self.inBuf
        let step = Float(1 / (0.06 * sr))
        let node = AVAudioSourceNode(format: format) { _, _, frames, abl in
            let list = UnsafeMutableAudioBufferListPointer(abl)
            guard let l = list[0].mData?.assumingMemoryBound(to: Float.self) else { return noErr }
            let r = list.count > 1 ? (list[1].mData?.assumingMemoryBound(to: Float.self) ?? l) : l
            drone_render(dsp, l, r, Int32(frames))
            let want = flags[0]
            var g = flags[1]
            if g != want || g < 1 {
                for i in 0..<Int(frames) {
                    g = g < want ? min(want, g + step) : max(want, g - step)
                    l[i] *= g
                    if r != l { r[i] *= g }
                }
                flags[1] = g
            }
            // the input through its reverb, added (silence while it is off: the tail rings out)
            let n = min(Int(frames), 8192)
            let il = inBuf, ir = inBuf + 8192
            if flags[2] > 0.5 {
                _ = space_ring_read(ring, il, ir, Int32(n), Int32(n * 2 + 512))
            } else {
                il.update(repeating: 0, count: n)
                ir.update(repeating: 0, count: n)
            }
            space_process(space, il, ir, l, r, Int32(n))
            return noErr
        }
        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        source = node
        engine.prepare()
        try engine.start()
    }

    private func rebuild() throws {
        engine.stop()
        if let source { engine.detach(source) }
        source = nil
        try build()
    }

    // MARK: the input

    /// Starts taking the input: a device (nil: the Mac's default input), its channel 0 or 1, or both (2).
    /// Returns a problem to show, or nil.
    func startInput(device: AudioDeviceID?, channel: Int) -> String? {
        stopInput()
        let e = AVAudioEngine()
        let input = e.inputNode
        if let device, let unit = input.audioUnit {
            var dev = device
            let st = AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0,
                                          &dev, UInt32(MemoryLayout<AudioDeviceID>.size))
            if st != noErr { return "That input could not be opened (\(st))" }
        }
        let fmt = input.outputFormat(forBus: 0)
        guard fmt.channelCount > 0, fmt.sampleRate > 0 else { return "No input: is a microphone connected, and allowed?" }
        var note: String?
        if abs(fmt.sampleRate - sampleRate) > 1 {
            note = "The input runs at \(Int(fmt.sampleRate)) Hz, the output at \(Int(sampleRate)) Hz: set both to the same rate (Audio MIDI Setup)"
        }
        let ring = self.ring
        let ch = min(channel, Int(fmt.channelCount) - 1)
        let both = channel == 2 && fmt.channelCount > 1
        let sink = AVAudioSinkNode { _, frames, abl in
            let list = UnsafeMutableAudioBufferListPointer(UnsafeMutablePointer(mutating: abl))
            guard list.count > 0, let a = list[0].mData?.assumingMemoryBound(to: Float.self) else { return noErr }
            let b = list.count > 1 ? (list[1].mData?.assumingMemoryBound(to: Float.self) ?? a) : a
            if both {
                space_ring_write(ring, a, b, Int32(frames))
            } else {
                space_ring_write(ring, ch == 1 ? b : a, nil, Int32(frames))
            }
            return noErr
        }
        e.attach(sink)
        e.connect(input, to: sink, format: fmt)
        e.mainMixerNode.outputVolume = 0
        do {
            e.prepare()
            try e.start()
        } catch {
            return "The input did not start: \(error.localizedDescription)"
        }
        inputEngine = e
        flags[2] = 1
        inputObserver = NotificationCenter.default.addObserver(
            forName: .AVAudioEngineConfigurationChange, object: e, queue: .main
        ) { [weak self] _ in
            _ = self?.startInput(device: device, channel: channel)
        }
        return note
    }

    /// The input's way to the output: its gaps (dropouts), its jumps, and the input device's largest block.
    func inputStats() -> (dropouts: Int, skips: Int, block: Int) {
        var d: UInt32 = 0, s: UInt32 = 0, c: UInt32 = 0
        space_ring_stats(ring, &d, &s, &c)
        return (Int(d), Int(s), Int(c))
    }

    func stopInput() {
        flags[2] = 0
        if let inputObserver { NotificationCenter.default.removeObserver(inputObserver) }
        inputObserver = nil
        inputEngine?.stop()
        inputEngine = nil
    }
}

/// The Mac's audio input devices (CoreAudio).
enum InputDevices {
    struct Device: Hashable {
        let id: AudioDeviceID
        let uid: String
        let name: String
        let channels: Int
    }

    private static func string(_ obj: AudioObjectID, _ sel: AudioObjectPropertySelector) -> String {
        var addr = AudioObjectPropertyAddress(mSelector: sel, mScope: kAudioObjectPropertyScopeGlobal,
                                              mElement: kAudioObjectPropertyElementMain)
        var v: Unmanaged<CFString>?
        var size = UInt32(MemoryLayout<Unmanaged<CFString>?>.size)
        guard AudioObjectGetPropertyData(obj, &addr, 0, nil, &size, &v) == noErr, let v else { return "" }
        return v.takeRetainedValue() as String
    }

    static func all() -> [Device] {
        var addr = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDevices, mScope: kAudioObjectPropertyScopeGlobal,
                                              mElement: kAudioObjectPropertyElementMain)
        var size: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(AudioObjectID(kAudioObjectSystemObject), &addr, 0, nil, &size) == noErr else { return [] }
        var ids = [AudioDeviceID](repeating: 0, count: Int(size) / MemoryLayout<AudioDeviceID>.size)
        guard AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &addr, 0, nil, &size, &ids) == noErr else { return [] }
        return ids.compactMap { id in
            let n = inputChannels(id)
            guard n > 0 else { return nil }
            return Device(id: id, uid: string(id, kAudioDevicePropertyDeviceUID), name: string(id, kAudioObjectPropertyName), channels: n)
        }
    }

    static func inputChannels(_ id: AudioDeviceID) -> Int {
        var addr = AudioObjectPropertyAddress(mSelector: kAudioDevicePropertyStreamConfiguration,
                                              mScope: kAudioDevicePropertyScopeInput, mElement: kAudioObjectPropertyElementMain)
        var size: UInt32 = 0
        guard AudioObjectGetPropertyDataSize(id, &addr, 0, nil, &size) == noErr, size > 0 else { return 0 }
        let raw = UnsafeMutableRawPointer.allocate(byteCount: Int(size), alignment: 16)
        defer { raw.deallocate() }
        guard AudioObjectGetPropertyData(id, &addr, 0, nil, &size, raw) == noErr else { return 0 }
        let list = UnsafeMutableAudioBufferListPointer(raw.assumingMemoryBound(to: AudioBufferList.self))
        return list.reduce(0) { $0 + Int($1.mNumberChannels) }
    }

    static var defaultInput: AudioDeviceID {
        var addr = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultInputDevice,
                                              mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        var id = AudioDeviceID(0)
        var size = UInt32(MemoryLayout<AudioDeviceID>.size)
        _ = AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &addr, 0, nil, &size, &id)
        return id
    }
}
