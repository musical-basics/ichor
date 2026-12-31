# Keys: what makes them sound struck, and the Strike source

31 December 2026. Lionel about the keys in M4.6 (Square Keys): "this is an awful key sound. this sounds mor elike a square synth or something that's not a real key sound". This page says what was missing,
what was added, and what it was measured against. Nobody has listened to the four new sounds yet; numbers say that something is not wrong in a certain way, not that it is good.

## What was missing

Square Keys is a wavetable with an envelope. Every partial then has the same envelope, the wave repeats exactly, and velocity only turns the volume. Measured on both (middle C, velocity 0.6 unless it says otherwise):

| | Square Keys | Harbour Lamplight (tines) | Tin Roof Sunday (reeds) | Wool and Walnut (felt piano) | Linen Strings (pluck) |
|---|---|---|---|---|---|
| partials 1 to 5 lose, dB a second | 5 4 3 5 7 | 4 11 15 21 32 | 3 7 13 15 21 | 7 9 12 20 18 | 10 18 20 29 31 |
| 20 dB softer after, C3 C4 C5 C6 C7, seconds | more than 6 everywhere | 5.6 3.1 1.8 1.1 0.7 | over 6, 4.7 2.5 1.2 0.6 | 4.2 2.4 1.4 0.9 0.4 | 3.1 1.9 1.1 0.7 0.3 |
| partial 2 against 1 at velocity 0.25, 0.6, 1.0, dB | -27 -26 -25 | -25 -12 0 | -24 -18 -14 | -17 -12 -5 | -8 -7 -7 |
| partial 3 against 1, the same | -11 -11 -11 | -39 -17 -2 | -28 -13 -4 | -22 -16 -14 | -16 -13 -12 |
| from velocity 0.25 to 1.0, LU louder | 4 | 7 | 9 | 10 | 9 |

An oscillator that repeats its wave cannot do this: its partials are whole multiples and share one envelope. So Ichor got one more source.

## Strike

`strike.*` in a patch, off in every older sound. Something is hit once and then rings by itself. Every partial is a resonator with its own frequency, loss and place; three strings to a note give up to 192 of them.

| TYPE | What rings | Partials |
|---|---|---|
| String | one to three stiff strings, a hammer, a soundboard | f(n) = n f sqrt(1 + B n²), B by key |
| Tine | a rod in front of a magnetic pickup, with a tone bar | 1, 7.11, 20.25; the pickup makes the whole multiples |
| Reed | a tongue in front of an electrostatic pickup | 1, 6.7, 18.6; the same |
| Pluck | one to three strings and a finger | as String, a quarter of the stiffness |

* **The blow** is a push of a certain length: 4 ms in the bass, under 1 ms at the top, longer for soft felt. What the push is too slow for, it does not excite: that is why HARD changes the colour. Its loudness is evened out, so loudness stays with velocity and LEVEL.
* **Every partial dies at its own speed**, high keys sooner than low ones. RING stretches all of it, DAMP only the high partials. Two or three strings start together, lose their sound quickly, and keep a quieter rest that rings about four times as long; BEAT puts them out of tune with each other.
* **The pickup** (BITE, AIM) hears how fast the metal moves and how steep the field is where it moves. A soft note stays near its fundamental, a hard one growls. AIM 0 points at the middle, and the octave stands out.
* **KNOCK** is the wood and the key bed: ten damped tones that follow the key, set off by the same push and a little noise, once more and softer when the damper falls.
* **The damper** takes the high partials first; half a second in the bass, none above G6 for String. DAMPER stretches it. `env1.release` must be long enough to let it be heard.
* **HALO:** while the pedal is down, every partial also pushes one of a string that nobody struck.
* **In Mono** what still rings goes on at the new key. Where each partial stands left and right, and how the pickup is aimed, belongs to the new key: it gets there within 8 ms, and partials the new key does not have fade within some milliseconds (up to 1.3.0 both happened from one sample to the next and clicked).
* **Peaks:** a reed close to its pickup makes peaks faster than the limiter. What leaves a Reed above 1.55 is bent and stays below 1.75, so a single note comes out below -1 dBFS at the volume a new sound has.
* HARD, WHERE, STRETCH, STRINGS, BEAT, BITE and AIM are read when the key goes down; RING, DAMP, DAMPER, HALO, KNOCK, LEVEL, PAN and WIDTH work while the note sounds.

