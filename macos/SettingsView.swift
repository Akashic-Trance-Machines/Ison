import AppKit
import DroneDSP
import SwiftUI

struct SettingsView: View {
    @EnvironmentObject var m: SynthModel
    @Environment(\.dismiss) private var dismiss

    private func row(_ title: String, _ id: Int, _ value: String, hint: String? = nil) -> some View {
        let (lo, hi) = m.range(id)
        return VStack(alignment: .leading, spacing: 2) {
            HStack {
                Text(title).font(.system(size: 12, weight: .semibold))
                Spacer()
                Text(value).font(.system(size: 11, design: .monospaced)).foregroundColor(.secondary)
            }
            Slider(value: m.binding(id), in: Double(lo)...Double(hi))
            if let hint {
                Text(hint).font(.system(size: 10)).foregroundColor(.secondary)
            }
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Settings").font(.system(size: 18, weight: .bold))

            HStack(alignment: .top, spacing: 28) {
                VStack(alignment: .leading, spacing: 14) {
                    Text("TUNING").font(.system(size: 10, weight: .heavy)).foregroundColor(.secondary)
                    row("Reference A4", PID.tuneRef, String(format: "%.1f Hz", m.values[PID.tuneRef]))
                    Toggle("Just intonation", isOn: m.boolBinding(PID.just))
                        .font(.system(size: 12, weight: .semibold))
                    row("Chord glide", PID.glide, String(format: "%.1f s", m.values[PID.glide]),
                        hint: "How slowly notes cross-fade when key, scale, chord or octave change.")

                    Text("SPACE").font(.system(size: 10, weight: .heavy)).foregroundColor(.secondary)
                        .padding(.top, 6)
                    row("Reverb decay", PID.revDecay,
                        String(format: "%.0f s", 2 * pow(20, m.values[PID.revDecay])))
                    row("Width", PID.width, Names.pct(m.values[PID.width]),
                        hint: "Mid/side width of the whole sound: 0 mono, 70 as the voices' STEREO places them, 100 wider.")
                }
                .frame(width: 260)

                VStack(alignment: .leading, spacing: 14) {
                    Text("VOICE B · VOWEL").font(.system(size: 10, weight: .heavy)).foregroundColor(.secondary)
                    row("Lows bypass", VB.lows, Names.lowsHz(m.values[VB.lows]),
                        hint: "Everything below this frequency skips the vowel filter, so the fundamental stays big.")
                    row("Air", PID.breath, Names.pct(m.values[PID.breath]),
                        hint: "Adds a whisper of noise shaped by the vowel.")

                    Text("SINGERS").font(.system(size: 10, weight: .heavy)).foregroundColor(.secondary)
                        .padding(.top, 6)
                    VStack(alignment: .leading, spacing: 2) {
                        HStack {
                            Text("Voices per note").font(.system(size: 12, weight: .semibold))
                            Spacer()
                            Text("\(m.voices)").font(.system(size: 11, design: .monospaced)).foregroundColor(.secondary)
                        }
                        Slider(value: Binding(get: { Double(m.voices) }, set: { m.voices = Int($0.rounded()) }),
                               in: 1...Double(DRONE_MAX_LAYERS), step: 1)
                        Text("How many oscillators SWARM and CHOIR fade in on each note, up to \(Int(DRONE_MAX_LAYERS)). The FM-1 plays 6.")
                            .font(.system(size: 10)).foregroundColor(.secondary)
                            .fixedSize(horizontal: false, vertical: true)
                    }

                    Text("FM-1").font(.system(size: 10, weight: .heavy)).foregroundColor(.secondary)
                        .padding(.top, 6)
                    Toggle("Link to the FM-1 over USB", isOn: Binding(get: { m.link.enabled }, set: { m.link.enabled = $0 }))
                        .font(.system(size: 12, weight: .semibold))
                    Toggle("Mac silent while the FM-1 is linked", isOn: $m.muteWhenLinked)
                        .font(.system(size: 12, weight: .semibold))
                    if !m.isPlugin { FlashPanel() }

                    Text("LFO").font(.system(size: 10, weight: .heavy)).foregroundColor(.secondary)
                        .padding(.top, 6)
                    Button("Clear all LFO routings") { m.clearMods() }
                }
                .frame(width: 260)
            }

            Divider()
            Text("Drag a knob up or right to turn it, hold ⇧ for fine steps, double-click to reset. "
                + "Hold ⌥ while dragging (or switch on ASSIGN) to set how far the LFO moves that knob: "
                + "the violet ring shows the range.")
                .font(.system(size: 11))
                .foregroundColor(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            HStack {
                Spacer()
                Button("Done") { dismiss() }.keyboardShortcut(.defaultAction)
            }
        }
        .padding(24)
        .frame(width: 600)
    }
}

/// The firmware onto a connected FM-1: the Ison firmware that came with the app, or a package picked from disk.
struct FlashPanel: View {
    @EnvironmentObject var m: SynthModel
    @StateObject private var st = FlashAsk()

    private func pick() {
        let p = NSOpenPanel()
        p.allowedContentTypes = [.init(filenameExtension: "fwsc") ?? .data]
        p.message = "An FM-1 firmware package (.fwsc)"
        if p.runModal() == .OK, let url = p.url { st.url = url }
    }

    var body: some View {
        let f = m.flasher, running = f.phase == .running
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 8) {
                if let b = FM1Flasher.bundled {
                    Button("Install Ison \(b.version) on the FM-1") { st.url = b.url }.disabled(running)
                }
                Button("Other package…") { pick() }.disabled(running || !FM1Flasher.available)
            }
            switch f.phase {
            case .idle:
                Text(FM1Flasher.available ? "Connect the FM-1 with a USB cable. Back to another firmware: its own installer, or Other package."
                     : "This build of the app has no installer in it.")
                    .font(.system(size: 10)).foregroundColor(.secondary)
            case .running:
                ProgressView(value: f.progress)
                Text(f.status + "  Do not unplug the FM-1.").font(.system(size: 10)).foregroundColor(.secondary)
            case .done(let id):
                Text("Installed: the FM-1 runs \(id)").font(.system(size: 10, weight: .semibold)).foregroundColor(.green)
            case .failed(let why):
                Text(why).font(.system(size: 10, weight: .semibold)).foregroundColor(.red)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .padding(.top, 4)
        .alert("Install on the FM-1?", isPresented: Binding(get: { st.url != nil }, set: { if !$0 { st.url = nil } })) {
            Button("Install") { if let u = st.url { m.flasher.install(u) }; st.url = nil }.keyboardShortcut(.defaultAction)
            Button("Cancel", role: .cancel) { st.url = nil }
        } message: {
            Text("\(st.url?.lastPathComponent ?? "") goes onto the connected FM-1. It takes about a minute; keep the cable in until it is done.")
        }
    }
}

/// The package FlashPanel asks about.
final class FlashAsk: ObservableObject {
    @Published var url: URL?
}
