# Synths that are not growls

Sounds that were made for one place in a piece. The text files are the sounds as they were rendered, with their level; whoever has one in a song reads it here. The factory list has copies of the ones that won (last table), at the level of the older factory sounds.

## What Lionel took (L37, 31 December 2026)

| Place | Taken | Lionel's words, as the commander passed them on |
|---|---|---|
| 1 pad under the robot in the break | A, `pad-warm` | |
| 2 sub of the first drop | C, the sub as it is | "C but with the overtones turne ddown slightly" |
| 3 melody in a drop, C4.1 A | A, `lead-soaring`, over the trumpet | |
| 4 second build | A, `pulse-pluck` | "A is more interesting but B is also a nice effect... maybe have B start from 0 and end at current volume by the end of the buildup" |

C of place 2 has no overtones (the second one lies 86 dB below the fundamental). We read the sentence as: the sub of C, with the overtones of B beside it, turned down slightly. **That is our reading; Lionel has not confirmed it.** `demos/song-v0.3` asks: C as it is, A slightly turned down, B much further.

## For First Sketch v0.3

Everything is measured in the song of L37 (`Songs` at `9e02853`, v0.2 with the synth strings in the break). Faders in dB.

| What | Sound | Where and how loud |
|---|---|---|
| **Pad** | `pad-warm.ichor` | the notes of the track Strings in bars 17 to 20. As loud as the synth strings at the same place: their fader + 2.54 dB. In L37 all three were 6 dB louder than in the song: +0.54; at the song's own level it is -5.46 |
| **Sub, first choice** | `sub-little.ichor` | in the place of the sub's sound, fader as it is (+5). Fundamental, phase and holes are those of the old sub (the fundamental is 1 dB softer); the overtones lie 1 to 5 dB below those of L37.2 B |
| **Sub, second step** | `sub-hint.ichor` | the same with the overtones 6 dB lower again |
| **Pluck** | `pulse-pluck.ichor` | bars 49 to 52, 56 sixteenths (`run` in `make.py`); group Orchestra, hall -16, fader +3.58 |
| **Gated chords** | `pulse-gate.ichor` | the same bars, four chords (`held` in `make.py`); hall -16, fader from nothing to +3.88 at beat 14, where the music stops for the breath before the drop |
| **Top line of the finale, a proposal** | `lead-soaring-bite.ichor` | offer (h), bars 98 to 102, in the place of `lead-soaring`, same fader (-2). In the song the whole mix is as loud, and differs by 0.2 dB at most in any band: at 15 % the sync is a small thing in a full finale |

**How the chords rise.** The *gain* goes up by the same step every beat (a fourteenth of the full strength; -23, -17, -13 … 0 dB). Then they can be heard from the second bar on (-31 dB there, the pluck -21) and arrive exactly at the strength of L37.4 B. Vessel draws its fader by the cube, so a straight line
in the automation from 0 to the top keeps them 18 dB down in the middle and brings them in only in the last bar. `rise()` in `song_v03.py` writes the points. With both, the robot stands as clear as with the pluck alone (0.81 and 0.82; without either 0.88).

## In the factory list since 1.4.0

The same sounds, scaled by their output level only, at the level of the older ones of their kind.

| Here | There | Level against here |
|---|---|---|
| `pad-warm` | Pad, Banked Coals | +1.0 dB; -19.2 LUFS (older pads: -19.1 in the middle) |
| `lead-soaring` | Lead, Kite String | +0.5 dB; -17.9 (-17.9) |
| `pulse-pluck` | Synth, Struck Flint | +2.0 dB; -22.7. Short plucks measure less for the same peak: the older ones -20.4 to -22.7 |
| `pulse-gate` | Pad, Shutter Light; not taken, so not in the release: `Presets/NotReleased/Pad` | +2.5 dB; -20.0, as the softest older pads, because its accents stand out. CHOP is mended there: below 100 % it made the sound up to 11 dB louder |

