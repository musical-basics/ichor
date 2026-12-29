# Factory wavetables

What each table does as POSITION goes from 0 to 1, and where it is most useful. Every table is loudness-matched
within itself and against the others, so sweeping or swapping tables should not need a level change.

Unless noted, the played note is the pitch you hear. Formant tables are tuned to a reference note; the formants move
with pitch, so they sound most natural within about an octave of it.

## Analog
| Table | Position 0 to 1 | Best range |
|---|---|---|
| Init Shapes | Sine (0), triangle (0.33), saw (0.67), square (1), morphing between | Park on the four points; 0.33-0.67 is a triangle leaning into a saw |
| Sine to Saw | Sine, then harmonics open upward like a clean low-pass | 0-0.6 for movement, above 0.6 adds only air |
| Analog Saw | Plain saw, then curved ramp, softer top, slight edge ring. Subtle on purpose | 0 clean, 0.4-1 warm |
| Analog Square | Plain square, then drooping tops, softer edges, duty drifting to 41% | 0 clean, 0.3-0.8 vintage |
| PWM | Pulse width 50% down to 5% | 0-0.6 for classic slow PWM, 0.8-1 thin and nasal |
| Tri Fold | Triangle into a linear wavefolder, with growing asymmetry | 0.1-0.7 |
| Sine Fold | Sine into two sine folders in series, hollow then vocal | 0.2-0.8 |
| Saw Stack | One saw, spreading into seven free-running detuned voices | 0.2-1, slow LFO; 0 is a plain saw |
| Octave Saws | Saw, then +1, +2, +3 and +4 octaves fade in | 0.2-0.6 thick, 0.8-1 organ-like |
| Fifth Stack | Saw, then twelfth, octave, and higher fifths. Root stays the played note | 0.3-0.5 is a full power chord |
| Hard Sync Saw | Synced saw, slave ratio 1 to 8 | 0.1-0.7, envelope or LFO |
| Hard Sync Square | Synced square, slave ratio 1 to 7, hollower | 0.1-0.8 |
| Soft Sync Sine | Synced sine fading before each reset, ratio 1 to 11: a whistle-like formant without the edge | 0.1-0.8 |

## Digital / FM
| Table | Position 0 to 1 | Best range |
|---|---|---|
| FM 1-1 | Sine carrier, 1:1 modulator, index 0 to 13. All harmonics | 0.1-0.5 brassy bass, above that hollow and moving |
| FM 2-1 | Modulator at 2x, index 0 to 9.5. Odd harmonics only | 0.1-0.6 woody, square-like |
| FM 3-1 | Modulator at 3x, index 0 to 8. No multiples of 3 | 0.1-0.6 glassy bass and keys |
| FM 7-2 | Carrier on harmonic 2, modulator on 7, index 0 to 5.5. Sounds an OCTAVE UP, so set octave -1 | 0.1-0.5 bells, 0.6+ metal |
| FM Feedback | Sine to feedback saw (about 0.4), then a second operator tears it up | 0.2-0.45 smooth, 0.6-1 gritty |
| DX Tine | Soft body, then a 14x tine; position is hammer hardness | 0.15-0.6, short decay envelope |
| Bell Partials | Dull hum to full clang, partials shimmer against each other | 0.2-0.8, slow or decaying |
| Phase Grit | Sine whose phase is torn at 7x, then also at 17x from 0.35 | 0.15-0.5 edgy, 0.6+ harsh |
| Bit Steps | Two-harmonic tone quantised from 9 levels per side down to 1 | 0.4-1 |
| Sample Crush | Sample-and-hold from 110 steps per cycle to 3; images whistle downward | 0.2-0.9 |
| Binary | One-bit 32-step patterns, from square to dense chip noise | Rest at 0, 0.25, 0.5, 0.75, 1, or step it with an LFO |
| XOR Digital | 8-bit ramp XORed with a growing mask | 0.1-0.7 |

## Vocal / aggressive
| Table | Position 0 to 1 | Best range |
|---|---|---|
| Vowels | OO (0), OH (0.25), AH (0.5), EH (0.75), EE (1). Reference A2 | All of it; 0.1-0.6 for "wow" |
| Choir Ahh | Closed, dark "oo" to open "ah" with singers drifting. Reference A3 | 0.3-0.9, very slow LFO |
| Talk Box | who'd (0), hawed (0.2), hod (0.4), had (0.6), heed (0.8), heard (1) on a driven saw. Reference G2 | 0-0.8 for "yeah" and "wow" |
| Throat | Overtone singing: fixed drone, one whistled harmonic climbing from 5 to 20 | 0.1-0.8, slow |
| Growl 1 | Round to bright, first formant up then down, second formant rising throughout. Reference A1 | 0-0.8, synced LFO |
| Growl 2 | Two formants approaching each other with notches sweeping down, folded. Reference A1 | 0.1-0.9, fast LFO or envelope |
| Screech | Narrow resonances climbing over dense FM, hard driven | 0.2-0.9; high-pass for leads, layer a sub for bass |
| Reese Motion | Detuned saws beating. Position 1 equals 0, so it LOOPS with a saw LFO | 0-1 at a slow free rate |
| Acid Res | Saw through a near-oscillating 4-pole low-pass, cutoff opening | 0.1-0.8, decay envelope |
| Res Square | Square through a sharp 2-pole low-pass, cutoff opening | 0.1-0.8 |
| Comb Sweep | Saw through a resonant comb whose teeth spread apart | 0.2-1 |

