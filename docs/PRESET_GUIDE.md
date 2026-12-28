# Designing factory presets

Read `PATCH_FORMAT.md`, `WAVETABLES.md`, `WARP_MODES.md`, `FILTERS.md`, `fx_drive.md`, `fx_modulation.md`, `fx_space.md`.
`ichor_render --params` lists every id, range and default.

**Files.** `Presets/Factory/<Category>/<slug>.ichor`, `author = Ichor Factory`. Names are original, evocative, at most 22 characters,
unique across all categories. Never reference other synths, preset packs, artists or songs.

**Every preset**
* Has one clear musical idea you can state in `desc`, along with what the macros do.
* Routes and names at least 3 macros (macro1 = the obvious performance control: brightness, wobble, dirt...). They rest where the preset
  sounds best and stay musical across the full range: a macro at 0 or 1 must not go silent, scream or jump more than about 6 dB.
* Uses the mod wheel for something useful, and velocity for more than volume where it suits.
* Uses the architecture. Across a category, use all three oscillators, per-oscillator filters (different types per oscillator),
  warp modes, FM between oscillators, sub/noise, several LFO shapes, and different FX chains and orders. No two presets should be the same
  recipe with other numbers.
* Is playable: amplitude attack and release suit the part, no clicks, no stuck tails, tuned to the key (check any FM, sync or
  odd wavetable for pitch drift), works over at least two octaves around its home range.

**Levels.** Aim for -17 LUFS (+/- 2) on the category phrase that `--check` plays, with the limiter idle. Set it with `global.volume`.
Leave reverb and delay as ambience: dry signal still leads unless the sound is about the space.

**Low end.** Bass below ~120 Hz stays mono: keep SUB centred with `rand` irrelevant, unison WIDTH low on the fundamental, or use
`fx.util.bassmono`. Do not put reverb on the lows (use its LO CUT).

**CPU.** Stay under ~15% in `--check`. 3 oscillators x 16 unison on a 12-voice pad is wasteful; 5-7 voices usually sounds the same.

**Checking.** `ichor_render --check <files>` must report no `!!`. It plays the category phrase and measures loudness, brightness, low-end
mono, tail length, CPU, and the nearest neighbour (near-duplicates are flagged). Numbers cannot tell you a sound is good, so also reason about what
each modulation does over time, render at low and high velocity, low and high notes, macros at 0 and 1, and look at levels and spectra for surprises.
