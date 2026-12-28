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
