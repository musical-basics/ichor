# Modulation effects: notes for preset designers

Values are plain values (Hz, seconds, 0..1), as shown in the UI. All parameters can be modulated without clicks.
MIX 0 is bit-identical to the input. Unless noted, MIX 0.5 is the strongest setting and MIX 1 is the wet signal alone.
Level stays within about 2.5 dB of dry over the whole MIX range, also with high FEED.

SYNC on: DIV is the length of one LFO cycle, and while the host plays the phase follows the song position, so every bounce
is the same. SYNC off, or host stopped: the LFO runs freely. STEREO moves the right LFO by up to half a cycle.

## Hyper / Dimension (`fx.hyper`)
* DETUNE: peak detune per voice, about 1 / 4 / 16 / 36 cents at 0.1 / 0.3 / 0.6 / 1 with RATE 0.8. Slow rates detune less
  (at RATE 0.2 the maximum is about 15 cents).
* DIM MIX adds side signal only: the mono sum does not change, and left and right stay equally loud at any pitch. It needs MIX above 0.12 to be at full strength.
* Supersaw glue: MIX 0.4, RATE 0.8, DETUNE 0.35, VOICES 6. Huge lead: MIX 0.6, RATE 1.5, DETUNE 0.6, VOICES 8, DIM MIX 0.5.
* Widener with little movement: MIX 0.15, VOICES 1, DETUNE 0, DIM SIZE 0.3, DIM MIX 0.6.

## Flanger (`fx.flanger`)
* DELAY is the centre, DEPTH sweeps up to two octaves either side (1 = a quarter to four times DELAY).
  FEED + is a full, resonant comb, FEED - is hollow (odd harmonics).
* Jet: RATE 0.1, DEPTH 0.8, DELAY 0.002, FEED 0.85, STEREO 0.3. Subtle: RATE 0.25, DEPTH 0.4, DELAY 0.003, FEED 0.2, MIX 0.35.
* Metallic resonator: DEPTH 0, FEED 0.95, map a macro or envelope to DELAY (0.0005 to 0.006). Hollow tube: FEED -0.8.

## Phaser (`fx.phaser`)
* STAGES gives half as many notches (2 to 12 stages: 1, 2, 3, 4, 6). DEPTH 1 sweeps FREQ by 2.5 octaves either way.
* Warm pad: 4 stages, RATE 0.15, DEPTH 0.5, FREQ 600, FEED 0.3. Liquid: 12 stages, RATE 0.3, DEPTH 0.6, FEED 0.75, STEREO 0.4.
* Vocal riser: DEPTH 0, 8 stages, FEED 0.85, automate FREQ from 150 to 6000. FEED - puts the peaks between those of FEED +.

## Chorus (`fx.chorus`)
* DELAY 1 and DELAY 2 are the two taps of each channel. Keep them apart by a few ms. DEPTH is up to 5 ms of movement,
  reduced automatically at fast rates so that the pitch never goes seasick.
* Classic: defaults with TONE 9000. Lush pad: RATE 0.3, DEPTH 0.7, DELAY 0.012 / 0.019, FEED 0.2, MIX 0.5.
* Dark ensemble: TONE 3500, FEED 0.35, DEPTH 0.6. Short metallic doubling: DELAY 0.002 / 0.005, FEED 0.7, DEPTH 0.2.
* Vibrato-like: MIX 1, RATE 5, DEPTH 0.3.

## Tremolo / Gate (`fx.trem`), MIX defaults to 1
* Tremolo: SHAPE 0 is a sine, 1 a square with soft 3.5 ms edges. A cycle starts at full level. STEREO 1 = left/right ping-pong.
* Auto-Pan: constant power, starts in the centre. Leave STEREO at 0 (at 1 both sides move together, i.e. tremolo).
* Trance Gate: **DIV (or RATE) is one step**, a pattern is 16 steps locked to the song position. Use DIV 1/16 for one bar.
  The default 1/8 gives two bars. DEPTH 1 closes the gate completely. STEREO 1 opens the right side where the left is closed.
  SHAPE picks the pattern; values in between blend two neighbours into ghost steps:

| SHAPE | pattern | |
|---|---|---|
| 0.0 | `XXXX XXXX XXXX XXXX` | straight chop, half-length steps |
| 0.2 | `.XXX .XXX .XXX .XXX` | off-beat pump, tied |
| 0.4 | `X.XX X.XX X.XX X.XX` | gallop |
| 0.6 | `X.XX .XX. X.XX .XX.` | classic trance |
| 0.8 | `X..X ..X. X..X ..X.` | tresillo 3-3-2 |
| 1.0 | `Xo.X o.Xo .XoX .XoX` | syncopated with accents (o = softer) |