Eight held bass strings with the pedal down take 4 % of one core (M-series), one blow 11 microseconds.

In Stage: [Strike](layouts/4-stage-strike.png). The picture there is middle C at the present settings: every partial a line at its pitch that fades as the partial does.

## Measured against published numbers

`tests/test_strike.cpp` holds the engine to these, so they cannot drift.

| | Published | Strike |
|---|---|---|
| Stiffness B, grand piano, C1, C2, E2, A2, C3 [1] | 3.19, 1.30, 1.08, 1.11, 1.29 · 10⁻⁴ | 3.19, 1.26, 1.10, 1.06, 1.28 · 10⁻⁴ |
| the same, E3 [1] | 1.10 · 10⁻⁴ | 1.56 · 10⁻⁴ |
| upright, key 59 and the highest [2] | 1.67 · 10⁻³, 0.024 | 1.61 · 10⁻³, 0.023 (set; two partials are too few to measure it) |
| E flat 4 at first, and later [3] | 8 dB a second, then less than a quarter of it | 7.9, then 2.7 (a third) |
| 20 dB softer after: C3; C4 to A4 [4] | 3.8 s; 0.7 to 3.5 s, no two keys alike | 3.8 s; 2.2 to 1.6 s |
| Hammer on the string, medium hard [5] | 4 ms in the bass, under 1 ms at the top | 3.9 ms at C2, 0.3 ms at the highest key |
| Q of Rhodes tines, E flat 2 to E flat 6 [6] | 949, 731, 1520, 2175, 1761 | 942, 1118, 1327, 1580, 1881 |
| Overtones of a tine [7] | 7.11, 20.25 | the same |
| Q of Wurlitzer reeds [8] | 1025 to 2874, on average 1636 | 1636 at every key |

[1] Anderson and Strong 2005, [physics.byu.edu/docs/publication/1516](https://physics.byu.edu/docs/publication/1516). [2] Fletcher 1964, [physics.byu.edu/docs/publication/1501](https://physics.byu.edu/docs/publication/1501).
[3] Weinreich, [speech.kth.se/music/5_lectures/weinreic/motion.html](https://www.speech.kth.se/music/5_lectures/weinreic/motion.html). [4] Wogram, [speech.kth.se/music/5_lectures/wogram/decay.html](https://www.speech.kth.se/music/5_lectures/wogram/decay.html).
[5] Askenfelt and Jansson, [speech.kth.se/music/5_lectures/askenflt/stricont.html](https://www.speech.kth.se/music/5_lectures/askenflt/stricont.html). [6] Shear 2011, [thesis, UC Santa Barbara](https://www.mat.ucsb.edu/Masters/GregShearMasters2011_12_5.pdf).
[7] Gabrielli and others, JASA 2020, as quoted in a thesis from Aalborg; the paper itself was not read. [8] Notes of the OpenWurli project, taken from recordings of a 200A; not a paper.

What was chosen and not measured: how much of each overtone the blow gives a tine or reed, the ten tones of the knock, the unevenness of the soundboard, how fast the dampers work. No samples and nobody else's presets were used.

## The four sounds

`Presets/Factory/Synth`: Harbour Lamplight, Tin Roof Sunday, Wool and Walnut, Linen Strings. Four macros each, the wheel, and velocity on the blow. `demos/keys-1` (not in git) plays them against Square Keys in quiet verses.

## Still missing

* It is no concert grand. For a real piano the plan (2.6) has the CFX; Wool and Walnut is for the felt sound only.
* With the pedal down only the note's own partials find answering strings. In a real piano all free strings answer, and to the noise of the blow, too.
* No half pedal, no soft pedal (one string left out), no strings of other keys that are held down silently.
* The two ways in which a string can swing are one here; a real string turns, and its two decays belong to that.
