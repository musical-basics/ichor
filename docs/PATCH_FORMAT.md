# Ichor patch format

One text file per sound (`.ichor`). Factory presets, user presets and the DAW session state all use it.
Lines are `key = value`; `#` starts a comment line; anything not mentioned keeps its Init default.

```
ichor 1
name = Night Bus
category = Bass            # Bass Lead Synth Pad Arp FX User  (no inline comments in real files)
sound = 2                  which corrections apply, see below; write 2 in every new sound
author = Ichor Factory
desc = One line about the sound and what the macros do

osc1.table = Growl 1       choice names are written out exactly (see Source/core/Names.h)
osc1.cutoff = 850          bare numbers are in plain units: Hz, seconds, dB, 0..1, semitones, cents
osc2.on = On

mod = lfo1 -> osc1.pos : 0.45            next free matrix slot, amount -1..1
mod = env2 -> osc1.cutoff : 0.5
mod = lfo2 -> osc1.fine : 0.03 bi aux=modwheel
```

* Matrix maths: `norm(dest) += amount * source * aux`, clamped to 0..1, in the parameter's **normalised** space.
  For a cutoff (log 20 Hz-20 kHz) an amount of 0.1 is one octave. `bi` remaps a 0..1 source to -1..1.
  `osc.semi` spans 24 semitones, so exactly +12 st is amount 0.5. `osc.fine` spans 200 cents. `osc.octave` spans 8 octaves.
  Whole-step parameters (`octave`, `semi`, `transpose`) snap while modulated. For smooth pitch moves (808 and kick drops, risers, dives) use
  `oscN.pitch` or `global.pitch` (everything, sub included): both span 96 semitones, so +12 st is amount 0.125 and -24 st is -0.25.
* Sources: `env1..4 lfo1..8 step1..4 macro1..8 velocity note modwheel pitchbend aftertouch random alternate constant`.
  `note` is (key-60)/60, -1..1. `random` is a new value per note (see `global.vary`). `alternate` flips 0/1 every note.
* Destinations: any parameter id except those marked not modulatable (tables, polyphony, voice/glide modes, bend ranges, arp on/latch/pattern, limiter).
  Matrix amounts themselves are destinations. They run -1..1, so `mod = macro1 -> amt3 : 0.5` moves slot 3's amount by up to 1.0.
  Macros are destinations too: `mod = modwheel -> macro3 : 1` lets the wheel drive everything macro 3 does.
  These control routes can be chained in any slot order (a macro that sets an amount that sets another amount), up to four links deep.
* `lfoN.shape = sine|triangle|sawup|sawdown|square|pulse25|sidechain|stairs4|stairs8|trance|random8|random16`
  or breakpoints `x,y,curve; ...` from x=0 to x=1 (curve bends the segment that starts there, >0 slow start, <0 fast start).
* `macroN = 0.3` sets the knob, `macroN.name = WOBBLE` labels it.
* `arp.steps = x:1:0 x:0.6:12 -:0:0 t:1:0 ...` up to 32 steps: `x` play, `-` rest, `t` play and tie into next; velocity; semitones. Needs `arp.pattern = On`.
* `fx.order = dist, eq, reverb` units not listed follow in default order. Since 1.1.3 there are a second distortion (`dist2`) and a second
  filter (`filter2`), with the same parameters as the first ones, and a disperser (`disp`),
  in the default order `filter, disp, dist2, filter2`. Since 1.2.0 there are a formant filter (`mouth`) and three stages of dirt in one unit (`grind`), between
  `disp` and `dist2`: `filter, disp, mouth, grind, dist2, filter2`. What they do: [fx_drive.md](fx_drive.md).
  A list that does not name `mouth` or `grind` was mostly made before them. Since 1.2.1 they then stand in front of the first of `chorus`, `delay` and `reverb` instead of behind
  everything named, so that they are in a useful place when somebody switches them on. This only happens while they are off and no route switches them on: what could already be heard keeps its place.
  Saving writes the whole order down, and an order that names them is never touched.
* `stepN.values = 1 ~0.5 0 0.25` (N = 1 to 4, since 1.2.0) is a step pattern, a source for the matrix like an LFO: up to 32 values 0..1; `~` in front: the step glides to
  its value from the one before it. Steps that are not listed are 0. All four patterns run whether or not something uses them; with no route they change nothing.
  - `stepN.clock` says what moves it. `Hits`: every hit takes the next step (a chord is one hit, a legato note is none), so hit 1, 2, 3 ... of a phrase each get their own value.
    `Note`: the steps run in time from the start of the note, again and again. `Note Once`: the same, but the last step stays. `Song`: they follow the song position.
  - `stepN.length` 1 to 32 steps. `stepN.div` is how long a step lasts; with `Hits` it is how long the glide may take. `stepN.glide` is the part of that time a gliding step needs.
  - `stepN.restart` (`Never`, `1 Bar`, `2 Bars`, `4 Bars`, `8 Bars`), with `Hits` only: the first hit after so many bars of the song takes step 1 again, so that a loop always sounds the same.
    Bars have four beats. With the song stopped, hits are counted from the first note after silence.
