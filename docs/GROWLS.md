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

Nobody here can listen. `tools/growl/measure.py` (numpy) reads a WAV **without drums**:

| column | what | the two rejected ones | aim | how sure |
|---|---|---|---|---|
| pres% | energy 2 to 5 kHz, whole sound | 8.7 / 0.6 | 8 to 18 | published figure for commercial tracks |
| air% | energy above 5 kHz | 0.2 / 0.0 | 2 to 6 | the same |
| crest | peak over average in 20 ms, growl alone, dB | 10.4 / 9.2 | 4 to 7 | follows from steps 3 to 5 |
| flux | how much the colour changes in 20 ms, dB | 5.2 / 2.5 | 6 or more | guess |
| reach | how far the strongest resonance travels, octaves | 1.9 / 0.6 | 2 or more for talkers | from the vowel table |
| speed | how far in 100 ms, octaves | 1.4 / 0.5 | 1.5 or more | guess |
| holes | moving notches at a time | 0.1 / 0.6 | 1 or more for hollow and comb types | guess |
| rate | fastest strong movement | 1/8 | at least one with 1/8T, one with 1/16 or faster | write-ups |
| sub%, side% | sub share, width of the growl | 36, 2 to 6 | sub 25 to 50, side under 10 | write-ups |

A number in range proves nothing about whether a growl is good, only that it is not wrong in that way. Say so in reports.