## Freq Shifter (`fx.shift`)
* Freq Shift moves every partial by the same number of Hz, so it turns harmonic sounds inharmonic. STEREO turns the right
  shift round: 0.5 leaves the right side unshifted, 1 shifts it by -FREQ.
* Slow barber pole: FREQ 0.1 to 1 (endless rise) or negative (endless fall), FEED 0.6 to 0.8, MIX 0.5, STEREO 0 or 1.
* Wide drift: FREQ 1.5, STEREO 1, MIX 0.4. Clang: FREQ 80 to 400, MIX 1. Dissonant sweep: an LFO on FREQ.
* Ring Mod: FREQ is the carrier, sign ignored. Below 20 Hz it is a deep tremolo. FEED makes the carrier brighter. STEREO
  moves the right carrier by 90 degrees (wide, rotating at low FREQ).

## Disperser (`fx.disp`), MIX defaults to 1
All figures are measured, nothing here has been judged by ear. At MIX 1 the spectrum of a steady sound does not change at all (flat
within 0.0001 dB). What changes is *when* each frequency arrives: the highs at once, the range up to FREQ late.

* AMOUNT: 128 x AMOUNT², rounded, is the number of all-pass sections. 0.15 = 3, 0.2 = 5, 0.25 = 8, 0.3 = 12, 0.5 = 32, 0.7 = 63, 1 = 128.
* The delay at FREQ is sections x 0.64 x Q / FREQ seconds. PINCH sets Q: 0 = 0.35, 0.3 = 0.9, 0.5 = 1.7, 0.8 = 4.2, 1 = 7.9. Twice the
  FREQ is half the delay. At PINCH 0.3 everything below FREQ is late, at 0.8 almost only FREQ itself.
* **Bass zap on a 43 Hz saw** (one cycle is 23 ms): FREQ 150, AMOUNT 0.2, PINCH 0.3. 1.4 kHz arrives after 0.1 ms, 690 Hz after 0.6,
  344 Hz after 3, 130 Hz after 21: one downward chirp that just fills the cycle. AMOUNT 0.15 (12 ms) is over in half a cycle.
  From 0.3 up (50 ms) the chirps of two or more cycles overlap and the attack of a note smears. Higher and brighter: FREQ 300, AMOUNT 0.3 (23 ms).
* **Singing pinch**: PINCH 0.8, AMOUNT 0.25, FREQ on a harmonic (172 Hz is the fourth of 43 Hz). That harmonic is 126 ms late, its
  neighbours 25 ms or less, and it rings on after the note: 118 ms to -20 dB, against 34 ms at PINCH 0.3. A steady tone does not show it,
  only onsets, FM and pitch movement do. FREQ does not follow the keyboard by itself: route Note to it.
* **Notches at MIX 0.5**: as many as sections, 0 dB between them, highs untouched. FREQ 150, AMOUNT 0.2: 40, 101, 150, 223, 558 Hz.
  FREQ 400, AMOUNT 0.3: twelve from 46 Hz to 3.4 kHz. The same with PINCH 0.8: ten of the twelve between 300 and 530 Hz. A FREQ LFO moves them all.
  A 43 Hz saw loses 2.6 dB at MIX 0.5, because its lowest harmonics fall into notches.
* **LFO on FREQ**, 1/32 at 150 bpm over five octaves: no clicks, no gain on average (+-1 dB), but single cycles swing between about -11 and
  +7.5 dB and peaks rise by up to 9 dB, since late and early sound pile up. A clipper or compressor behind it evens that out.
* **LFO on AMOUNT**: single cycles stay within -4 and +2 dB with a sine or steps, -7 and +4 dB with a ramp. It travels at most 2000 sections per
  second, so a jump from 0 to 1 takes 64 ms. The first upward jump after two seconds of rest starts with an empty chain: 0 to 0.5
  drops the bass by 10 dB for about 90 ms, 0 to 0.2 by less than 1 dB.
* Peaks rise at rest too (a 43 Hz saw by 1 to 4 dB), so a distortion after the disperser bites differently than before it.
* Extremes ring for long: FREQ 150, AMOUNT 1, PINCH 1 needs 4.5 s to die away, with PINCH 0.3 it is 0.6 s.