* `strike.*` (since 1.3.0) is a source that is hit once and rings by itself, for keys and plucks. `strike.type`: `String`, `Tine`, `Reed`, `Pluck`. Everything about it, with the measurements it follows: [KEYS.md](KEYS.md).
  - The blow, read when the key goes down: `hard`, `pos` (where), `bite` and `aim` (the pickup), `stretch`, `strings`, `beat`. So velocity, macros and the wheel can change them from note to note, an LFO not within one.
  - While it rings: `decay` (RING, 1 = as long as measured), `damp`, `release` (DAMPER), `halo` (needs the sustain pedal), `knock`, `level`, `pan`, `width`.
  - It is under the amp envelope like every source: `env1.attack = 0`, sustain at 1, and `env1.release` long enough for the damper (0.4 s or more).
  - `aim`, and what `bite` does to the colour, belong to `Tine` and `Reed`; `stretch`, `damp` and `halo` to `String` and `Pluck`; `pos` does nothing for `Reed`.
* `osc1.restart`, `osc2.restart`, `osc3.restart`, `sub.restart` (since 1.4.0, Off unless the text says otherwise): the wave begins at its PHASE again on every struck note. In Poly and after silence it always has; the switch is for Mono and Legato,
  where a note that touches or overlaps the one before keeps the voice, and the wave ran on wherever it was. The old wave goes away in 6 ms, at its own pitch; above 200 Hz a stroke on a sounding sub is then no louder than one after silence. A tied note in Legato is not struck. With RAND above 0 the free phases are those the note would have had after silence.
* `fx.dist.keep`, `fx.dist2.keep` (since 1.4.0, in Hz, 20 = off): KEEP LOW, see [fx_drive.md](fx_drive.md). To let it follow the key, so that only the lowest partial is left alone: 392 and the two routes `mod = note -> fx.dist.keep : 1`, `mod = note -> fx.dist.keep : 0.157`; it then stands at one and a half times the note.
* `oscN.owntable = Sump r2 | 64x460 | AAEC...` is a wavetable that belongs to this sound; the oscillator plays it while `oscN.own = On`
  (off: the table chosen in `oscN.table`; the own table stays in the file). It is one line, typically 60 to 80 KB for a growl in 64 frames, at most 175 KB.
  - `64x460`: frames (1 to 64) x harmonics per frame (1 to 1023). Harmonics above the last audible one of a frame are not stored.
  - The rest is unpadded base64. For every frame: the number of harmonics (two bytes, low one first), an amplitude byte for each (255 = loudest harmonic
    of the table, 1/3 dB per step, 0 = silent) and a phase byte for each that is not silent (1/256 turn, 0 = sine). A checksum of 4 bytes ends it.
  - It is written by `ichor_render --resample`, not by hand. A damaged one is reported with its line and left out; the rest of the sound loads.

* `sound = 2` says from which version on the sound was made. A text without the line is from 1.1.2 or before and keeps sounding as it did then:
  - its equalizer keeps the old curve. For boosts it is right, but wide, deep cuts above 5 kHz are up to 22 dB off (in extreme settings 28 dB);
  - `global.vary` is On unless the text says otherwise.
  The number stays with the sound when it is loaded, changed and saved again. To bring an old sound up to date, add the line.
* `global.vary` (VARY, beside the limiter): where do random numbers come from? That is RAND of the oscillators, the start of the noise, the `random` source,
  and CHANCE and Random of the arpeggiator.
  - Off: from the note's place in the song (to 1/960 of a beat) and its key, whenever the host plays. The same bar sounds the same every time, and an export
    sounds like what was heard, also when only a part of the song is exported or the host uses other block sizes. With the song stopped every note is new.
  - On: every note is new every time.

**Starting clean.** Free LFOs and the slow movements in the effects run on while the song stands still. So that an export sounds like what was heard, a sound with
VARY off begins again whenever the song starts and nothing is left to hear: no key down, no voice, no tail, no echo still to come (all effects below -100 dBFS for as long
as the delay and the reverb can hold something back). Bend, wheel, aftertouch and pedal stay as they are. If something still sounds, nothing is touched. With VARY on
everything runs on, as it did up to 1.1.3.

**Exports.** When the host says that it renders offline, every sound starts clean on the first block and again when the song starts, and a wavetable that is not built yet is
waited for. Two exports of the same bars with the same block size are therefore equal to the bit, with VARY on or off; with VARY off they also equal what was heard after a
clean start, even in hosts that do not say that they are offline. An export of a part differs from the same part of the whole in what depends on everything before it: tails,
`alternate`, the arpeggiator's place in its note order, free LFOs, and the slow sweeps in chorus, flanger and phaser.

Per-parameter ids, ranges and defaults: run `ichor_render --params`.
