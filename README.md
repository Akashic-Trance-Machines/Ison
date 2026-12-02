# 2 Voice Drone Synth

macOS app based on page 3 of `Drone synth.pdf`.

## Build

```bash
./build_app.sh
```

This produces `build/Drone Synth.app`. Only the Command Line Tools are needed (no Xcode).

## Controls

- Drag a knob up or to the right to turn it. Hold ⇧ for fine steps. Double-click to reset it.
- Hold ⌥ while dragging, or switch on **ASSIGN**, to set how far the LFO moves that knob. The violet ring shows the range.
- Space starts and stops the drone. ⌘, opens Settings.

## Signal chain

- **Voice A ("continuous swarm")**: 6 swarm layers per chord tone, made of band-limited wavetable oscillators. Then a 24 dB low-pass, drive, volume and chorus.
- **Voice B ("choir")**: the same oscillators, but each singer has its own vibrato and pitch drift. Three "singers" (left, centre, right) each go through a bank of 5 parallel formant filters. Vowel 1 morphs into vowel 2. Then LPF, drive, volume and chorus.
- **Lows bypass** (in Settings): everything below the crossover frequency skips the vowel filter.
- **Master**: both voices go into a long FDN reverb, then volume and a limiter.

The **Monks in a Cave** preset follows the recipe from the Vowel Blender video:
1. Low fundamental on the Vox wave.
2. A slow random LFO on the vowel MIX.
3. A lot of reverb.
4. The lows put back after the vowel filter.

Raise the vowel **RES** to make the overtones (throat singing) come through.

## Code

- `Sources/DroneDSP/dronedsp.c`: all the DSP, in C, real-time safe.
- `Sources/DroneSynth/`: the SwiftUI interface and AVAudioEngine host.
- `Tools/render_test.c`: an offline render and stress test that writes WAV files.
- `Tools/spectrum_test.c`: checks the chorus and reverb for high-frequency artifacts, measured after 5 s, about 7 min and 25 min of running.
