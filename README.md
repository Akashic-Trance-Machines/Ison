# Ison

**A drone choir**: a two-voice drone synth to sing or play over. It runs as a macOS app, as Audio Unit (v2 and v3), VST3 and CLAP plugins, and as firmware for the M-VAVE FM-1 (`fm1/`). All of them share one DSP core (`core/`), so they have the same sound, the same parameters and the same presets.

**Site, manual and the FM-1 version in the browser: <https://akashic-trance-machines.github.io/Ison/>**

The *ison* is the note the choir holds under Byzantine chant. Ison started from a page of drone synth design notes and the "recreating monks" sound of ubdsp's Vowel Blender.

- **Voice A ("continuous swarm")**: up to 30 band-limited wavetable oscillators (5 chord tones × 6 swarm layers). Then a 24 dB low-pass filter, drive, volume and chorus.
- **Voice B ("choir")**: the same oscillators. Each singer has its own vibrato and pitch drift. The voice runs through three "singers", each with a bank of 5 formant filters, and morphs between two vowels. A lows bypass, a low-pass filter, drive, volume and chorus follow.
- **Space**:
  - **STEREO**, per voice: each oscillator gets its own place in the stereo field. The layers fan out, the chord tones sit apart, and every singer drifts slowly.
  - **WIDTH**: mid/side width of the whole sound.
  - **SHIMMER**: on every pass round the reverb a share of the tail goes an octave up (the split keeps its energy), so it climbs as it rings, up to two octaves: a high cut before the shifter stops it there.
- **Master**: an 8-line FDN reverb with shimmer, volume and a limiter.
- **Three LFOs** (sine, breath, shruti, drift, random), each with its own routes to any knob. A matrix lists every route.
- **Changes move**: when a chord, octave, key, sequencer step or wave changes, each oscillator in turn hands its old note to a "ghost". The ghost fades out while the oscillator fades in with the new note, each at its own moment within the GLIDE time. There is no dip to silence. A preset change moves every setting to its new place over the glide time.
- **Breathing** (Choir B): each singer sings a phrase, lets go (the note sags a little), breathes in silently, and comes in again from just below the note.
  - Each singer starts at its own place in its cycle, and each phrase has its own length. A conductor lets only a share of the singers breathe at once, so the choir never caves in.
  - BREATHE (in Choir B) sets how deep. PHRASE, VARIETY, INHALE and AT ONCE are in the BREATHE tab next to the LFOs (on the FM-1, a page after LFO 3).
- **Singers per note**: the Mac app plays up to 24 oscillators per chord tone (Settings, *Voices per note*; 6 by default). The FM-1 plays 6.
- **Chord sequencer**: up to 8 steps, each a scale degree (I–VII) of the key and scale, pushed or pulled an octave. It runs at a BPM, a number of beats per step. Each voice either follows it or holds the key's root.

| Path | What |
| --- | --- |
| `core/` | The shared DSP core. It is float-only and works without libm (`DRONE_NO_LIBM`). All its memory is one block (230 KB at 44.1 kHz). The factory presets are in `drone_presets.c`. |
| `app/` | The macOS app's entry point. |
| `plugin/` | The CLAP plugin (`plugin/clap/ison_clap.c`), the VST3 / AUv2 wrappers around it (`plugin/wrap`, clap-wrapper) and the Audio Unit v3 (`plugin/auv3`, an app extension inside Ison.app). |
| `site-src/` | The documentation site's own pages (`tools/make_docs.sh` puts the site together). |
| `macos/` | IsonKit: the SwiftUI face and model the app and the plugins share, the AVAudioEngine host, the FM-1 link and installer. Its layout borrows Serum 2's: a top bar with tabs (VOICES, MATRIX, SEQUENCER), modules with a dark display over a lighter deck of knobs, and the LFOs always at the bottom. It has a dark theme (warm greys) and a light one (desert). |
| `fm1/` | The FM-1 firmware app, built on [fm1-base](https://github.com/charlesvestal/fm1-base). |
| `fm1-base/` | fm1-base, as a git submodule (MPL-2.0). |
| `tools/` | Offline render, spectrum and FM-1 smoke tests, and the icon generator. |

Clone with submodules:

```bash
git clone --recursive https://github.com/Akashic-Trance-Machines/Ison
```

## macOS

```bash
./build_app.sh
```

This produces `build/Ison.app`. Only the Command Line Tools are needed. When `fm1/build/ison-X.Y.fwsc` exists (a release build of the firmware), the app carries it, and **Settings → Install Ison X.Y on the FM-1** installs it on a connected FM-1. The installer is fm1-base's own (its web installer's scripts, run in JavaScriptCore: `macos/FM1Flasher.swift`); `Ison --probe-fm1` only asks the FM-1 who it is.

