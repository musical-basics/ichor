# Riddim growls

What Lionel wants: "a good dubstep growl synth", in the direction of riddim and Virtual Riot. `Sump Growler` and `Tunnel Preacher` are what he
does **not** mean ("not really growls"). Techniques only: nobody's presets, samples or tracks are copied.

## How they are built (from public tutorials, December 2026)

1. **A plain source, torn by FM.** Sine or saw as carrier, a sine at 1:1, 2:1 or 1:2 as modulator, index about 1 to 3, moving fast. Held at a high index it
   is only noise: the *movement* of the index is the growl. Bright-to-dark or formant tables, swept by position, do the same job.
2. **A mouth.** Formants, a tight band-pass, a notch or a comb that moves with the FM, from the same LFO. U 300/870, O 500/900, A 730/1100, E 530/1850,
   I 270/2300 Hz. O to A says "wow", U to E and back "yoy". Notches sound hollow, combs like a robot (feedback 40 to 80 %, in tune with the key).
3. **Distortion after the mouth**, so that the movement is what gets torn, then usually a **second, different distortion**, often with a filter between
   the two. Diode or hard clip first, tube or soft clip second. A drive that sweeps along with the formant.
4. **Multiband compression**, often stacked, 20 to 50 % each. (An interview about Virtual Riot's own project names exactly this chain: formant-ready
   wavetable, tight band-pass, stacked multiband dynamics, a little of a corroding distortion.)
5. **Clip** the result flat. The level hardly moves; the *colour* does.
6. **All-pass dispersion** ("disperser"): many all-pass stages at one low frequency smear each cycle into a tiny downward chirp: "zap", "singing", wet.
7. **A clean sub kept apart**: a mono sine below 100 Hz, same notes and glide, no distortion. The growl itself is high-passed at 100 to 150 Hz, 24 dB/oct.
8. **Rhythm.** Mono, legato, glide 30 to 80 ms, notes around E1 to G1. The LFO restarts on every note and never is a plain sine: a dip that returns, a ramp, steps.
   1/4 or 1/8 = one word per hit; 1/8T and 1/16T = rolls; 1/16 to 1/32 = chatter. Few pitches (root, minor second, minor third), short riffs of one or two
   bars, gaps before the snare. 140 to 150 bpm, half-time drums: kick on 1, snare on 3.
9. **Round again**: record the growl, make a wavetable of it, play that through another mouth and another distortion. Two or three generations.

Sources: acasintelligence.com "how to make riddim growl bass", presetdrive.com (riddim, growl and FM guides), edmtemplates.net "riddim bass in Serum 2",
edmprod.com "how to make riddim", rocketpoweredsound.com "5 ways to make growl bass", phaseforge.com.co "dubstep bass sound design",
arturia.com "Virtual Riot", bassgorilla.com, kilohearts.com/docs/disperser. These are write-ups, not measurements of records.

## What we can measure

Nobody here can listen. `tools/growl/measure.py` (numpy, `--selftest`) reads a WAV **without drums**, best with `sub.level = 0`. Its windows are two
cycles of the lowest note long. (Its first version, `ec1cb0e`, was wrong for low notes: it called a flat square "peaky", counted the wave itself as movement and
found a rhythm in a sound that stands still. Its crest and flux numbers do not count any more.)

| column | what | Sump Growler / Tunnel Preacher | aim | how sure |
|---|---|---|---|---|
| dens | loudness of the growl alone when its peak sits at -1 dBFS, LUFS | -10.8 / -11.0 | -6 or more | follows from steps 3 to 5 |
| mouth | how far the strongest colour stands out of the others, dB | 6.7 / 11.1 | 15 or more for talkers | tried: below 10 it is one broad buzz |
| swing | how much each colour comes and goes, dB | 13 / 10 | 17 or more | from our own four trials |
| pres% | energy 2 to 5 kHz, whole sound | 8.7 / 0.6 | 8 to 18 | published figure for commercial tracks |
| air% | energy above 5 kHz | 0.2 / 0.0 | 2 to 6 | the same |
| flux | how much the colour changes in 20 ms, dB | 3.6 / 1.7 | 4 or more | guess |
| reach, speed | how far the strongest resonance travels in all, and within 100 ms, octaves | 2.0, 1.7 / 0.6, 0.5 | reach 2 or more for talkers | from the vowel table |
| body | loudness of 100 to 300 Hz against the whole, LU | -12 / -10 | -14 to -9 | the Tester's finding on the early take: -24, -15, -21 there |
| spit | loudest 10 ms above 5 kHz over what the highs reach otherwise, dB, and `at` which second | 3 / 4 | 3 or less | 7 in the early roar stuck out |
| holes | moving notches at a time | 0.0 / 0.4 | 1 or more for hollow and comb types | guess |
| rate | strongest rhythm of the colour, "-" if it stands still | 1/8 / 1/4 | not the same for all in a set | write-ups |
| sub%, side% | sub share, width of the growl | 36, 6 / 33, 2 | sub 25 to 50, side under 10 | write-ups |

