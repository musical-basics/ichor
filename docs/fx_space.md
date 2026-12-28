# Delay and Reverb: notes for preset designers

Ids are `fx.delay.*` and `fx.reverb.*`. Both share one MIX law: the dry signal stays at exactly full level up to MIX 0.5 and
only then fades, while the wet rises from zero. MIX 0.1 / 0.25 / 0.5 / 1 puts the wet at -16 / -8 / -3 / 0 dB.
So add ambience freely below 0.5 without re-levelling the patch; use 1 only for washes and risers.

## Delay

| Mode | Character | Try |
|---|---|---|
| Stereo | Clean, independent left and right. Repeats keep their tone; only LO/HI CUT wear them down. | LEFT 1/8, RIGHT 1/8., FEED 0.35, HI CUT 6k, MIX 0.2: the default lead delay |
| Ping-Pong | Input summed to mono, first echo left, then strict L/R alternation. Time to each side is that side's division. | Both 1/8., FEED 0.5, LO CUT 300: plucks and arps. FEED 0 gives one echo, left only |
| Cross | Stereo first echoes, then each side feeds the other. Swirls when the two divisions differ. | LEFT 1/4, RIGHT 1/8., FEED 0.55, HI CUT 4k: pads |
| Tape | Wow and flutter (about 5 cents), soft saturation, every repeat duller. Changing time bends the pitch. | 1/4 or 1/8., FEED 0.6, HI CUT 5k, MIX 0.25: dub, keys. FEED 0.9 to 1 for self-oscillation |

* FEED is the level ratio between one echo and the next in the middle of the LO CUT..HI CUT band. At 1 the loop holds its level (checked over 60 s) and is
  soft-limited: it never runs away, but keep playing into it and it stays loud.
* LO CUT and HI CUT sit inside the loop at 6 dB/oct, so each repeat gets thinner. With LO CUT above HI CUT the echoes die quickly.
* DUCK at 0.4 to 0.6 keeps leads clear; 1 all but mutes the echoes while a note is held. Recovery follows the tempo: about halfway after
  an eighth note, complete within a quarter.
* Synced times that do not fit in 8 s are halved until they do (8/1 at 120 bpm plays as 4/1). Free times go up to 2 s.
* Modulating time: Stereo, Ping-Pong and Cross crossfade in 30 ms steps (no pitch change). Only Tape gives pitch: up to an octave up and an
  octave down during the glide.

## Reverb

| Type | Character | Try |
|---|---|---|
| Plate | Instant, dense, bright. Best for anything percussive. | SIZE 0.4, DECAY 1.2, MIX 0.2: plucks, leads, drums |
| Hall | Blooms over 50 to 100 ms, darker top, widest space. | SIZE 0.7, DECAY 4, PRE 0.03, DAMP 5k, MIX 0.35: pads |
| Room | Short lines and a few audible early reflections. | SIZE 0.3, DECAY 0.4, MIX 0.25: makes dry basses and keys sit in air |
| Shimmer | Hall with an octave-up loop. Subtle under held notes; the octaves take over in the tail. | DECAY 6, SIZE 0.7, DAMP 9k, LO CUT 300, MIX 0.4: ambient pads |

* DECAY is the real RT60 at 500 Hz to 1 kHz for every SIZE. Below 0.8 s the space also shrinks, so tiny rooms stay tight
  (sweeping DECAY through that range therefore bends the tail's pitch a little, like SIZE).
* SIZE sets spacing and onset, not length. Turning it slides the tail's pitch by up to 2 semitones while it moves; an LFO on SIZE is a
  chorus/vibrato effect.
* DAMP: the frequency that decays roughly twice as fast as the middle (faster still for DECAY above 5 s).
* LO CUT filters what enters the reverb at 12 dB/oct. 150 to 300 keeps basses clean.
* SPIN DEP: 0.25 is barely audible movement (2 to 3 cents) and hides any resonance; 0 is static and can ring slightly with small SIZE and
  long DECAY; 1 is an obvious chorus (10 to 15 cents). SPIN sets its speed.
* Wet loudness is levelled: over the full SIZE and DECAY range it varies by about 4 dB for held sounds and 6 dB for short hits.
* Changing TYPE cuts the running tail with a 20 ms fade. Do not modulate it.
