# S17, pairs 1 to 3, and two sounds for pair 5

Made for `Labs/V0.3-MORE-TESTS.md`, after `Labs/USEFULNESS.md`. Ichor 1.3.1 (release). The programs are here, the sounds are not in git: `Labs/storage/sound-tests/s17/`. What the sides are and what was measured stands in the `takes.json` beside each pair, written by the program.

| | Program | The music |
|---|---|---|
| 1 | `thick.py OUT [PARTS]` | the half-time drop of C4.1 A with the lead of L37.3 A; PARTS from `../stems_d.py` |
| 2 | `begins.py OUT [PARTS]` | the beat that builds of C4.2 B, its strings exchanged for the pad of L37.1; PARTS from `../lead_parts.py` |
| 3 | `brass.py OUT PARTS` | the drop of M6.1 C; PARTS from `drop_parts.py`, the brass played by Orpheus 0.2.3. `stab.ichor` is the synthesizer |
| 5 | `sources.py OUT` | `air.ichor` and `drone.ichor`, 20 s each; the Styx worker makes the pair. Since 1.4.0 the air is the factory pad Bed of Air, 9.4 dB louder and with LEVEL, BRIGHT, MOVE and HALL, otherwise the same |

* **What is the same is the same to the sample.** Every program stops if two sides differ in a setting that does not belong to the one thing, if they are not equally long, or if a true peak is above -1 dB. C at -18 LUFS; in pair 1 all three files have one gain, in pair 3 it comes out as one, in pair 2 the gains differ by 0.3 dB.
* **Chance:** a synthesizer's free phases are others at another place in the song. The take that is given is always the first; eight or twelve more places show how far two takes of one side lie apart.
* `common.py` has what they share: `setting()` changes lines of a sound, `differ()` lists them, `play()` and `takes()` render, `deliver()` writes the three files and `takes.json`.
