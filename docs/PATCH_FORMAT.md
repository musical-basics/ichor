# Ichor patch format

One text file per sound (`.ichor`). Factory presets, user presets and the DAW session state all use it.
Lines are `key = value`; `#` starts a comment line; anything not mentioned keeps its Init default.

```
ichor 1
name = Night Bus
category = Bass            # Bass Lead Synth Pad Arp FX User  (no inline comments in real files)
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
* Sources: `env1..4 lfo1..8 macro1..8 velocity note modwheel pitchbend aftertouch random alternate constant`.
  `note` is (key-60)/60, -1..1. `random` is a new value per note. `alternate` flips 0/1 every note.
* Destinations: any parameter id except those marked not modulatable (tables, polyphony, voice/glide modes, bend ranges, arp on/latch/pattern, limiter).
  Matrix amounts themselves are destinations. They run -1..1, so `mod = macro1 -> amt3 : 0.5` moves slot 3's amount by up to 1.0.
  Macros are destinations too: `mod = modwheel -> macro3 : 1` lets the wheel drive everything macro 3 does.
  These control routes can be chained in any slot order (a macro that sets an amount that sets another amount), up to four links deep.
* `lfoN.shape = sine|triangle|sawup|sawdown|square|pulse25|sidechain|stairs4|stairs8|trance|random8|random16`
  or breakpoints `x,y,curve; ...` from x=0 to x=1 (curve bends the segment that starts there, >0 slow start, <0 fast start).
* `macroN = 0.3` sets the knob, `macroN.name = WOBBLE` labels it.
* `arp.steps = x:1:0 x:0.6:12 -:0:0 t:1:0 ...` up to 32 steps: `x` play, `-` rest, `t` play and tie into next; velocity; semitones. Needs `arp.pattern = On`.
* `fx.order = dist, eq, reverb` units not listed follow in default order. Since 1.2 there are a second distortion (`dist2`) and a second
  filter (`filter2`), with the same parameters as the first ones, and a disperser (`disp`),
  in the default order `filter, disp, dist2, filter2`.
* `oscN.owntable = Sump r2 | 64x460 | AAEC...` is a wavetable that belongs to this sound; the oscillator plays it while `oscN.own = On`
  (off: the table chosen in `oscN.table`; the own table stays in the file). It is one line, typically 60 to 80 KB for a growl in 64 frames, at most 175 KB.
  - `64x460`: frames (1 to 64) x harmonics per frame (1 to 1023). Harmonics above the last audible one of a frame are not stored.
  - The rest is unpadded base64. For every frame: the number of harmonics (two bytes, low one first), an amplitude byte for each (255 = loudest harmonic
    of the table, 1/3 dB per step, 0 = silent) and a phase byte for each that is not silent (1/256 turn, 0 = sine). A checksum of 4 bytes ends it.
  - It is written by `ichor_render --resample`, not by hand. A damaged one is reported with its line and left out; the rest of the sound loads.

Per-parameter ids, ranges and defaults: run `ichor_render --params`.
