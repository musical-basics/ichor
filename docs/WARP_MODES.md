# Oscillator warps

Each oscillator has two slots (`oscN.warp1` / `warp1amt`, `warp2` / `warp2amt`). Slot 1 reshapes the table, slot 2 reshapes the result
of slot 1. Amounts are 0..1 and all of them can be modulated without zippering. Changing the mode while a note sounds is click-free.

**Amount 0 is exactly neutral**, except for the two bipolar modes: **`Bend +/-` and `Asym +/-` rest at 0.5** (0 = full minus, 1 = full plus).
Set their amount to 0.5 and modulate with a `bi` route.

| Mode | What it does | Useful amounts |
|---|---|---|
| Sync | Hard sync. The cycle runs at 2^(4 x amount) times the pitch and restarts every period: 0.25 = x2, 0.5 = x4, 0.75 = x8, 1 = x16. One semitone is 0.0208 | 0.1-0.6 classic sweeps, 0.7+ thin and screaming |
| Sync Soft | Same ratios, but the cycle is faded out around each restart, so you hear a formant gliding over the fundamental | 0.15-0.7 vocal, whistling leads; smoother than Sync |
| Bend + | Slows the middle of the cycle and squeezes both ends into a short burst. Thinner, more pulse-like, quieter (-5 dB at 0.5, -11 dB at 1 on a saw) | 0.1-0.6 |
| Bend - | The opposite: ends stretched, middle squeezed. Hollower and louder (+3 to +4 dB) | 0.1-0.7 |
| Bend +/- | Both in one knob, neutral at 0.5 | 0.25-0.75 with a slow LFO |
| PWM | Squeezes the whole cycle into the first part of the period and holds after it. Width is 1 - 0.95 x amount. -3 dB at 0.5, -14 dB at 1 | 0.1-0.7; LFO for chorus-like motion |
| Asym + | Pushes the cycle towards its end: slow start, fast finish | 0.1-0.6 adds bite to round tables |
| Asym - | Mirror image: fast start, slow finish. On symmetrical tables it sounds like Asym + | 0.1-0.6 |
| Asym +/- | Both in one knob, neutral at 0.5 | 0.25-0.75, good LFO target |
| Flip | Inverts the polarity of the last part of the cycle, up to the whole second half at 1 | 0.05-0.3 nasal edge, 0.6-1 hollow or octave-like |
| Mirror | Plays the cycle forwards, then backwards. The turning point moves from the end (0) to the middle (1): a saw becomes a triangle, busy tables turn symmetrical and glassy | anywhere; 1 to remove the edge of a saw |
| Quantize | Steps the cycle: 2^(8 - 7 x amount) steps, so 0.5 = 23, 0.71 = 8, 0.86 = 4, 1 = 2. Aliases on purpose | 0.4-0.8 digital grit, 0.9+ chip-like square |
| Fold | Sine wavefolder on the level. Up to 0.125 it only saturates, then folds more and more, 4 times per side at 1. About +4 dB | 0.1-0.4 warm to buzzy, 0.5-1 metallic. Best on simple tables (sine, triangle, saw) |
| Sine Remap | Bends the phase with a sine at the note's own pitch, the same as 1:1 FM with index 5 x amount | 0.1-0.4 warm brass-like, 0.5-1 growl |
| FM A / B / C / Sub | Phase modulation by that source. Peak depth is 4 x amount^2 cycles: 0.1 = 0.04, 0.25 = 0.25, 0.35 = 0.5, 0.5 = 1, 0.7 = 2, 1 = 4 (index 0.25, 1.6, 3.1, 6.3, 12, 25) | 0.05-0.25 colour and bells, 0.3-0.6 growl, 0.7+ tearing |
| FM Noise | Phase modulation by the noise source: breath, then hiss, then pure noise. The table stays bright underneath | 0.05-0.2 breath, 0.3+ noise |
| AM A / B / C | Amplitude follows the source, never inverted. Keeps the carrier, adds sidebands. Down to -4 dB | 0.3-1 |
| RM A / B / C | Ring modulation. At 1 only the sidebands are left, so the pitch can disappear | 0.2-0.6 metallic, 1 for clangs and octave tricks |

## Using them

* The modulators ignore the source's LEVEL, so set `osc2.level = 0` to use oscillator B only as an FM source. The source must be ON.
* Tuning: FM, AM and RM stay in tune when source and target are octaves, fifths or the same pitch. A fine-detuned source beats slowly.
* Growl: a low sine or triangle (FM Sub, or B an octave down) into a bright table at 0.3-0.6, with an LFO on the amount.
* The cleanest modulators are sines and other soft shapes. A saw or square modulator jumps many cycles at once, which adds a gritty noise floor
  above about 0.3 (around -30 dB). FM sources are smoothed gently above about 5 kHz to keep this under control.
* Oscillators render in the order C, B, A. Modulating "upwards" (A into B, A or B into C) or feeding an oscillator back into itself uses the
  previous control block, up to 32 samples late.
* Self-FM (for example `FM A` on oscillator A) is clean up to about 0.25, breaks up around 0.3 and is noise from 0.4. It cannot run away.
* Pairs that work: Sync + Bend (shape the sweep), Mirror + FM (rounder growl), Sine Remap + Fold, Quantize + FM Sub, PWM + Sync Soft.

## High notes

So that extreme settings do not turn into aliasing, the top of some knobs stops acting on high notes. At 48 kHz the full range is available
up to about: Sync 900 Hz, Fold 1.1 kHz, Sine Remap 800 Hz, FM 380 Hz, PWM 240 Hz, Bend and Asym 150 Hz. An octave above that, roughly the
last 0.15-0.2 of Bend and Asym, the last 0.3 of FM and the last 0.05 of PWM do nothing more. Basses are never limited.

## Unison

* DETUNE is the outer voices' distance: 1.0 = +/-1 semitone, 0.25 (default) = +/-25 cents. The inner voices sit closer together, like a supersaw.
* BLEND: 0 = only the centre voice(s), 0.75 = all equal, 1 = only the side voices.
* Level stays constant when you change the count, BLEND or WIDTH. PAN is constant power, -3 dB per side in the centre, like the sub and noise.
* RAND 0 gives the same attack on every note, with all voices starting together: a hard, focused hit that spreads out as they drift apart.

## CPU

Relative cost of one oscillator: no warp, AM or RM = 1; Quantize or FM Noise = 3; Bend, FM or Sine Remap = 4; Sync, Asym, Flip, Fold, PWM or Mirror = 5-6.
Two edged modes together (Sync, Sync Soft, Asym, PWM, Flip, Mirror) can cost 15 or more, so keep the unison count low there.
