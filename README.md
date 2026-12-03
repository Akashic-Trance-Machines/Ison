# 2 Voice Drone Synth

A two-voice drone synth based on page 3 of `Drone synth.pdf`. It runs as a macOS app, and as firmware for the M-VAVE FM-1 (`fm1/`). Both share the same DSP core (`core/`), so they have the same sound, the same parameters and the same presets.

- **Voice A ("continuous swarm")**: up to 30 band-limited wavetable oscillators (5 chord tones × 6 swarm layers). Then a 24 dB low-pass filter, drive, volume and chorus.
- **Voice B ("choir")**: the same oscillators. Each singer has its own vibrato and pitch drift. The voice runs through three "singers", each with a bank of 5 formant filters, and morphs between two vowels. A lows bypass, a low-pass filter, drive, volume and chorus follow.
- **Space**:
  - **STEREO**, per voice: each oscillator gets its own place in the stereo field. The layers fan out, the chord tones sit apart, and every singer drifts slowly.
  - **WIDTH**: mid/side width of the whole sound.
  - **SHIMMER**: the reverb feeds its own output back an octave up, so it rises in octaves as it rings.
- **Master**: an 8-line FDN reverb with shimmer, volume and a limiter.
- **Three LFOs** (sine, breath, shruti, random), each with its own routes to any knob. A matrix lists every route.
- **Changes move**: when a chord, octave, key, sequencer step or wave changes, each oscillator in turn hands its old note to a "ghost". The ghost fades out while the oscillator fades in with the new note, each at its own moment within the GLIDE time. There is no dip to silence. A preset change moves every setting to its new place over the glide time.
- **Breathing** (Choir B): each singer sings a phrase, lets go (the note sags a little), breathes in silently, and comes in again from just below the note.
  - Each singer starts at its own place in its cycle, and each phrase has its own length. A conductor lets only a share of the singers breathe at once, so the choir never caves in.
  - BREATHE (in Choir B) sets how deep. PHRASE, VARIETY, INHALE and AT ONCE are in the BREATHE tab next to the LFOs (on the FM-1, a page after LFO 3).
- **Singers per note**: the Mac app plays up to 24 oscillators per chord tone (Settings, *Voices per note*; 6 by default). The FM-1 plays 6.
- **Chord sequencer**: up to 8 steps, each a scale degree (I–VII) of the key and scale, pushed or pulled an octave. It runs at a BPM, a number of beats per step. Each voice either follows it or holds the key's root as a pedal.

| Path | What |
| --- | --- |
| `core/` | The shared DSP core. It is float-only and works without libm (`DRONE_NO_LIBM`). All its memory is one block (230 KB at 44.1 kHz). The factory presets are in `drone_presets.c`. |
| `macos/` | The SwiftUI app and the AVAudioEngine host. Its layout borrows Serum 2's: a top bar with tabs (VOICES, MATRIX, SEQUENCER), modules with a dark display over a lighter deck of knobs, and the LFOs always at the bottom. It has a dark theme (warm greys) and a light one (desert). |
| `fm1/` | The FM-1 firmware app, built on [fm1-base](https://github.com/charlesvestal/fm1-base). |
| `fm1-base/` | fm1-base, as a git submodule (MPL-2.0). |
| `tools/` | Offline render, spectrum and FM-1 smoke tests, and the icon generator. |

Clone with submodules:

```bash
git clone --recursive https://github.com/Akashic-Trance-Machines/Drone-Synth
```

## macOS

```bash
./build_app.sh
```

This produces `build/Drone Synth.app`. Only the Command Line Tools are needed.

To share the app, `./share_app.sh` packs it as `build/Drone-Synth-macOS.zip`. The app is one binary for Apple Silicon and Intel, and needs macOS 14 or newer. It comes with a short read-me in Dutch and English. The app is not signed with a Developer ID, so macOS blocks it the first time; **System Settings → Privacy & Security → Open Anyway** opens it.

- Drag a knob up or to the right to turn it.
  - Hold ⇧ for fine steps.
  - Double-click to reset it.
- To route an LFO:
  - drag an LFO's dot (on its tab, bottom left) onto a knob;
  - or ⌥-drag a knob, which sets the selected LFO's amount (or switch on **ASSIGN**);
  - or right-click a knob.
- The **MATRIX** tab lists every route with its source, amount, destination and live output.
- The **SEQUENCER** tab holds the chord steps, the patterns (I–IV–V–vi and more), the tempo and which voices follow.
- The sun and moon button switches theme. Space starts and stops the drone. ⌘, opens Settings.
- The preset menu keeps your own presets (**Save As…**, **Save**, **Delete**), in `~/Library/Application Support/Drone Synth/presets.json`. **Save in the FM-1** puts the sound as it is now in one of the FM-1's 8 user slots.

### The FM-1 link

Connect the FM-1 (running this firmware) to the Mac with a USB cable. The **FM-1** badge in the top bar turns teal when the link is up; a click switches the link off and on.

- Once linked, the FM-1 takes the app's sound (moving there over the glide time).
- From then on, every knob, LFO route and preset change in the app goes to the FM-1.
- The speaker button beside the badge (or Settings) silences the Mac while the FM-1 is linked, the default. The app's pictures keep moving.
- The FM-1's own KEY, SCALE and OCT turns (its keys, SEL, OCT−/OCT+, a MIDI note) come back to the app. POWER stays each one's own.
- The link is SysEx over USB MIDI: `F0 7D 44 53 cmd … F7` (`fm1/app.c`, section "link"; `macos/FM1Link.swift`). The simulator script `fm1/tests/link.txt` tests it.

## FM-1 firmware

![The FM-1 screens in the host simulator](fm1/docs/screens.png)

### Build

Run these from `fm1-base/`. The device build uses JieLi's toolchain, which runs in Docker on macOS (see fm1-base's README). Fetch it first. Every download is checked against fm1-base's `tools/toolchain.lock` and lands in `fm1-base/.toolchain`.