## Organic
| Table | Position 0 to 1 | Best range |
|---|---|---|
| Drawbar Organ | 808000000 (0), 888000000 (0.25), 888640000 (0.5), 878645433 (0.75), 888888888 (1), with light drive. 16' is the played note | Park on the five points |
| Reed | Clarinet (odd harmonics) to nasal oboe/sax | 0-0.7; subtle motion |
| String Bow | Bow from fingerboard to bridge, through violin body modes | 0.2-0.7, with velocity or an LFO |
| Brass Swell | Quiet and round to loud and blaring | 0.1-0.9, driven by an envelope |
| Flute Breath | Pure flute to overblown with moving breath noise | 0.1-0.6, slow |
| E-Piano | Electric piano tine and pickup, mellow to barking | 0.1-0.8, velocity |
| Glass | Wine-glass modes, soft to icy, with fast shimmer. Second harmonic dominates, so it leans an octave up | 0.2-0.9, slow |
| Plucked Harm | Open string (0), then natural harmonics 2 (0.2), 3 (0.4), 4 (0.6), 5 (0.8), 7 (1) | Step between the points |

## Spectral
| Table | Position 0 to 1 | Best range |
|---|---|---|
| Harmonic Series | One harmonic at a time, 1 up to 24, over a quiet fundamental | All of it; stepped LFOs play overtone melodies |
| Odd Even | Odd harmonics (0), all (0.5), evens with a little fundamental (1) | 0-0.5 hollow to full, 0.5-1 slides up an octave |
| Spectral Tilt | Very dark to nearly flat and buzzing | 0-0.7; above 0.8 is very bright |
| Random Spectra | Seven unrelated random timbres, one every 1/6 | All of it; random or stepped LFO |
| Shepard | Octave-stacked partials climbing forever. Position 1 equals 0, so it LOOPS with a saw LFO | 0-1, slow rising saw LFO |
| Noise Cycle | Pitched noise, dark to white | 0-0.6 rumble and texture, 0.7+ hiss |
| Chaos | Sine folded again and again through the logistic map, one more fold every 0.2 | 0.2-0.8 |
| Dust Grid | Resonant grains on a 32-step grid, 5 filled to all 32 | 0-0.5 sparse and clicky, 0.6+ dense |

Adding a table: append the name to `wavetableNames()` and a recipe with the same name to `kRecipes` in
`Source/dsp/Wavetable.cpp`. A name without a recipe falls back to Init Shapes and fails the test.

## Your own tables

`ichor_render --resample in.ichor out.ichor` plays a patch, reads one cycle per frame out of what comes out, effects included, and writes a new patch
whose oscillator plays that. Turn its knobs, add drive and filters, and resample the result again.

```
ichor_render --resample growl.ichor growl2.ichor --note 29 --bpm 145 --beats 1       one beat at F1
ichor_render --resample growl2.ichor growl3.ichor --macro 1=0.7 --into other.ichor --osc 2
ichor_render --resample voice.wav voice.ichor --note 41                              a WAV that plays F2
```

* **Position is time.** Without `--into` the new patch sweeps the table once per stretch with LFO 1 (rising saw, restarts on the note), so it starts out close to
  the sound it came from. With `--into` nothing moves the position until you route something to it.
* **Phase 0, random 0.** Both are set on the oscillator and matter: with another phase the movement no longer fits the waveform, and fast growls lose level and highs.
* **Length.** 64 frames cover one beat well. Over four beats the frames are too far apart for a fast growl; `--beats 1 --skip 1` reads the second beat instead.
* **Note.** Low notes keep more harmonics; 29 (F1) is a good default. A table made at one note plays at every note, its formants move along.
* **What the bounce leaves out:** the **arp is off** and the **sub is at level 0** (add it again under the table; `--sub 1` keeps it in). A sound of nothing but
  sub gives "nothing to resample". Pitch envelopes, tuning and fine tuning are taken out, so the table is in tune. It is mono, and one note is held throughout.
* **Octave.** When something in the patch sounds or modulates below the note, a cycle is two or four note periods long. The command then sets the oscillator's
  octave to -1 or -2. If you move a table to another oscillator, copy its octave, phase and random too.
* **Detuned sounds** (unison, chorus, long reverb) do not repeat every cycle. They keep their colour, not their width.
* **WAV files** need one steady note. The pitch is looked for between 20 and 1000 Hz and printed: check it. Distorted growls often have none that stands out, so
  give `--note`; the search then stays within a semitone of it, and takes the note itself if nothing is there. Slides are not followed.
* Nothing above 20 kHz is stored. A generation costs about 0.05 dB of level and 0.1 dB of highs, so what changes is what you do in between.
* **The bounce runs at 96 kHz**, so that no harmonic is lost. The multiband compressor, some distortion modes, phaser, ring mod and crusher sound a little different there than
  in a 48 kHz project: three of four test growls differed by 3 to 4 dB in single bands. A new generation is a new sound anyway.
* **In the plugin** the table shows up under its name in the oscillator's table list ("THIS SOUND"). Choosing a built-in one leaves it, the own table stays with the sound.
