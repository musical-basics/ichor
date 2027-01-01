# Drive, dynamics and tone effects: notes for preset design

Levels below assume the usual rack input: one voice peaks near -8 dBFS, a chord near -4 dBFS.
MIX 0 is always the untouched input. In Distortion and the multiband compressor the dry path is phase aligned with the wet one,
so partial MIX does not hollow out the sound. The settings are derived from measurements, not from listening: treat them as
starting points.

## Distortion (`fx.dist.*`, and a second one: `fx.dist2.*`)

DRIVE is level matched: at normal input levels loudness stays within about 5 dB of the dry sound (usually 2 dB) from 0 to
100 %. Very spiky waves can gain up to 9 dB. Quiet input is still pushed up at high DRIVE (up to +14 dB for a part 12 dB softer), so distortion also evens out dynamics.

BIAS shifts the wave off centre: it adds even harmonics to the symmetric modes and turns squares into pulses. It follows the
input level, and DC is removed. In the fold modes it moves the fold point; +/-100 % turns them into octave-up generators.

FILTER `Pre` filters what gets distorted (band-pass sweep into Hard Clip = talking lead). `Post` tames the result.
LP-BP-HP: 0 % low-pass, 50 % band-pass, 100 % high-pass. Q: 0.5 to 10. OUT only affects the wet signal.

| Mode | Character | Useful settings |
|---|---|---|
| Tube | Warm, 2nd and 3rd together, rounded top, thickens with level | DRIVE 15-40 % on keys, pads, bass; 70 %+ for amp-like leads |
| Soft Clip | Smooth odd harmonics, neutral saturation | 10-35 % as glue on anything |
| Hard Clip | Flat-topped, bright odd harmonics; clean below the ceiling at DRIVE 0 | 30-60 % for hard bass; add BIAS 20 % for edge |
| Diode 1 | Compressive curve that never flattens; keeps dynamics, gentle at any DRIVE | 40-100 %, the safest mode on chords |
| Diode 2 | Crossover gap that widens with DRIVE; sputtery, buzzy, thin in the middle | 30-60 % on mono bass; 100 % is a three-level pulse |
| Linear Fold | Triangle folds, metallic and hollow, sweeps like a filter | modulate DRIVE 10-70 % with an envelope or LFO |
| Sine Fold | Rounder folds, FM-like, fundamental comes and goes | DRIVE 20-60 % on sine or triangle; modulate it |
| Zero-Square | Follows the input level: clean, then a square, then a hollow buzz with inverted peaks | 40 % for chip tones that keep dynamics, 80 %+ for buzz |
| Rectify | Octave up by 50 %, two octaves by 100 %; loses the fundamental | 50 % on mono leads; MIX 40-60 % to keep the root; BIAS brings it back |
| Asym | One side clipped early: strong 2nd, reedy, pulse-like | 25-60 % for brass, reed and nasal bass |
| Tape | Hysteresis, highs saturate first, bump near 75 Hz, top rolls off as DRIVE rises | 20-50 % on pads and drums; 80 %+ for lo-fi |
| Fuzz | Very high gain, scooped mids, gates as notes die away | any DRIVE is dirty; play short or monophonic parts |
| Sine Shape | Keeps the fundamental and adds a glassy ripple of high partials, brighter when louder | 30-70 % on plain waves, bells, FM basses |
| Exciter | Lows untouched, new harmonics above about 4 kHz (DRIVE 0) down to 1.3 kHz (100 %) | 20-50 % for air on dull pads; needs some top end to work on |

KEEP LOW (`fx.dist.keep`, `fx.dist2.keep`, since 1.4.0; 20 Hz is off): what lies below the line stays as it is, in level and in phase, whatever DRIVE, BIAS, MODE and OUT do. Unlike KEEP LOW of the Grinder
below, the low tone still drives the shaper; only what the shaper changes below the line is thrown away. So a plain sine under the line gets its new partials, and they alone are heard above it; OUT sets how loud they are.
Measured with sines of 41 to 65 Hz and the line at 150 Hz, all modes, DRIVE 0 to 1: level within 0.01 dB, phase within 0.1 degrees. Put the line between the lowest partial and the second one (an octave below it 48 dB of the
change are gone, at two thirds of it 28); it can follow the key ([PATCH_FORMAT.md](PATCH_FORMAT.md)), as in Plain Sub. In Rectify and the folds the tone comes back that they would take away. It costs 0.4 to 0.6 % of a core on top of the 0.2 to 0.4 % of the distortion.

Mode changes fade over about 18 ms. Audio-rate mode modulation will not work; stepped mode LFOs will.

## Mouth (`fx.mouth.*`, since 1.2.0)

Five peaks where a mouth puts them, plus the chest below 170 Hz. Up to eight shapes stand in an order of your own (`shape1` .. `shape8`, the first `count` are used).

* MOVE (`clock`): `Position`: POSITION travels through the order by hand or by the matrix. `Hits`: every hit takes the next shape. `Note`, `Note Once`, `Song`: a new shape every
  STEP, from the start of the note or with the song. POSITION is added in all of them. RESTART: as for step patterns ([PATCH_FORMAT.md](PATCH_FORMAT.md)).
