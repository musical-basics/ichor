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

**How the chords rise.** The *gain* goes up by the same step every beat (a fourteenth of the full strength; -23, -17, -13 … 0 dB). Then they can be heard from the second bar on (-31 dB there, the pluck -21) and arrive exactly at the strength of L37.4 B. Vessel draws its fader by the cube, so a straight line
in the automation from 0 to the top keeps them 18 dB down in the middle and brings them in only in the last bar. `rise()` in `song_v03.py` writes the points. With both, the robot stands as clear as with the pluck alone (0.81 and 0.82; without either 0.88).

## Programs

* `make.py`: the four places of L37 (`demos/synths-1`), each with one track exchanged. `song_v03.py`: sub and build for v0.3 (`demos/song-v0.3`).
* `lead_parts.py` and `leads.py`: three melodies in three beats, each with three leads (`demos/synths-2`), material for a round "who leads in a drop".

Neither the demos nor anything they are made from is in git. They write to `SYN_WORK`, read the recordings of the song's worker, and change nothing of others.
