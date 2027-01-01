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

**Sub phase.** An oscillator starts at PHASE 180 by default, which opposes the sub. With RAND at 0 and both in the same octave they partly cancel
(two sines lose 11 dB). Set the oscillator's PHASE to 0 when it doubles the sub. In Mono and Legato, turn RESTART on in the sub and in everything that plays with it in phase: then every stroke begins at the same point, and a kick on it
always meets the same wave. For grit on a sub, KEEP LOW in the distortion holds the tone and makes the partials (Plain Sub shows both).

**Version.** Every new sound says `sound = 2` ([PATCH_FORMAT.md](PATCH_FORMAT.md)); without the line it gets the old equalizer. The one exception is a sound that Lionel has heard in a listening
round without it: Steel Tongue, Bent Girder and Loose Gearbox say `sound = 1`, so that they are what was heard and not nearly that (`sound = 2` differs by -36 to -39 dB). To add macros to such a sound
without touching it, let them rest at 0, or at 0.5 with `bi`: both add exactly nothing.

**Movement on chords.** `random -> lfoN.phase` gives every voice its own LFO position, but on a chord those movements average out and the sound stands
still. Add one slow Free LFO without random phase, shared by all voices, so the whole chord moves.

**Vowel and Talkbox on moving vowels.** A narrow formant that glides past a single harmonic lifts it by 10 dB or more for a moment, which chirps, mostly
on high notes with few harmonics. Keep RES near 0.1, MIX near 0.55 and lower MIX with `note`.

**Keys.** A pianist hears at once whether a note was struck. Use Strike (`strike.*`, [KEYS.md](KEYS.md)) and not an oscillator with a decay: `osc1.on = Off`, `env1.attack = 0`, sustain 1, `env1.release` 0.4 s or more so that the damper is
heard. Put velocity on `strike.hard` (and on `strike.bite` for tines and reeds), or a hard key is only louder. High keys need harder hammers: `mod = note -> strike.hard : 0.3`. Check low and high keys, soft and hard, with and without the pedal
(`--moves` knows `pedal`).

**CPU.** Stay under ~15% in `--check`. 3 oscillators x 16 unison on a 12-voice pad is wasteful; 5-7 voices usually sounds the same.

**Checking.** `ichor_render --render patch out.wav` plays notes, chords (`--notes`) or timed phrases (`--seq 36@0:0.4,48@0.5:0.4:1.0`), with `--macro 1=0.8` and
`--wheel` to try other positions. `ichor_render --check <files>` must report no `!!`. It plays the category phrase and measures loudness, brightness, low-end
mono, tail length, CPU, and the nearest neighbour (near-duplicates are flagged). Numbers cannot tell you a sound is good, so also reason about what
each modulation does over time, render at low and high velocity, low and high notes, macros at 0 and 1, and look at levels and spectra for surprises.
