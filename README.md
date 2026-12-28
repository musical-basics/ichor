# Ichor

A wavetable synthesizer plugin for macOS: **AU**, **VST3** and standalone, universal (Apple Silicon + Intel).

* **Three wavetable oscillators**, each with its own table (52 to choose from), two warp slots (25 modes including sync, FM, AM and RM between
  oscillators), 16-voice unison and **its own filter** (24 types), plus sub, noise and a main filter
* **4 envelopes, 8 drawable LFOs, 8 macros**, velocity, wheel, aftertouch and more, through a 32-slot matrix. Drag a source onto any control; almost every
  parameter is a destination, including FX, LFO rates, envelope times and the matrix amounts themselves
* **14 effects**, reorderable: hyper/dimension, distortion, bitcrusher, filter, flanger, phaser, chorus, frequency shifter, tremolo/gate, compressor/multiband,
  delay, reverb, EQ, utility
* **Arpeggiator** with ten modes and a 32-step pattern editor
* **130 factory presets**: basses, leads, synths, pads, arps, FX, each with four named macros
* **Five interface layouts**: it opens in **Stage**, and the layout menu switches to Classic, Flow, Console or Grid. The choice is remembered

![The five layouts: Stage, Classic, Flow, Console and Grid](docs/layouts/overview.png)

More pages of each are in [docs/layouts](docs/layouts).

## Build and install

Needs Xcode and CMake 3.22+.

```sh
git clone --recursive https://github.com/musical-basics/ichor.git && cd ichor
cmake -S . -B build
cmake --build build --config Release -j
```

This installs `Ichor.component` and `Ichor.vst3` into `~/Library/Audio/Plug-Ins`. Add `-DICHOR_INSTALL=OFF` to only build.

* **Logic Pro**: software instrument track > AU Instruments > Musicalbasics > Ichor. If it is missing, open the Plug-in Manager and rescan.
* **Ableton Live** (10.1+): Settings > Plug-Ins, enable *VST3 System Folders* or *Audio Units v2*, then Rescan. Ichor appears under Plug-Ins.

## Using it

* Drag a modulation chip (LFO 1, ENV 2, a macro...) onto a knob to modulate it; Option-drag the knob to change the depth.
* Right-click any control for value entry, reset and its modulation routes. Shift-drag for fine control, double-click to reset.
* User presets are saved in `~/Library/Audio/Presets/Musicalbasics/Ichor` as readable text files ([format](docs/PATCH_FORMAT.md)).

## Source map

| | |
|---|---|
| `Source/core` | parameter table, patch format (no JUCE) |
| `Source/dsp` | synth engine (no JUCE): oscillators, filters, modulators, arp, voices, `fx/` |
| `Source/plugin` | AU/VST3 processor, presets, editor shell |
| `Source/ui` | widget kit and the five layouts |
| `Presets/Factory` | factory sounds |
| `tools` | `ichor_render` (offline render and preset checks), `ichor_shots` (UI screenshots, plugin self-test, layout checks, redraw timing) |
| `tests` | one executable per module: `cmake --build build --target ichor_tests && ctest --test-dir build` |

Sound-design references: [wavetables](docs/WAVETABLES.md), [warp modes](docs/WARP_MODES.md), [filters](docs/FILTERS.md),
[drive FX](docs/fx_drive.md), [modulation FX](docs/fx_modulation.md), [delay and reverb](docs/fx_space.md).

## Licensing

Built with [JUCE 9](https://juce.com), which is AGPLv3 or commercial. Distributing Ichor means either releasing its source under the AGPL or holding a
JUCE licence. All wavetables and presets are original and generated for this project. VST is a trademark of Steinberg Media Technologies GmbH.