To share the app, `./share_app.sh` packs it as `build/Ison-macOS.zip`. The app is one binary for Apple Silicon and Intel, and needs macOS 14 or newer. It comes with a short read-me in Dutch and English. The app is not signed with a Developer ID, so macOS blocks it the first time; **System Settings → Privacy & Security → Open Anyway** opens it.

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
- The preset menu keeps your own presets (**Save As…**, **Save**, **Delete**), in `~/Library/Application Support/Ison/presets.json`. **Save in the FM-1** puts the sound as it is now in one of the FM-1's 8 user slots.

### The FM-1 link

Connect the FM-1 (running this firmware) to the Mac with a USB cable. The **FM-1** badge in the top bar turns teal when the link is up; a click switches the link off and on.

- Once linked, the FM-1 takes the app's sound (moving there over the glide time).
- From then on, every knob, LFO route and preset change in the app goes to the FM-1.
- The speaker button beside the badge (or Settings) silences the Mac while the FM-1 is linked, the default. The app's pictures keep moving.
- The FM-1's own KEY, SCALE and OCT turns (its keys, SEL, OCT−/OCT+, a MIDI note) come back to the app. POWER stays each one's own.
- The link is SysEx over USB MIDI: `F0 7D 44 53 cmd … F7` (`fm1/app.c`, section "link"; `macos/FM1Link.swift`). The simulator script `fm1/tests/link.txt` tests it.

## Input and its reverb

A flute, a voice or any instrument into Ison, over the drone, through a reverb of its own (`core/space.c`, `core/include/ison_space.h`): ten models (room, hall, church, plate, shimmer, shimmer 5th, ethereal, bloom, swell, reverse), TIME, PRE-DELAY, COLOR, MOD, MIX, one knob of the model's own, HOLD and on / off. An eight-line feedback delay network with diffusers; for the shimmers, pitch shifters (random grains, Hermite reads) on the input (OCTAVE, UP + DOWN, Shimmer 5th's fifth) or on every line of the loop with a high cut before them (RISE); an envelope for the swell and a reversed buffer for reverse. The INPUT tab in the Mac app and the plugins (a side-chain input there), the Input · Reverb page in the browser; not on the FM-1, which has no audio input. `tools/input_reverb_test.c` checks each model's tail length, that nothing runs away, the swell, each shimmer mode's pitches, and the levels.

## Plugins

```bash
./plugin/build_plugins.sh            # build/plugins: Ison.clap, Ison.vst3, Ison.component
./plugin/build_plugins.sh --install  # and into ~/Library/Audio/Plug-Ins
```

The first run fetches the CLAP SDK, clap-wrapper, the VST3 SDK and Apple's AudioUnitSDK into `plugin/deps` (the versions clap-wrapper is made for). It needs CMake and Ninja. The CLAP is the engine with a C plugin layer around it (`plugin/clap/ison_clap.c`) and the app's whole face (`macos/PluginBridge.swift`); the VST3 and the Audio Unit carry the CLAP inside them. `auval -v aumu Ison AkTM` passes, and so does Steinberg's validator (47 tests).

- Every engine parameter is automatable; the knobs follow the host.
- A MIDI note sets the key.
- The state holds the values, the LFO routes, the preset's name, the singers per note and the input reverb.
- The side-chain input ("Input (flute, voice)") goes through the input reverb and is added to the drone.

### Audio Unit v3

```bash
./build_app.sh                       # build/Ison.app, with the AUv3 inside: Contents/PlugIns/IsonAU.appex
pluginkit -a build/Ison.app/Contents/PlugIns/IsonAU.appex   # or open Ison.app once
```