A number in range proves nothing about whether a growl is good, only that it is not wrong in that way. The tool does not hear the order of events
or phase either (so the disperser is invisible to it). Say so in reports.

## What trying showed (Ichor 1.1.2, December 2026; measured, not heard)

Four growls (`tools/growl/lab`: talking, robot, roar, hollow) were pushed as far as 1.1.2 goes, then parts that were missing were tried outside of it.

- **Much of the gap was patching.** The plain engine reaches a density of -0.4 to -2.5 (three of four) and a mouth of 12 to 21 dB. What does it: *clip,
  then the mouth, then clip again*. An FX filter with DRIVE at 0.7 to 0.9 is a usable last clip.
- **A second distortion after the mouth** is the best single addition: mouth 19.6 to 25.9 dB on the talker, 11.5 to 18.9 on the robot, density up 5 dB on the hollow
  one. After notches it has to be gentle (Soft Clip, DRIVE 0.2 to 0.3), or it fills the holes again.
- **Resampling**: one round (64 single cycles over one LFO cycle, through a new mouth and clip) beat its source on 34 of 48 random chains. A second round brought nothing dependable.
- **High-pass 24 dB/oct at 100 to 150 Hz as the very last step** keeps the sub's room free but costs 4 to 7 dB of density. Not for every growl.
- **Not worth it now**: a second multiband compressor, filters moved at audio rate, a formant shifter (`Sync Soft` already shifts formants up, by 2^(4 x amount)).
- Undecided, only ears can tell: the disperser.
- `Talkbox` is very dark on "ah"; MIX 0.8 helps.
- Still too thin: the hollow one, almost nothing above 300 Hz.

## Early listening take (`tools/growl/early`, engine from `f8fcc16`)

Three growls, one phrase, to choose a direction from: `listening_set.py ichor_render demos/growls0 tools/growl/early/*.ichor`. Growl alone:

| | dens | mouth | swing | rate | whole sound: sub / pres / air % |
|---|---|---|---|---|---|
| Talking | -2.3 | 16.3 | 22.2 | 1/8T | 35 / 10 / 3 |
| Robot | -3.0 | 13.0 | 19.0 | 1/16T | 38 / 17 / 3 |
| Roar | -3.4 | 10.8 | 18.1 | 1/4T, with a 29 Hz flutter | 35 / 15 / 3 |

- Behind a strong mouth the second distortion brings the presence and air (2.6 to 9.8 % and 0 to 3 % on the talker) and *costs* mouth (25.8 to 16.3). Too
  buzzy or not vocal enough: turn `fx.dist2.drive` down first.
- An EQ high-pass at 100 Hz *before* the clipping keeps the sub's room free without the loss of density that a high-pass at the end has.
- 100 to 300 Hz is thin in all three (0.5 to 4.5 % of the energy). Whether that sounds hollow is a question for Lionel.
- Combs and the flanger ring on after the note, and a distortion behind them lifts that tail: gate it (`env3 -> fx.util.gain`).
- `measure.py`: ringing tails raise `swing`, and `rate` ends at 25 Hz.
- 04 is 02 with the disperser (400 Hz, 16 sections, 23 ms: about one cycle) between the mouth and the second distortion. In the spectrogram every step becomes a line falling
  from 1.5 kHz to 350 Hz. Behind it the distortion gives less presence (16.5 to 9.1 %). On the talker and the roar the same settings hardly changed any number.
- Resampled (two beats, 64 frames), the three come back within 1.5 to 1.8 dB of themselves by `measure.py`'s distance, at a tenth to a fifth of the CPU. That is the
  starting point for a second mouth and clip: `ichor_render --resample`, see docs/WAVETABLES.md.

## Reworked (`tools/growl/next`): more body, no spits