## Who leads in a drop (`demos/synths-2`)

One melody, one beat, three leads, equally loud and even from note to note (within 2 dB). C is the saw lead that won in L37.3. A is the synced lead of M4.5 and M5.4, its tone as wide open as it was taken there. B is new, `lead-whistle`: round and pure.

| | Beat | Tune |
|---|---|---|
| 1 | brass and timpani at 104, as heard in S5.2 B | t15 |
| 2 | fast, 174, everybody on the last chord, as in C4.3 A | t13, an octave higher than the horns had it |
| 3 | backbeat with strings at 112, as in C4.2 B. In C4 this beat was called one that builds, not a drop | t14, half a beat early as it was taken |

### What Lionel mixed (L40, 31 December 2026)

The Listening Room now has a slider that plays two sides at once, each with its share. Lionel's mixes, as the commander passed them on:

| | |
|---|---|
| 1, brass and timpani | open, the commander is asking |
| 2, fast, with a last chord | "20 % A + 80 % C" |
| 3, slower, with strings | "10 % A + 90 % C" |

**One lead made of it: `lead-soaring-bite.ichor`**, **Fighting Kite** (0.5 dB louder there, as with Kite String); nobody has judged it as one sound, so it is not in the release: `Presets/NotReleased/Lead`. The saw of C with the sync of A under it, macro 5 BITE is the share and stands at 0.15, between the two answers.

* **How the player mixes** (`Wiki/Listen/mix.js`): 20 % means the file of A times 0.2 plus the file of C times 0.8, amplitudes that add up to 1. What differs loses a little energy that way; the player gives it back moment by moment, to the whole mix. BITE follows the same law, and a curve
  on the volume does what the player's correction does. At 15 % of the slider the sync stands 15.0 to 15.1 dB below the saw in the three places of L40, in the sound 15.2 to 15.4 dB.
* **Two leads in one sound.** Both use all three oscillators, and there are only three. So the saw's deep octave moved to SUB (shape Saw, the same spectrum within 0.3 dB of level), and the sync got oscillator C: two voices left and right, a filter of its own, past the main filter.
* **What of A is not in it:** its steady square and its clipping. At 15 % everything A has between 200 Hz and 1.4 kHz lies 18 dB or more under the saw at the same pitch. Echo, hall and the round top are those of the saw, for both.
* The wheel that opened and closed A's tone in L40 is an envelope here, one for every note. That needs Mono instead of Legato; the saw's vibrato runs on from note to note all the same.

Measured, over ten starts of the three tunes of L40, because the free phases alone move the saw by 0.3 to 0.5 dB:

| | |
|---|---|
| loudness against the soaring saw, BITE 0.15 | +0.1, +0.4, -0.1 dB (1, 2, 3); in the factory phrase -0.2 |
| BITE from 0 to 1 | within 0.6 dB in the tunes, within 0.9 dB from C3 to C6; above C6 up to 5 dB softer, because the round top cuts the sync |
| what the sync adds from 1.4 to 8 kHz at 0.15 | 0.3 to 0.9 dB; on the slider 0.1 to 1.2. Above 11 kHz about half as much as there |

`--check` calls it and Kite String near-duplicates (0.9 dB apart). That is so on purpose: with BITE at 0 it is Kite String, within 0.6 dB in every band up to 8 kHz.

## Programs

* `make.py`: the four places of L37 (`demos/synths-1`), each with one track exchanged. `song_v03.py`: sub and build for v0.3 (`demos/song-v0.3`).
* `song_top.py`: offer (h) of First Sketch v0.3, bars 98 to 102, with the trumpets, the soaring saw and `lead-soaring-bite` (`demos/song-top-line`).
* `lead_parts.py` and `leads.py`: three melodies in three beats, each with three leads (`demos/synths-2`), material for a round "who leads in a drop".

Neither the demos nor anything they are made from is in git. They write to `SYN_WORK`, read the recordings of the song's worker, and change nothing of others.