The AUv3 is an app extension in Ison.app, so it comes with the app: open the app once and macOS registers it (hosts list it as *Ison (AUv3)*). It is `aumu Isn3 AkTM`, apart from the AUv2's `aumu Ison AkTM`, so both can be installed. clap-wrapper makes AUv3s only with Xcode's CMake generator, so this one is native: an `AUAudioUnit` in Objective-C (`plugin/auv3`) around the same engine and input reverb, rendering as the CLAP does, with the same face and state (`macos/PluginBridge.swift`). SwiftPM builds it with the Command Line Tools (the `IsonAU` target); `build_app.sh` puts it in the app.

- The same parameters, note-to-key, side-chain input and mute (the FM-1 playing) as the other plugins.
- `fullState` carries the other plugins' state (JSON), so a host's projects and its own user presets keep the whole sound. The factory presets are the app's.
- It runs in the app sandbox, which macOS asks of an Audio Unit extension before it registers one, and is signed ad hoc like the app. Hosts run it in a process of its own.
- `pluginkit -m -v | grep -i ison` lists it, `auval -v aumu Isn3 AkTM` passes, and it loads in GarageBand (10.4.15) with its whole window. After a rebuild, register it again (`pluginkit -a`, or open the app).

## Documentation site

```bash
(cd fm1-base && python3 tools/build.py ../fm1 --release 1.0 && python3 tools/build.py ../fm1 --web)
./tools/make_docs.sh                 # site/: GitHub Pages
```

## FM-1 firmware

![The FM-1 screens in the host simulator](fm1/docs/screens.png)

### Build

Run these from `fm1-base/`. The device build uses JieLi's toolchain, which runs in Docker on macOS (see fm1-base's README). Fetch it first. Every download is checked against fm1-base's `tools/toolchain.lock` and lands in `fm1-base/.toolchain`.

```bash
sh tools/setup_toolchain.sh --only jieli,ac79-sdk
python3 tools/build.py ../fm1 --host        # the host simulator: fm1/build/host/ison_host
../fm1/build/host/ison_host ../fm1/tests/screens.txt ../fm1/build/host   # every page, with checks and screenshots
python3 tools/build.py ../fm1 --release 1.2 # the firmware package: fm1/build/ison-1.2.fwsc
python3 tools/fm1_install.py ../fm1/build/ison-1.2.fwsc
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
| LFO | The LFO section's five tabs: LFO 1, LFO 2, LFO 3, BREATHE (phrase, variety, inhale, at once) and MATRIX. Press LFO again, or turn SELECT, to go along them. An LFO's knobs are shape, speed, depth and motion. To route the LFO shown, hold LFO and turn any knob: the knob turns how far that LFO moves it. In MATRIX, K1 is the route, K2 its LFO, K3 where it goes, K4 how much (0 removes it); the last row makes a new route. |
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
clang -O2 -Icore/include tools/input_reverb_test.c core/space.c -o /tmp/input_reverb_test && /tmp/input_reverb_test
clang -O1 -fsanitize=address,undefined -std=c99 -DDRONE_NO_LIBM -DDRONE_NO_MALLOC -Ifm1-base/include -Ifm1 -Icore/include \
  tools/fm1_smoke.c core/dronedsp.c core/drone_presets.c -o /tmp/fm1_smoke && /tmp/fm1_smoke
```

## Credits

Created by **Toon Nelissen**: the idea and the design. Coded by [Claude Code](https://claude.com/product/claude-code), Anthropic's coding agent, from Toon's design and directions. The code Ison is built with, the published formulas and tables in its engine, and the ideas it learned from are listed in the manual: [credits and sources](https://akashic-trance-machines.github.io/Ison/manual/#credits).

## Licence

Ison is free and open source under the Mozilla Public License 2.0 (`LICENSE`). fm1-base and felucca-bsp are MPL-2.0 too; the CLAP SDK, clap-wrapper and the VST3 SDK are MIT, Apple's AudioUnitSDK is Apache-2.0. M-VAVE and FM-1 are trademarks of their owners; Ison is not made or endorsed by M-VAVE.