* GLIDE: the part of a step (with `Hits`: of STEP) that goes by on the way to the next shape. 0 jumps within a few milliseconds, 1 never stands still.
* Shapes: `M OO UH OH AW AH A EH IH EE ER TEETH`. Dark to bright, more or less in this order. The first three peaks of the vowels are averages of men's voices from Peterson and Barney
  (1952, JASA 24); the upper two, all levels and widths, M and TEETH are ours. All shapes are equally loud on a clipped sawtooth within 2 dB, only M is 4 dB quieter.
* THROAT moves all peaks together, in semitones: down is a bigger animal. SHARP: 0 a hint of a vowel, 1 whistling peaks. DRIVE distorts before the filter: a mouth only shapes what is there.
  BODY: how much of the chest comes through; at 0 the sound is thin.
* It costs 0.1 % of a core. Everything after it brightens or flattens the vowel: put the Grinder behind it for teeth, in front of it for clear words.

## Grinder (`fx.grind.*`, since 1.2.0)

Three stages of dirt in a row, each with a mode from the table above or Off, and between two of them a filter and a compressor in three bands (up to 240 Hz, up to 2.4 kHz, above).

* The filter (Peak, Band, Notch, Low, High) decides what the next stage bites on. Move FREQ, not the drives: that is what makes dirt talk. SPREAD puts the second filter so many semitones
  above or below the first. A stage that is Off leaves out the filter in front of it.
* UP lifts what is quiet, DOWN presses what is loud, both between the stages. A sound with 32 dB between loud and quiet parts comes out with 20 (UP 1), 22 (DOWN 1) or 10 (both). TIME: long
  breathes, short chews. TILT: high band up, low band down, or the other way round.
* KEEP LOW: everything below goes past all of it, so a bass keeps its weight and its phase. Nothing of it is driven either, so a plain sine below the line gets no dirt here; KEEP LOW of the Distortion does that. With a sub of its own underneath, 80 Hz and a little EQ around 110 Hz work.
* It is level matched like the Distortion. It costs 1.9 % of a core, more than any other effect here: one is enough for a sound.

## Bitcrusher (`fx.crush.*`)

* BITS is continuous, so it can be swept. From 5 bits up, anything quieter than half a step drops out. Towards 1-2 bits the
  quantiser changes so that quiet notes still sound, which makes soft parts much louder and buzzier. Silence stays silent.
* RATE gives clean, tuned images with no extra clock whistle. 40 kHz and up fades to no reduction.
* JITTER blurs the images into noise, separately left and right, so it also widens.
* TONE is a 12 dB/oct low-pass that fades to fully open between 18 and 20 kHz.
* Starting points: 8 bit / 12 kHz for sampler grit, 4 bit / 6 kHz for game sounds, 12 bit / 26 kHz / JITTER 30 % for worn digital.

## Compressor (`fx.comp.*`)

* Single band: stereo linked, 6 dB soft knee, peak sensing. No automatic makeup: use GAIN. RATIO 50 is a limiter in practice.
  ATK 20-30 ms keeps the punch, ATK under 1 ms flattens it. REL under 30 ms distorts bass (sometimes welcome).
* MULTI: three bands (split at 110 Hz and 2.4 kHz) that lift quiet detail and press down loud parts, with makeup built in.
  * RATIO is the amount: 1 does nothing, 2 is polite, 4 (default) is already dense, 10+ is crushed.
  * THRESH is the depth: 0 dB leaves all but the loudest peaks alone, -18 is the standard sound, lower is flatter.
  * LOW / MID / HIGH are plain band output gains. HIGH +3 to +6 for modern bright basses.
  * MIX 30-50 % is the usual way to keep it musical. Room tails and noise layers come up a lot: at the default a -50 dB tail gains 23 to 28 dB.
  * Below -62 dB the lift fades out, so tails still end.

## EQ (`fx.eq.*`)

* LOW: shelf, peak or 12 dB/oct high-pass. MID: peak. HIGH: shelf, peak or 12 dB/oct low-pass. GAIN is ignored by the pass types.
* Q 40 % is neutral everywhere: 0.71 for shelves and passes, 1.0 for peaks. Q 100 % is 2 (shelf), 8 (pass), 12 (peak).
* Peaks and shelves follow their analog curves within 0.4 dB up to 18.5 kHz, at every sample rate, boost or cut, wide or narrow; the two passes within 1.1 dB
  as far down as -36 dB.
  Sounds from before 1.1.3 keep the equalizer they were made with (`sound` in [PATCH_FORMAT.md](PATCH_FORMAT.md)); the display draws the one that sounds.
* All frequencies modulate cleanly: MID +12 dB, Q 70 %, swept by an LFO is a usable formant or wah.

## FX Filter (`fx.filter.*`, and a second one: `fx.filter2.*`)

The voice filter, all types, once for the whole patch. Use it for sweeps that should include the effects before it.

## Utility (`fx.util.*`)

* WIDTH 0 mono, 100 % unchanged, 200 % doubles the side signal.
* BASS MONO removes side content below the frequency (12 dB/oct). 20 Hz is off. 100-150 Hz suits wide unison basses.
* PAN is constant power, 0 dB in the centre and +3 dB on the remaining side at the extremes.