| whole sound | body | mouth | swing | spit | dens | pres / air % |
|---|---|---|---|---|---|---|
| Talking, early > next | -23.6 > -13.0 | 16.3 > 17.8 | 22.0 > 22.6 | 1.1 > 0.7 | -2.4 > -2.2 | 9.8 > 7.8 / 3.0 > 3.0 |
| Robot | -14.9 > -13.9 | 13.0 > 17.2 | 18.8 > 18.3 | 3.6 > 1.1 | -3.5 > -4.0 | 16.5 > 16.8 / 3.0 > 2.5 |
| Roar | -21.2 > -12.5 | 10.9 > 13.9 | 18.1 > 21.5 | 6.7 > 1.8 | -4.7 > -3.7 | 14.9 > 12.5 / 2.7 > 2.9 |

- **Body**: clip > mouth > clip > *a bell at 180 Hz, Q 0.3, +14 to +24 dB* > one soft last clip. Lows lifted *before* a hard clip come out as thin as before, presumably because the loud
  mids own the clipper. A layer on Direct Out also works but costs density, because its peaks add to a flat-topped sound. Use it only when the mouth closes high (the robot's does).
- **Spits**: slow envelopes on the mouth pile up in fast rolls of a mono sound, and level-dependent shapers (Sine Shape, folds) behind a comb burst when a tooth rings up.
- `spit` holds for this phrase, not for every pitch: up to 5 dB in the roar three semitones lower.

## Pairs (v0.2, lines 1.5, 2.3 and 3.2)

**What Lionel said about them (L34, 31 December 2026): two growls inside one hit lost, in all three drops.** A was the pair, B and C each growl alone.

| Drop | A, the pair | What works | Lionel's words, as the commander passed them on |
|---|---|---|---|
| triplets, 145 | Robot and Hydraulic Jaw | B and C, each alone | |
| half-time, 140 | Rust Throat and Robot | B and C, each alone | "either B and C are fine on their own but they don't mix well" |
| aggressive, 150 | Trip Hammer and Bolt Cutter | B and C, each alone | "both B and C work on their own. so maybe have 2 bars with B and then 2 bars with C rather than the current combo of A" |

* What lost is the way they were put together: one hit made of two growls, or one growl taking over inside the hit, with SHARE turning a half of each down. The growls themselves did not: every one of the five was called fine alone.
* So the pairs, and everything that is set for them with SHARE, stay here in `tools/growl/pairs` and do not go into the factory list. The single growls stand there as before; SHARE rests at 0 in them and does nothing.
* **Next try: they take turns by two bars.** `jaw-robot-turns-145.pair`, `rust-robot-turns-140.pair`, `bolt-hammer-turns-150.pair`: the same notes and places, two bars of the one alone, two bars of the other alone, both equally loud (the Robot 0.9 dB softer for it). Nobody has listened to them.

What follows is how the pairs of L34 were made.

In round L25 Lionel wanted three pairs of growls together. Two at full strength on top of each other only get louder and duller, so in `tools/growl/pairs` they share a phrase:

| Pair | Drop | Weight, below 1.3 kHz | Bite, above 700 Hz | Who does what |
|---|---|---|---|---|
| `jaw-robot-145.pair` | triplets, 145 bpm | Dirty Robot | Hydraulic Jaw | the Robot opens the bars, the Jaw takes over inside the hit and chews |
| `rust-robot-140.pair` | half-time, 140 | Dirty Robot | Rust Throat | Rust Throat asks with a long breath, the Robot answers short |
| `bolt-hammer-150.pair`, `-145` | aggressive, 150; for First Sketch, 145 | Trip Hammer | Bolt Cutter | Trip Hammer opens the bars, Bolt Cutter answers |

* Macro 6, SHARE: 0 = the whole growl, for hits of its own; 1 = its part of the sound, for hits that both play. Such a hit measures 0.4 to 1.6 dB louder than a single one, an accent.
* **SHARE turns a growl's other half down, it does not take it away.** The cleanest are the four that keep the bite (some 10 dB less at 200 to 700 Hz, 28 or more below). The Dirty Robot is only 6 to 8 dB lower above 1.3 kHz, so it still
  bites a little under the Jaw and Rust Throat; Junkyard Dog is only 6 dB lower at 200 to 700 Hz. Change from SHARE 0 to 1 over F1, Ab1 and Bb1, dB:

| | 20 to 200 Hz | 200 to 700 | 700 to 1300 | 1.3 to 3 kHz | 3 to 8 | 8 to 20 |
|---|---|---|---|---|---|---|
| **Dirty Robot** (weight) | -0.3 | -0.3 | -1.8 | **-7.9** | **-6.4** | **-7.8** |
| Trip Hammer (weight) | 0 | -0.1 | -1.2 | -6.5 | -19.7 | -34.8 |
| Hydraulic Jaw (bite) | -33.3 | -9.6 | -0.4 | 0 | -0.1 | -0.3 |
| Rust Throat (bite) | -28.2 | -10.7 | -0.4 | 0 | -0.2 | -0.5 |
| Bolt Cutter (bite) | -32.5 | -12.4 | 0 | +0.2 | +0.2 | 0 |
| Yard Dog (bite) | -38.8 | -10.0 | +0.5 | +0.5 | +0.6 | +0.4 |
| **Junkyard Dog** (bite) | -10.7 | **-5.9** | -3.5 | -0.1 | -1.1 | -0.9 |

* `pair.py ICHOR_RENDER play OUT x.pair` writes both together, every part alone and a MIDI file; `look` says who has which band. The notes are those of L25, over the same bass line.
* The patches are factory sounds too. Since 1.3.1 the files in `pairs` are files of their own: they keep the level they had in 1.3.0 (`global.volume`), as strong as the dirty Robot in the drops of L25, because First Sketch, the Sound Design Lab and the `.pair`
  files play them. The factory ones are 3.5 to 4.4 dB lower, at the loudness of the other factory basses (-17.7 LUFS), so that the louder one does not win when somebody steps through the list. Nothing else in the sound differs; whoever changes one changes both.
* They differ from `set2` in three things: no equalizer bump at 115 Hz, a cut below 120 Hz, and the sub on macro 5 (off: a drop has its own).

**Line 1.5: the sub is the bass, nothing extra between 80 and 200 Hz.** Measured without the sub, 80 to 200 Hz against 200 to 2000 Hz. In S6.2 the lean one that won has -10.1 dB, the one with added body -0.6 dB; the dirty Robot has -7.1.

| | dB | |
|---|---|---|
| Junkyard Dog, Rust Throat, Hydraulic Jaw, Trip Hammer, Yard Dog, Bolt Cutter, Dirty Robot | -18.4, -12.4, -11.6, -10.7, -9.5, -8.2, -7.1 | keep it |
| Tunnel Preacher, Sump Growler | -17.4, -6.9 | keep it |
| Steel Tongue, Bent Girder | -5.0, -4.4 | 2 to 3 dB over the Robot. They sound as in S8, where Lionel chose them, and stay so; CHEST at 20 % instead of 50 % would make them as lean as the Robot |
| **Loose Gearbox** | **-1.8** | **breaks it**, a third of its energy lies there. As heard in S8, and it stays so; CHEST at 0 would bring it to -7.2 |

**Decided on 31 December 2026 by the commander:** these three stay as Lionel chose them. The line holds for new sounds.

Concrete Mixer (+0.4) and Turbine Fault (-0.2) have as much, but they are a wobble and a neuro bass, released, and stay as they are.

**Yard Dog, twice anew** (L25: "Yard dog has promise but this current implemetnation doesnt owork"). What was wrong could be measured: a hit came within 1 dB of its loudest only after 112 ms
(Steel Tongue 42), and the mouth took 400 ms to open, so there was no bark in it, only a slow smear. Now:

* `yard-dog`: one bark to a hit. The pitch jumps up and falls back, the mouth goes OO, A, UH within a fifth of a second, then the throat rattles in triplets. Within 1 dB of its loudest after 34 ms, 0.63 dirt in the lab's number (the Robot has 0.63).
* `junkyard-dog`: two barks to a hit, a long and a short one, every other hit a smaller dog, through the Robot's combs and clips. Within 1 dB of its loudest after 44 ms, dirt 0.58.

**Corrected on 31 December 2026:** here and in the notes for 1.3.0 stood "loudest after 36 / 24 ms". That was one note and does not hold in a phrase. Over the 14 hits of the triplet drop of L25 (145 bpm, 207 to 621 ms long; windows of 10 ms; medians):

| ms after the note | the loudest moment | within 1 dB of it | within 3 dB |
|---|---|---|---|
| Yard Dog | 200 | 34 | 14 |
| Junkyard Dog | 95 | 44 | 22 |
| the old Yard Dog | 137 | 112 | 56 |
| dirty Robot | 260 | 217 | 36 |
| Steel Tongue | 175 | 42 | 32 |

Both dogs are nearly at full strength early and then stay level: their loudest moment is one of several equal ones and lies anywhere in the hit (Junkyard Dog 95, 145 or 205 ms, depending on the window). "Early" is true of the start of the bark, not of its loudest point.

Nobody has listened to the pairs or the dogs. In the drops of L25, as strong as the dirty Robot was there, the low end below 80 Hz stays the same within 0.1 dB: `demos/growls3` (not in git).
