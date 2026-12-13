<!-- SPDX-License-Identifier: GPL-3.0-only -->
# Nessie

An Ayaori native instrument for writing with five console sound channels.
One emulated base APU per instance, not a stereo stack of generic
oscillators. No ROM, copyrighted sample pack or emulator executable is
required. It is an **AyPlug ABI 1** module, not a VST.

![Nessie Qt editor with Pulse 1 and four Minor coin arpeggio steps](docs/images/nessie-steps.webp)

*Running Qt editor · Linux x86-64, offscreen capture. The loaded Nessie
module plays Minor coin on Pulse 1. Its four steps loop at 18 steps/s.*

## Downloads

Get **Nessie 1.0.0** from [GitHub Releases](https://github.com/Nyan33/ayaori-nessie/releases).
Choose `Nessie-1.0.0-windows-x86_64.ayplug.zip` or
`Nessie-1.0.0-linux-x86_64.ayplug.zip`. GitHub accepts files, so the existing
**Nessie.ayplug directory** is distributed inside a ZIP, not replaced by a
new plug-in format. Unzip it and keep the whole directory intact.

Each platform ZIP contains the module, manifest, SHA-256 trust pin,
`BUILD.json`, matching plug-in and pinned SDK source, and license notices.
Use an ABI 1 host.
This is **not VST2/VST3**. No new double-click installer or in-app import is
claimed. Linux builds target Ubuntu 24.04 or compatible newer x86-64 systems.
Checksums detect corruption; they are not independent signatures.

[Build plug-in packages](https://github.com/Nyan33/ayaori-nessie/actions/workflows/build.yml)
builds/tests both platforms on main and PRs. A version-tag push publishes
a Release only after both jobs pass: assets are validated, uploaded to a
draft and downloaded again to verify their hashes before publication.
Old version tags are never moved. Ordinary CI artifacts expire after 30 days;
Release assets are the intended downloads.

## Start playing

Use Ayaori's `experiment/native-plugin-sdk` checkout with `native/`, CMake
3.20+ and a C++20 compiler. The plug-in has no Qt dependency.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAYAORI_SDK=/absolute/path/to/ayaori/native
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Output: `build/Nessie.ayplug/` plus the local build's SHA-256 pin.
Use the matching desktop host's `ay-studio` with an absolute trusted
directory and expected binary hash. For complete host and demo commands,
see `native/README.md` in that checkout. Do not load unknown native code.
The Qt editor’s slot is a **channel preset picker**, not a ROM slot.

| MIDI | Button | Cartridge | What plays |
|---|---|---|---|
| 1–2 | Pulse 1 / 2 | 1–5 | Square lead, Reed 25%, Arcade pluck, Minor coin or Dive. Separate duty, hardware envelope, sweep and length counters. |
| 3 | Triangle | 6–8 | Hollow bass, Octave steps or Short triangle. Fixed DAC steps, no independent volume. |
| 4 | Noise | 9–11 | Closed hat, Metal spring or Snare fizz. Long / short feedback and 16 period indices. |
| 5 | DPCM | 12–15 | Kick, lower-rate kick, roll or Four-pad kit. One sample reader shared by four pads. |

Try **Minor coin → Steps**. Pitch values are semitone offsets; level is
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

![Nessie Qt editor showing the four DPCM pad assignments](docs/images/nessie-pads.webp)

*Running Qt editor · DPCM → Pads. The four keys trigger one shared sample
reader. Rate 16 inherits the bit-rate setting above.*

## Signal and limits

- NTSC CPU clock 39,375,000/22 Hz and PAL 26,601,712/16 Hz. Frame units
  repeat every 29,830 / 37,282 or 33,254 / 41,566 cycles (4 / 5 steps).
  Pulse pitch uses CPU/[16(period+1)] and triangle CPU/[32(period+1)].
  The musical driver rounds and clamps timers. Pitch-only per-note glides
  on the three tonal lanes change timers without a virtual phase retrigger.
- Each CPU tick updates the counters and mixes the **nonlinear** pulse and
  triangle/noise/DPCM DAC branches. Approximate 90 Hz and 440 Hz high-pass
  stages and a 14 kHz low-pass feed identical L/R channels.
- Direct AY_WRITE events accept $4000–$4013 except $4009 and $400D, plus
  $4015 and $4017. Unlike the legato driver, raw high-timer writes retain
  their register side effects. Keep raw and managed voices separate.
- Tests exercise both regions, asymmetric sweep, feedback sequences,
  four-pad memory, sample timing, envelope/length behaviour, frame periods,
  nonlinear interaction, raw register traces and the **loaded** package.
  See `tests/` and `src/apu.hpp`. There is no physical hardware capture.
- Not a CPU, bus-accurate DMA/IRQ race simulator or cartridge mapper.
  Raw DPCM reads outside the fixed bank return zero. No VRC6, FDS, N163,
  MMC5 or other cartridge expansion audio. The analogue stage is a model,
  not a particular unit's measured transfer curve.

See [the APU code](src/apu.hpp) and [NESdev's APU
reference](https://www.nesdev.org/wiki/APU). The upstream comparison and
license notes are in the host's `native/RESEARCH.md`. Not affiliated with
any console manufacturer.

## License map

The [root LICENSE](LICENSE) is **AGPL-3.0-only**, not a blanket change to
everything shipped together. The full texts are in [LICENSES](LICENSES/).

| Material | Terms |
|---|---|
| Original `src/`, `tests/` and `CMakeLists.txt`, including the built-in patch definitions and sample-generation routines | AGPL-3.0-only |
| Artwork and screenshots in `docs/images/` and `Resources/chassis.jpg` | GPL-3.0-only |
| Original README and other first-party documentation | GPL-3.0-only |
| Ayaori host, `native/include/ayplug.h` and `aychip.hpp`, build helpers, test helpers, Qt editor and `host/demo.cpp` in the separate SDK | GPL-3.0-only, including the parts compiled into this module |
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
