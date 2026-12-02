import AVFoundation
import DroneDSP

/// Runs the C engine inside an AVAudioSourceNode and follows output-device changes.
final class AudioHost {
    private let engine = AVAudioEngine()
    private var source: AVAudioSourceNode?
    private let dsp: OpaquePointer
    private var observer: NSObjectProtocol?

    init(dsp: OpaquePointer) throws {
        self.dsp = dsp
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
        let dsp = self.dsp
        let node = AVAudioSourceNode(format: format) { _, _, frames, abl in
            let list = UnsafeMutableAudioBufferListPointer(abl)
            guard let l = list[0].mData?.assumingMemoryBound(to: Float.self) else { return noErr }
            let r = list.count > 1 ? (list[1].mData?.assumingMemoryBound(to: Float.self) ?? l) : l
            drone_render(dsp, l, r, Int32(frames))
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
