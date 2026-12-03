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
