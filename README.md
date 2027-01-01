# Ichor

A wavetable synthesizer plugin for macOS: **AU**, **VST3** and standalone, universal (Apple Silicon + Intel).

* **Three wavetable oscillators**, each with its own table (52 to choose from), two warp slots (25 modes including sync, FM, AM and RM between
  oscillators), 16-voice unison and **its own filter** (24 types), plus sub, noise and a main filter
* **Strike**: a source that is hit once and rings by itself, a string, tine, reed or pluck in which every partial dies at its own speed, for electric pianos, felt piano and plucked sounds
* **4 envelopes, 8 drawable LFOs, 4 step patterns, 8 macros**, velocity, wheel, aftertouch and more, through a 32-slot matrix. Drag a source onto any control; almost every
  parameter is a destination, including FX, LFO rates, envelope times and the matrix amounts themselves
* **Resampling**: `ichor_render --resample` turns a sound, effects included, into a wavetable that is saved inside the new sound
* **Step patterns** that move with every hit, inside a note or with the song, so that no two hits of a phrase sound the same, and glide where you want them to
* **19 effects**, reorderable: hyper/dimension, two distortions, a three-stage **Grinder** with a filter and a multiband compressor between the stages, a **Mouth** whose shapes
  stand in an order of your own, bitcrusher, two filters, disperser, flanger, phaser, chorus, frequency shifter, tremolo/gate, compressor/multiband,
  delay, reverb, EQ, utility
* **A low end that stays put**: RESTART begins the wave of an oscillator or the sub anew on every struck note, KEEP LOW in a distortion leaves everything below a line as it is, in level and phase, and lets only the new partials be heard
* **Arpeggiator** with ten modes and a 32-step pattern editor
* **154 factory presets**: basses, leads, synths, pads, arps, FX, each with named macros
* **Repeatable**: random starts belong to the place in the song, so an export sounds like what you heard, every time (VARY turns that off)
* **Five interface layouts**: it opens in **Stage**, and the layout menu switches to Classic, Flow, Console or Grid. The choice is remembered
* **See**: three live pictures of where, when and by whom the sound is changed, with plain sentences for everything you point at

![The five layouts: Stage, Classic, Flow, Console and Grid](docs/layouts/overview.png)

More pages of each are in [docs/layouts](docs/layouts).

## See: watch how a sound is made

The **See** page in Stage shows the sound you are playing, live, in three ways. Everything drawn is measured from the real signal and the real
modulation. Point at anything and the rest dims while one plain sentence says what it does; click it to open the page where it is edited.

**River: where does the sound change?** It flows from the oscillators on the left through every filter and effect to the output, bass at the bottom,
treble at the top. Here the main filter opens and closes, and the result travels on downstream.

![River, playing the preset Concrete Mixer](docs/layouts/4-stage-river.png)

**Lifeline: when does it change?** One note from key down to silence. Thickness is loudness, and every envelope and LFO has a ribbon tied to what it does.

![Lifeline, playing the preset Magnesium Arc](docs/layouts/4-stage-lifeline.png)

**Organism: who is changing it?** Oscillators in the middle, the main filter as a wall, the amp as a skin, a ring for every effect, and on the left
everything that reaches in.

![Organism, playing the preset Concrete Mixer](docs/layouts/4-stage-organism.png)

How they work and how to read them in detail: [docs/VISUALS.md](docs/VISUALS.md).

## Build and install

Needs Xcode and CMake 3.22+.

```sh
git clone --recursive https://github.com/musical-basics/ichor.git && cd ichor
cmake -S . -B build
cmake --build build --config Release -j
```

This only builds: the plugins lie in `build/Ichor_artefacts/Release`, in `AU` and `VST3`. To install them, ask for it with
`cmake -S . -B build -DICHOR_INSTALL=ON` and build again. That copies them into `~/Library/Audio/Plug-Ins`, **over the ones that are there**.

On Lionel's Mac only the Mac debugger installs. Build in your scratch folder, with `nice -n 10` and `-j 2` (rules: `WORKERS.md` in the folder above the plugins).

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
| `Source/ui` | widget kit, the five layouts, and the live pictures in `viz/` |
| `Presets/Factory` | factory sounds |
| `tools` | `ichor_render` (offline render and preset checks), `ichor_shots` (UI screenshots, plugin self-test, layout and picture checks, redraw timing) |
| `tests` | one executable per module: `cmake --build build --target ichor_tests && ctest --test-dir build` |

Sound-design references: [wavetables](docs/WAVETABLES.md), [warp modes](docs/WARP_MODES.md), [filters](docs/FILTERS.md),
[drive FX](docs/fx_drive.md), [modulation FX](docs/fx_modulation.md), [delay and reverb](docs/fx_space.md).

## Licensing

Built with [JUCE 9](https://juce.com), which is AGPLv3 or commercial. Distributing Ichor means either releasing its source under the AGPL or holding a
JUCE licence. All wavetables and presets are original and generated for this project. VST is a trademark of Steinberg Media Technologies GmbH.
