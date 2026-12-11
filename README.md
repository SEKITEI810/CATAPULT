# CATAPULT

[![Powered by Ferritron](https://img.shields.io/badge/Powered_by-Ferritron-2ea44f)](https://github.com/Ztraqto/Ferritron)

A one-knob build-up effect. Turn Intensity up and the sound gets thinner and more distant as tension builds; snap it back to 0% for the drop. The name comes from the catapult image — pull back, store tension, release. Seven presets run from Soft to Extreme in stages of intensity.

The DSP is an original reconstruction from public information (reviews and preset breakdowns). No third-party DSP code or assets. The plugin and preset names are also original. The chain runs in this order:

1. 24 dB/oct high-pass sweep (two cascaded TPT SVFs, front-loaded curve — the low end is already clearly thinner at 40%)
2. Presence lift (3.2 kHz) and air shelf (7 kHz+) EQ moves
3. 2× oversampled tanh saturation
4. Barber-pole phaser (two all-pass networks crossfaded, sweeping 120 Hz → 6 kHz exponentially)
5. Barber-pole frequency shifter (the sound itself rises endlessly; it sits before the reverb/delay sends, so the echoes rise with it)
6. Reverb send (Freeverb-style, 8 combs + 4 allpasses)
7. Tempo-synced ping-pong delay (dotted eighth, follows host tempo)
8. Noise riser (filter and level modulated by the input envelope plus an LFO)
9. Shepard tone (9 partials cycling on a log-frequency scale)
10. M/S widening
11. Linked bus compressor and soft ceiling

At 0% Intensity the output is bit-identical to the dry signal. Past 100% the output ducks down, and Hard / Extreme reach complete silence at 110% (Medium is nearly silent too).

## Presets

| # | Name | Tier | HP max | Notes |
|---|------|------|--------|-------|
| 1 | Warm Up | Soft | 220 Hz | Reverb only |
| 2 | Echo Drift | Soft | 220 Hz | Adds delay |
| 3 | Halfway Up | Medium | 9 kHz | Full high-pass sweep |
| 4 | Spiral | Medium | 9 kHz | Adds delay (default) |
| 5 | Tightrope | Hard | 14 kHz | Adds noise + Shepard |
| 6 | Freefall | Hard | 14 kHz | Everything, delay included |
| 7 | Breaking Point | Extreme | 16 kHz | Everything at max, full duck at 110% |

The preset names are an original scale of tension, Warm Up → Breaking Point.

## Usage

- Intensity: 0–110%. Automate it across the build-up section. Drag vertically, Shift for fine adjustment, double-click to return to 0. The tension meter on the right shows the same value as a bar.
- The GUI is a 560×560 square with a minimal layout: a thin ring knob with a centre readout, a thin tension bar on the right, preset switching and macro controls along the bottom. Inter (Light / Medium) is embedded.
- Preset: switch with the prev/next buttons or the dots.
- Bypass: top right of the editor. The DAW's own bypass does the same thing.

### Macro controls

On top of the one knob sit the fine-tuning macros the community kept asking for. The mini knobs along the bottom (drag or wheel, double-click to reset) and the text cyclers next to them control them. Everything is automatable from the DAW.

- Mix: dry/wet blend (0–100%). 0 is fully dry.
- Space: reverb and delay amount (0–100%), for when the ambience is too strong or too weak.
- Riser: noise, Shepard and frequency-shifter amount (0–100%). 0 removes the generated risers.
- Filter: filter sweep depth (0–100%). 0 disables the sweep.
- Low Keep: how much of the dry low end (below 110 Hz) is mixed back in parallel (0–100%). Keeps the kick's body while the top thins out.
- Output: −24 to +12 dB output trim.
- Curve: how the knob engages. Natural (front-loaded) / Linear (1:1) / Late (gentle at first).
- Sync: delay note value. Dotted 8th / 8th / Quarter / Dotted Quarter / 16th / 8th Triplet.
- Dir: Rise (normal build-up) / Fall (a low-pass closes down and the risers fall — downlifter direction).
- Match: Level Match. Compensates for the level lost to the sweep so the build-up keeps its loudness (on by default).
- Freeze: holds the reverb and delay tails. For stretching tails across DJ transitions.
- DROP: slams Intensity to 0. RANDOM: randomizes preset and macros, for escaping the everyone-sounds-the-same trap.

## Install

Distribution is the Ferritron build only (Ztraqto's Ferritron framework, Rust). The editor is HTML/JS shown through WebView2, and factory presets are included for the DAW preset browser.

### Windows (`dist/windows/`)

Easiest: run `CATAPULT-1.0.0-Setup.exe` from the GitHub release. It installs both formats into the standard folders and registers an uninstaller. The installer is unsigned, so SmartScreen may warn on first run. Manual install:

- CLAP: put `CATAPULT.clap` and `WebView2Loader.dll` in `C:\Program Files\Common Files\CLAP\`. The plugin will not load without WebView2Loader.dll next to it. The WebView2 runtime itself ships with Windows 11 and is usually present on Windows 10.
- VST3: put the whole `CATAPULT.vst3` folder in `C:\Program Files\Common Files\VST3\`. WebView2Loader.dll is inside the bundle under `Contents\x86_64-win\`.

### Linux (`dist/linux/`)

Ferritron has no Linux editor yet, so the Linux build is audio-only (use the DAW's generic parameter UI). CLAP goes to `~/.clap/`, VST3 to `~/.vst3/`.

The direct wrappers (CLAP/VST3 APIs written by hand) remain in `plugin/` but are no longer part of distribution or testing. The web editor mirrors that direct renderer's layout, colours and fonts.

## Building from source

The DSP core is `src/endless_grin.h` (header-only C++17, no dependencies).

```sh
# Windows installer (NSIS; needs the Windows bundles in dist/windows/)
makensis installer/catapult.nsi

# DSP tests
g++ -O2 -std=c++17 -o /tmp/egrin_test tools/dsp_test.cpp && /tmp/egrin_test

# Ferritron build (needs Rust, CLAP_SDK_DIR / VST3_SDK_DIR)
cd ferritron
cargo test
cargo ferritron bundle catapult
# Windows target (needs a posix-thread-model MinGW)
CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER=x86_64-w64-mingw32-gcc-posix \
CC_x86_64_pc_windows_gnu=x86_64-w64-mingw32-gcc-posix \
CXX_x86_64_pc_windows_gnu=x86_64-w64-mingw32-g++-posix \
cargo ferritron bundle catapult --target x86_64-pc-windows-gnu
```

Ferritron is vendored under `deps/ferritron` (rev 33a17e0). Small patches in the `ferritron-build` and `ferritron-vst3` build scripts statically link libstdc++ on Windows-GNU; without them the DAW machine would need MinGW runtime DLLs.

## Test results (measured 2026-12-11)

DSP unit tests (`tools/dsp_test.cpp`): all passing.

- 0% null: max|out−in| = 0
- Halfway Up at 100%: 60 Hz at −66.0 dB, 12 kHz at −2.2 dB. At 40% the 60 Hz point is already −64.4 dB (front-loaded curve)
- Macros: Mix=0 is fully dry, Filter=0 brings 60 Hz back to −3.8 dB, Low Keep=100 puts 60 Hz at +1.1 dB, Space=0 leaves no tail, Riser=0 keeps silent input silent
- Level Match: broadband-noise RMS differs by +1.9 dB between 0% and 80% (steadier than a fixed makeup gain)
- Freeze: tail RMS 3–4 s after input stops is 0.074, against 0.000001 unfrozen
- Fall mode: 12 kHz at −108 dB, 60 Hz at −1.3 dB (only the top closes)
- Curve Late: 200 Hz at 40% is −6.2 dB, against −32.6 dB for Natural
- Warm Up at 100%: 400 Hz at +3.1 dB, 60 Hz at −35.3 dB
- Noise riser (silent input): RMS 0.181 at 100%, 0.024 at 40%
- Shepard tone: energy in the 880 Hz band cycles over a 70× range
- Frequency shifter: with a 4 kHz tone (Tightrope, 65%) the shifted component shows up in the 4.06–4.24 kHz band (near zero on Soft)
- Breaking Point / Tightrope: RMS 0.000 at 110% (complete silence)
- Oversized input (amplitude 2.5) still peaks at 0.503
- CPU: 10 s of stereo processed in 582 ms (5.8% of real time)

The Ferritron build passes 7 Harness tests (0% null, low-end removal, 110% duck, riser from silence, state roundtrip with macros, mono bus, no memory growth). The direct wrappers' host tests (14 parameters, 0% null, 60 Hz attenuation, sample-accurate automation, state save/load, GUI creation) also pass in full. The DSP suite has 28 checks.

Memory-leak verification (2026-12-11): the DSP core shows no leaks under ASan+LSan across 300 create/destroy cycles and 10 minutes of parameter churn, RSS stays flat (one +1.6 MB step when switching to 96 kHz buffers), and process() allocates zero times. The CLAP build is clean across 100 create/destroy cycles with two activations, state roundtrips and GUI snapshots each. The VST3 build is LSan-clean. This process caught and fixed two latent bugs in the direct wrappers (CLAP start/stop_processing never assigned, an extra addRef on the VST3 editor view).

The Windows binaries have only had their PE exports (`clap_entry` / `GetPluginFactory`) and DLL dependencies checked. Real-DAW verification is still pending — load it in FL Studio or similar and first confirm that 0% changes nothing and 100% removes the low end.

## Credits

CATAPULT is built on [Ferritron](https://github.com/Ztraqto/Ferritron) by Ztraqto, a Rust audio-plugin framework. Ferritron handles the CLAP/VST3 packaging, the WebView2 editor, and the Harness test setup used to verify the build without a DAW. The DSP core is original C++; Ferritron is what turns it into installable plugins.

The GUI font is Inter by Rasmus Andersson (SIL Open Font License 1.1), instanced to Light / Medium, subset to Latin, and embedded.

## License

The DSP core and direct wrappers are original work. Ferritron is MIT OR Apache-2.0. The CLAP headers are MIT; the VST3 SDK is under Steinberg's license (the SDK itself is not bundled). The GUI font is Inter (Rasmus Andersson, SIL Open Font License 1.1), instanced to Light / Medium, subset to Latin, and embedded.
