<!-- SPDX-License-Identifier: GPL-3.0-only -->
# Nessie

A five-voice console instrument for [Ayaori Studio](https://github.com/Nyan33/ayaori).
Play two pulse channels, triangle, noise and delta samples through one
emulated base APU per instance. No ROM, emulator, additional application
or sample library is needed. This is a native **AyPlug ABI 2** instrument,
not a VST.

![Nessie running in Ayaori Studio, editing a pitch sequence](docs/images/nessie-studio-steps.png)

*The Studio editor running on Linux, Qt 6.8.2 offscreen. The console is a
textured faceplate. The buttons, keyboard, dials and step grid are live controls.*

## Install

This source tree targets **1.1.0**. Check [Releases](https://github.com/Nyan33/ayaori-nessie/releases)
for published versions. The historical 1.0.0 download is an **ABI 1** module;
it does not contain this editor. A matching ABI 2 Studio build with the
SDK 2.2 editor-state extension is required for full patch editing.

1. Extract the ZIP for your platform. Keep the **entire** `Nessie.ayplug`
   directory together, including `editor.json`, `resources` and `Presets`.
2. Add its parent folder to Studio's plug-in search paths. Scan and choose
   **Add Instrument → Nessie**.
3. Verify provenance and approve the processor and editor separately. The
   processor runs without Qt. The editor uses Studio's matching Qt runtime.
   Approving just the processor gives you the host's generic controls.

SHA-256 checks can detect a changed file; they do not prove who published it.
The ZIP contains a build record and license notices.
[The package workflow](https://github.com/Nyan33/ayaori-nessie/actions/workflows/build.yml)
checks Windows and Linux x86-64 packages separately. A version-tag run can
publish only after both jobs and the release asset verification succeed.

## Start playing

Draw a note in Piano Roll and switch the console to **Triangle**. New notes
on MIDI channel 1 now use that voice. Notes already playing still receive
their own note-offs. Select **Pulse 1 → Minor coin → Steps** to edit the
arpeggio. The cartridge picker changes the *current voice*, not the whole kit.

| MIDI | Destination |
|---|---|
| 1 | Selected console voice (Pulse 1 initially) |
| 2 | Pulse 2 |
| 3 | Triangle |
| 4 | Noise |
| 5 | DPCM |
| 6–16 | Unassigned |

The **15 factory presets** in `Presets/` load the *whole instrument*,
including the selected voice, step sequences and four sample slots. Studio
saves your custom programs separately. All use the shared `.aypreset`
envelope (AYP3, plug-in ID `org.ayaori.nessie`). These files are made at
build time. Nessie has no runtime importer for old raw preset files.

| Button | Cartridge | What plays |
|---|---|---|
| Pulse 1 / 2 | 1–5 | Square lead, Reed 25%, Arcade pluck, Minor coin or Dive. Separate duty, hardware envelope, sweep and length counters. |
| Triangle | 6–8 | Hollow bass, Octave steps or Short triangle. Fixed DAC steps, no independent volume. |
| Noise | 9–11 | Closed hat, Metal spring or Snare fizz. Long / short feedback and 16 period indices. |
| DPCM | 12–15 | Kick, lower-rate kick, roll or Four-pad kit. One sample reader shared by four pads. |

In **Steps**, pitch values are semitone offsets; level is
0–15 in constant-volume mode. Duty = 0/1/2/3 selects 12.5/25/50/75%.
The triangle is controlled by its linear and length counters. Hardware
envelope 0 means off, 1–16 maps to divider 0–15; with it enabled hardware
decay replaces a constant level. Length index 0 holds the gate; 1–32 maps
to the hardware table. Noise period 16 follows the key; a pitch macro
shifts the selected noise period or DPCM bit-rate index instead of pretending
those are equal-tempered oscillators.

On **DPCM → Sound**, choose slot A–D and load raw, LSB-first .dmc data,
1 + 16n bytes up to 4081 per pad. The four independent 4 KiB regions start
at $C000, $D000, $E000 and $F000. Four-pad mapping uses MIDI 36/38/40/42
by default; other keys use the selected fallback slot. **Pads** sets each
key and bit-rate index separately; 16 inherits the channel setting. These
are raw delta bits, not a WAV file. Factory percussion is generated from
original deterministic transients. The host preset embeds all four samples.

![Nessie DPCM pad assignments inside Studio](docs/images/nessie-studio-dpcm.png)

*DPCM → Pads. The four keys trigger one shared sample reader. Importing
a custom sample changes the cartridge label to User patch. The sample
stays inside the patch even if the original file moves.*

## Build and test

Use CMake 3.20+, a C++20 compiler and Qt 6.5+ Widgets and Test (match
Studio's Qt build; CI uses Qt 6.8.3). On Windows use the VS 2022 x64
toolchain. The necessary [SDK 2.2](https://github.com/Nyan33/ayaori-plugin-sdk)
source subset is included in `sdk/vendor`; no separate checkout is needed.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Find `Nessie.ayplug/` and its processor pin under `build/` (or
`build/Release/` with Visual Studio). Optional configure flags:

- `-DAyaoriSDK_DIR=/prefix/lib/cmake/AyaoriSDK` to use an installed SDK.
- `-DNESSIE_EDITOR=OFF` for a headless processor build without Qt.
- `-DNESSIE_V1_MODULE=/absolute/path/to/trusted/1.0.0/Nessie.so` to compare
  the new instrument with a locally built original through both native APIs.
  Use the matching DLL on Windows. The reference is test-only.

## Signal and limits

- NTSC CPU clock 39,375,000/22 Hz and PAL 26,601,712/16 Hz. Frame units
  repeat every 29,830 / 37,282 or 33,254 / 41,566 cycles (4 / 5 steps).
  Pulse pitch uses CPU/[16(period+1)] and triangle CPU/[32(period+1)].
  The musical driver rounds and clamps timers. Pitch-only per-note glides
  on the three tonal lanes change timers without a virtual phase retrigger.
- Each CPU tick updates the counters and mixes the **nonlinear** pulse and
  triangle/noise/DPCM DAC branches. Approximate 90 Hz and 440 Hz high-pass
  stages and a 14 kHz low-pass feed identical L/R channels.
- Raw register writes are covered by internal chip tests. They are **not**
  a public ABI 2 event. Studio sends musical events and exposed controls.
- Tests exercise both regions, asymmetric sweep, feedback sequences,
  four-pad memory, sample timing, envelope/length behaviour, frame periods,
  nonlinear interaction, raw register traces and the **loaded** package.
  See `tests/` and `src/apu.hpp`. There is no physical hardware capture.
- Not a CPU, bus-accurate DMA/IRQ race simulator or cartridge mapper.
  Raw DPCM reads outside the fixed bank return zero. No VRC6, FDS, N163,
  MMC5 or other cartridge expansion audio. The analogue stage is a model,
  not a particular unit's measured transfer curve.

See [the APU code](src/apu.hpp) and [NESdev's APU
reference](https://www.nesdev.org/wiki/APU). See [NOTICE](NOTICE) for provenance.
Not affiliated with any console manufacturer.

## License map

The [root LICENSE](LICENSE) is **AGPL-3.0-only**, not a blanket change to
everything shipped together. The full texts are in [LICENSES](LICENSES/).

| Material | Terms |
|---|---|
| Original `src/`, `tests/` (except the GPL files below), `tools/factory.cpp`, `editor/instrument.hpp`, `CMakeLists.txt`, factory definitions and sample-generation routines | AGPL-3.0-only |
| Artwork in `Resources/`, screenshots in `docs/images/` and this README | GPL-3.0-only |
| `src/legacy/aychip.hpp`, `tests/audio.hpp`, `sdk/vendor/` and `editor/` except `instrument.hpp` | GPL-3.0-only, including the parts compiled into this instrument |
| Noto Sans Display 2.003 Bold and Bold Italic, copyright 2015 Google Inc. | SIL OFL-1.1. No font files embedded or distributed. |

Factory patch code is part of the instrument. A saved `.aypreset` is a data
snapshot, not a copy of the synth executable. The license does not by itself
cover independently authored settings, MIDI or musical output; any material
you import or copy keeps its own terms. Existing grants are not withdrawn.

[GPLv3 §13](https://spdx.org/licenses/GPL-3.0-only.html) and
[AGPLv3 §13](https://spdx.org/licenses/AGPL-3.0-only.html) permit this
combination without changing the license of the GPL-covered portions.
Distribute the exact corresponding source, build scripts and notices with
a binary release, not just a binary and an unpinned reference to a branch.
A modified version supporting remote interaction over a computer network
must prominently offer those users access to the corresponding source at
no charge, including the combined GPLv3 portions as specified in §13. This
offline instrument has no network interface. AGPL does not forbid sales.

## Corresponding Source

For the existing 1.1.0 release, download the [matching source](https://github.com/Nyan33/ayaori-nessie/archive/c797b877817fca3785b320d97be2904d11f4d7d7.zip),
including build scripts and the exact vendored SDK. For later releases,
use **Source code** on that release page, or the exact commit URL from
SOURCE.txt inside the installed bundle. Future platform ZIPs contain
runtime files and license notices only. Historical downloads are unchanged.
