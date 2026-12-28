# Filter types: what the knobs do

The same 24 types run in each oscillator's filter, the main filter and the FX filter.

**CUTOFF** is a frequency in Hz (after keytracking and modulation). For anything that rings, it is the pitch of the ring:
set KEY to 100 % and Ladder, Diode Acid, Grit, Comb + and Comb - play in tune.
**DRIVE** saturates the signal *before* the filter, level-matched for a normal oscillator level. 0 is exactly clean. Around 0.25 is
warmth, 0.5 is thick, 1 is close to a square wave. It flattens dynamics and tames resonance on the clean types.
**MIX** is dry/wet, phase-aligned. 0 is the untouched input. Try 0.5 with Comb, Vowel, Talkbox, Ring Mod (gives AM).
**RES** lowers the passband a little as it rises on most types, so sweeping it does not jump in level. Loud ringing is
soft-limited inside the filter at every setting.

| Type | RES | VAR (0 = neutral) | DRIVE, character |
|---|---|---|---|
| LP 6 | small bump to a whistle, slope stays 6 dB/oct | FAT: up to +8 dB tilt towards the lows (below 130 Hz) | clean; keeps air, good for opening pads |
| LP 12 | Q 0.7 to 20 | FAT | clean all-rounder |
| LP 24 | Q 0.7 to 18, sharper corner | FAT | clean and steep; subs, plucks |
| HP 12 | Q 0.7 to 20 | stereo split: left cutoff down, right up, 0.75 oct each at 1 | clean |
| HP 24 | Q 0.7 to 18 | stereo split | clean and steep; risers |
| BP 12 | narrower and louder at the centre | stereo split | clean; radio, percussion |
| BP 24 | narrower and louder, steeper skirts | stereo split | whistly at high RES |
| Notch | narrower notch (0 = wide, most audible) | stereo split, good for slow widening | clean |
| Peak | bell boost, 0 = flat, 1 = +24 dB and narrower | stereo split | drive goes in before the boost |
| Ladder 12 | sings from about 0.9 | bass return: 0 = classic thinning, 1 = no bass loss | transistor saturation in every stage; brassy |
| Ladder 24 | sings from about 0.9 | bass return | the fat classic. For bass at high RES use VAR 0.4 to 0.8 |
| Diode Acid | squelch; sings from about 0.9 | bass return (some is always on) | input pair clips the resonance, rubbery. Lines: RES 0.75 to 0.9, short CUTOFF envelope, DRIVE 0.2 to 0.5 |
| Grit LP | screams from about 0.8, from 0.5 with DRIVE at 1 | FAT | DRIVE also pushes the resonance into its clipping diodes; dirty leads and basses |
| Grit HP | same | stereo split | aggressive high-pass, good on noise and drums |
| SVF Morph | Q 0.7 to 20 | LP (0), BP (0.5), HP (1) | clean; modulate VAR |
| Dual Notch | narrower notches | spacing: 0 = both at CUTOFF, 1 = 2 octaves either side | static phaser; modulate CUTOFF |
| Comb + | feedback: hollow to plucked string | damping: 0 = bright metal, 1 = dull string | all harmonics of CUTOFF |
| Comb - | feedback | damping | odd harmonics only (clarinet, pipe), same pitch as Comb + |
| Flange | feedback | damping | first notch at CUTOFF, lows kept out of the feedback. LFO on CUTOFF, 200 Hz to 5 kHz |
| Phaser 8 | feedback: peaks between the 4 notches | spread: notches move apart, up to about 6 octaves | centred on CUTOFF |
| Vowel | formant sharpness | A, E, I, O, U at 0, .25, .5, .75, 1 | CUTOFF = throat size. 1 kHz is a natural male voice, half an octave shift per octave |
| Talkbox | formant sharpness, Q 5 to 25 | oo, oh, ah, eh, ee at 0, .25, .5, .75, 1 | two formants only. DRIVE 0.4+ on the source makes it speak; centre CUTOFF 1 kHz |
| Downsample | digital ring at half the reduced rate | bit depth: 0 = off, 0.5 = about 7 bits, 1 = 2 bits (gates quiet signals) | CUTOFF is the new sample rate |
| Ring Mod | feedback into the carrier phase: clean to snarling | carrier from sine to square | CUTOFF is the carrier frequency; keytrack it for tuned sidebands |

Notes
* Diode Acid with RES near 0 is opened up on purpose (its natural response is very dark); the corner settles onto CUTOFF as RES rises.
* A ladder, diode or Grit filter past its singing point makes sound without any oscillator. In low registers it takes up to a second to build.
* Comb - tops out where its delay reaches two samples: about 11 kHz at 44.1 kHz.
* The filter curve (`filterMagnitudeDb`) is the real small-signal response, so it includes the level DRIVE adds to quiet signals (+10 dB at 1).
  Pass `drive = 0` for a curve that ignores it. Downsample shows the baseband only, and Ring Mod is schematic: sideband level with a marker at the carrier.
