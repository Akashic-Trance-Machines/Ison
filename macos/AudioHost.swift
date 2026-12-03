import AVFoundation
import DroneDSP

/// Runs the C engine inside an AVAudioSourceNode and follows output-device changes.
final class AudioHost {
    private let engine = AVAudioEngine()
    private var source: AVAudioSourceNode?
    private let dsp: OpaquePointer
    private var observer: NSObjectProtocol?
    /// The level the output moves to (1 or 0): read by the audio thread, which fades to it over ~60 ms.
    private let target = UnsafeMutablePointer<Float>.allocate(capacity: 2)

    /// The Mac silent (the engine runs on, so the pictures keep moving).
    var muted = false {
        didSet { target[0] = muted ? 0 : 1 }
    }

    init(dsp: OpaquePointer) throws {
        self.dsp = dsp
        target[0] = 1 // the level to reach
        target[1] = 1 // the level now
        try build()
        observer = NotificationCenter.default.addObserver(
            forName: .AVAudioEngineConfigurationChange, object: engine, queue: .main
        ) { [weak self] _ in
            try? self?.rebuild()
        }
    }

    deinit {
        if let observer { NotificationCenter.default.removeObserver(observer) }
        engine.stop()
    }

    private func build() throws {
        let hw = engine.outputNode.outputFormat(forBus: 0)
        let sr = hw.sampleRate > 0 ? hw.sampleRate : 48000
        // Safe: the engine is not rendering yet.
        drone_set_sample_rate(dsp, Float(sr))

        guard let format = AVAudioFormat(standardFormatWithSampleRate: sr, channels: 2) else {
            throw NSError(domain: "DroneSynth", code: 1,
                          userInfo: [NSLocalizedDescriptionKey: "No stereo format at \(sr) Hz"])
        }
        let dsp = self.dsp, level = self.target
        let step = Float(1 / (0.06 * sr))
        let node = AVAudioSourceNode(format: format) { _, _, frames, abl in
            let list = UnsafeMutableAudioBufferListPointer(abl)
            guard let l = list[0].mData?.assumingMemoryBound(to: Float.self) else { return noErr }
            let r = list.count > 1 ? (list[1].mData?.assumingMemoryBound(to: Float.self) ?? l) : l
            drone_render(dsp, l, r, Int32(frames))
            let want = level[0]
            var g = level[1]
            if g != want || g < 1 {
                for i in 0..<Int(frames) {
                    g = g < want ? min(want, g + step) : max(want, g - step)
                    l[i] *= g
                    if r != l { r[i] *= g }
                }
                level[1] = g
            }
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
}