```bash
sh tools/setup_toolchain.sh --only jieli,ac79-sdk
python3 tools/build.py ../fm1 --host        # the host simulator: fm1/build/host/dronesynth_host
../fm1/build/host/dronesynth_host ../fm1/tests/screens.txt ../fm1/build/host   # every page, with checks and screenshots
python3 tools/build.py ../fm1               # the firmware package: fm1/build/dronesynth.fwsc
python3 tools/fm1_install.py ../fm1/build/dronesynth.fwsc
```

The last build used 151 of 581 KB of flash, 45 of 96 KB of `.data`/`.bss`, and 316 of 336 KB of the RAM pool. On the FM-1 each voice has 8 ghosts (`DRONE_GHOSTS`); on the Mac it has 16.

Sounds saved by an earlier version, on the FM-1 and in the macOS app, are moved into the current parameter layout when they load. New parameters get Init's values (`drone_migrate` in the core).

M-VAVE's own firmware can be put back the same way, with fm1-base's web installer or `fm1_install.py`.

### Panel

| Control | What it does |
| --- | --- |
| HOME | Key, scale, preset, and the notes both swarms play. Knobs: CHORD A, CHORD B, VOWEL MIX, REVERB. |
| EDIT | Voice A. Press again for voice B. SELECT steps through the pages: PITCH, OSC and FILTER; voice B also has VOWEL and VOICE (vowel on/off, lows, size, BREATHE). |
| ENV | Goes straight to voice B's VOWEL page. |
| LFO | LFO 1; press again for LFO 2 and LFO 3. Its knobs are shape, speed, depth and motion. To route the LFO shown, hold LFO and turn any knob: the knob turns how far that LFO moves it. SELECT opens BREATHE (phrase, variety, inhale, at once), then MATRIX: K1 is the route, K2 its LFO, K3 where it goes, K4 how much (0 removes it). The last row makes a new route. |
| SEQ | The chord sequencer. STEPS: K1 the step (or ALGORITHM), K2 its chord degree, K3 its octave, K4 the length. Press SEQ again for TIME: run, BPM, beats per step, and which voices follow. |
| REC | Starts and stops the sequencer. |
| FX | Chorus A, chorus B, reverb and decay. Press FX again, or turn SELECT, for SPACE: STEREO A, STEREO B, SHIMMER and WIDTH, with a map of where each oscillator sits. |
| SEL | Key, scale, A4 tuning and just intonation. |
| GLO | The global list: glide, motion, width, volume, voice size, breath, tuning, lows, the CPU guard's swarm layers, and the CPU load. |
| SAVE | Saves to one of 8 user slots (the Mac app can fill them too). SELECT or K1 picks the slot, K2 moves the cursor, K3 changes the letter. Press SAVE again to save. |
| PLAY | Turns the drone on and off. Once it has gone silent, the current sound is kept for the next power-on. |
| ARP | Turns the vowel filter on and off. |
| OCT− / OCT+ | Moves both voices an octave. |
| ALGORITHM | Changes the part's type: a voice's WAVE, the LFO shape, or the scale. On HOME it changes the key. |
| PRESETS | Browses the factory and user presets. The preset loads when the knob rests. |
| Keys | Set the key of the drone. Lit keys are the chord's notes; dim keys are the scale. |
| MASTER | Volume. |

The screen follows Shrub's layout: the section's name and an output meter at the top, then a row of pills, then a picture of what is being edited, then four knobs that KNOB 1–4 turn. A knob the LFO moves has a violet ring and a dot that moves with it.

### Notes

- The FM-1 runs at 44,117.647 Hz in blocks of 256 frames.
- The engine borrows 236 KB of fm1-base's RAM pool.
- Bluetooth is off, so its RAM goes to the engine.
- A CPU guard lowers the number of swarm layers when the audio load passes 88%, and raises it again when there is room. The ceiling is set in GLO.
- Writing flash mutes the audio for a moment, so the FM-1 never saves while the drone plays. It saves only on SAVE, or after PLAY has silenced the drone.

## The Monks in a Cave recipe

This preset follows the recipe from the Vowel Blender video:

1. A low fundamental on the Vox wave.
2. A slow random LFO on the vowel MIX.
3. A lot of reverb.
4. The lows put back after the vowel filter.

Raise the vowel **RES** to make the overtones come through.

## Tests

```bash
clang -O2 -Icore/include tools/render_test.c core/dronedsp.c core/drone_presets.c -o /tmp/render_test && /tmp/render_test
clang -O2 -Icore/include tools/transition_test.c core/dronedsp.c core/drone_presets.c -o /tmp/transition_test && /tmp/transition_test
clang -O2 -Icore/include tools/space_test.c core/dronedsp.c core/drone_presets.c -o /tmp/space_test && /tmp/space_test
clang -O2 -Icore/include tools/spectrum_test.c core/dronedsp.c core/drone_presets.c -o /tmp/spectrum_test && /tmp/spectrum_test
clang -O1 -fsanitize=address,undefined -std=c99 -DDRONE_NO_LIBM -DDRONE_NO_MALLOC -Ifm1-base/include -Ifm1 -Icore/include \
  tools/fm1_smoke.c core/dronedsp.c core/drone_presets.c -o /tmp/fm1_smoke && /tmp/fm1_smoke
```
