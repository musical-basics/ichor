# Eight machine growls and screeches: the recipes

Lionel on `growls0b` (29 December 2026): "i think robot is closest. the other ones sound cheesy. maybe they need to add dirtier effects and also have more
bass. they also need more movement and more intentinoally modeling of dubstep growls and screeches."

So: machines and metal, no voices. Broken and aggressive, not merely bright. A bar is a phrase of different hits, not one patch repeated. The recipe comes first, the
patch is built to it, and whoever changes the patch changes the recipe. Files: `tools/growl/set1/NN-name.ichor` with its `NN-name.score` (played by `tools/growl/drop.py`).

## How the real ones work

At 145 bpm: 1/4 = 414 ms, 1/8 = 207, 1/8T = 138, 1/16 = 103, 1/16T = 69, 1/32 = 52, 1/32T = 34, 1/64 = 26. One step of a score is 34.5 ms.

1. **Types that people name**: square or "flow" bounce, metallic robot chop (comb), gunshot (short, pitch dive, hard front), machine gun (stutters), tearout sustain (long,
   dirty, slow movement), screech. A drop answers one with another: 1 or 2 bars of a main sound, an answer, a stop or fill in the 4th bar. [2] [3] [4]
2. **Source**: square, saw or sine torn by FM from a second oscillator, usually 7 or 12 semitones or more above, 20 to 50 % deep, and *the depth moves*. Held at the top it is just noise.
   Whole ratios (1:1, 1:2) growl in tune. 1:3.5 is 7:2: its partials lie on a grid an octave below the note, rough but in tune. 1:1.41 leaves the grid and turns to metal. [2] [4] [5] [6]
3. **Pitch is an envelope, not a note.** Screeches and gunshots fall onto their note from 12 to 36 semitones above, in 100 to 400 ms, most of it in the first third; a 1/16 long dive is a punch, a
   beat long one is a siren. FM depth follows the same envelope, so the start is the harshest. Vibrato or siren: a few semitones, 1/16 to 1/32. [6] [7]
4. **Filter as a blade**: band-pass or high-pass with 60 to 80 % resonance, moved fast, 2 to 6 kHz for the screech; comb and flanger for metal; notches for hollow tears. *Distort before and after it.* [1] [3] [4]
5. **Order**: soft or tube, filter, hard clip or bit reduction, multiband, clip. 12 to 14 bits is grit, 6 to 8 bits destruction. Different kinds, never the same twice. Drive rises over the note. [5]
6. **Movement in layers**: a chatter (1/16T to 1/32), a sweep over the note (1/4 to 1/2), a gesture per hit. One leads. Cutoff up means resonance down. One LFO may change the speed of another. [4] [5]
7. **Round again**: print long notes with everything moving, keep the best moments, chop, reverse, pitch down, distort again. A clean front over a dirty body. [3] [8]
8. **Low end**: one mono sine up to about 100 Hz, its level shaped like the bass above it; low mids (120 to 500 Hz) heavily distorted, everything else on top. Bass breaks off before the snare. [2] [5] [9]

Sources, all public write-ups, none measured by us: [1] presetdrive.com brostep multi-sound drop, [2] edmtemplates.net riddim bass, [3] edmtemplates.net tearout bass, [4] thedystopiancollective.com
tearout in Serum 2, [5] thedystopiancollective.com tearout wobbles, [6] sample.agency screech sounds, [7] adsrsounds.com FM8 screech stab and drill synth (steps only, no values), [8] edmtemplates.net neuro
bass and kansamples.com resample between distortions, [9] edmprod.com riddim, dubstepmag.com anatomy of a drop. No presets, samples or tracks were used.

## What we doubt in this by now

* All of the above comes from write-ups. The falls in Dive (130 and 700 ms) and the FM depths are guesses until a sound that Lionel picked has been measured: [GROWL_REFERENCES.md](GROWL_REFERENCES.md).
* "Each stage changes the sound by 2 dB or more" shows that a stage does something, not that it makes the sound dirtier. An EQ would pass too. 01 to 05 were built with that test.
* "Multiband, then clip" made hardly any difference here, and made Chain less dense (-10.5 to -11.9 LUFS at the same peak).
* Density and gaps pull against each other: 01 to 05 miss the density line (-8.8 to -10.7 instead of -8) because they stop between the hits. It should be read only while the growl sounds.
* In 01 to 05 the chest is a layer of its own, driven by itself, that goes past the whole effects chain. That may be why it does not sound like one creature with the growl.

## The eight

Machine side (Bass designer): 01 to 05. Screeches (Lead designer): 06 to 08. Times are from the start of a hit. "Gestures" are what the macros do, so that a score can give every hit its own.

**01 Press.** *Square bounce, a hydraulic press.* Square torn by a sine a fifth above it and by noise (FM), over a chest saw with the same FM that is driven
and closed at 110 to 300 Hz. Every 1/8T: 0-8 ms noise into the distortion; it slams open within 40 ms, shuts from 70 ms on while the sample rate falls from 16
kHz to under 1 kHz, and is silent for the last 15 ms. Destroyed in this order: hollow comb with drive, fuzz, a resonant peak that moves with the slam, hard
clip, bits and rate, a driven low-pass. Gestures (macros): OPEN how far it slams, BREAK rate and bits (and darker), SPEED 1/8T to 1/32T (also inside a note),
METAL ring modulation at 185 Hz and the comb 2 octaves up, HOLD no bounce, one long tear, TEAR the FM source climbs up to 26 semitones, DARK everything above
500 Hz gone, CRACK the noise in front.

**02 Chain.** *Metallic robot chop, the child of Robot.* First print: clipped pulse with FM through a comb in tune and one a tritone off, ring modulation on
every other tooth, a peak that chatters, hard clip; two beats of it are one wavetable. Second round: the table plays forwards, held, backwards or faster, bent
by a sine six semitones up (1:1.41) and by noise, then destroyed in this order: driven comb (tritone against the table), driven notches, ring modulation on
every other link, diode clip, bits and rate, a steep band-pass that jumps every 1/16T, hard clip, a driven low-pass that shuts with every link. The chest is
its own driven square, its filter jumping 85 to 450 Hz with the teeth. Gestures (macros): PLACE where in the table, RUN how fast it travels, SPEED 1/16T to
1/64, APART the second comb up 1.6 octaves, RING, TEAR more FM, CRUSH, HOLD no chop. A hit can sag an octave (pitch bend).

**03 Gun.** *Machine gun.* One held note is chopped into shots; the firing rate is a macro and moves inside the note: 1/16, 1/32, 1/64 until it is a tone, or
back again like a motor running out. Every shot has a torn front (noise in the FM for a fifth of the shot), falls up to 21 semitones onto its note with the
sub, and thumps (a driven triangle, band-passed at 120 to 340 Hz). Destroyed in this order: FM from a twelfth above, a screaming low-pass that falls with the
shot, 8 down to 4 bits and rate, asymmetric clip, a short metal ring that falls with the shot, linear fold, a driven low-pass. Gestures (macros): SPEED, DIVE
how far a shot falls, CALIBRE pitch of the metal, EMPTY holes in the burst, BLAST FM at the front, CRUSH, THIN no thump, small calibre, MUFFLE far away.

**04 Maul.** *Tearout sustain.* First print: saw and folded sine with FM and ring modulation six semitones up (1:1.41) and noise, through a driven notch that
climbs, linear fold, a peak climbing two to three octaves, hard clip. Second print: that table with Sync Soft and FM, through a driven comb, fuzz, a
band-pass, sine fold. The patch plays the second print over 1/2 and destroys it again: FM and ring modulation at 1:1.41, noise pulled in with every bite,
driven notches falling while the rest climbs, sine fold whose drive grows, a low-pass close to screaming that opens over the note, bits and rate, hard clip, a
driven low-pass. Bites at 1/16T, changing to 1/32 and faster inside a note; the chest (driven saw, band-pass 95 to 440 Hz) heaves at 1/4T against them.
Gestures (macros): HALF which half of the table, GNAW depth of the bites, SPEED, ROT bits and rate, down into the dark, OPEN height and scream of the
low-pass, TWIST FM and ring, HEAVE, BACK the table runs backwards.

**05 Dive.** *Gunshot.* Everything, sub included, falls up to 36 semitones onto its note, in about 130 ms (short) or 700 ms (long, most of it in the first
third); FM, noise in the FM, the low-pass and the comb fall with it, so the front is chaos and the landing dark, over a driven chest triangle. The sub fades
in during the last part of the fall. Then it stops, or rattles out in four echoes at uneven distances, each broken differently in rate and colour. Destroyed
in this order: FM at 1:3.5, a squealing driven low-pass, ring modulation that falls too, rectifier (octave up), disperser (smears the front into a "pew"),
bits and rate, a falling comb, hard clip, a driven low-pass. Gestures (macros): HEIGHT, LENGTH, METAL ring and comb with a thin chest, RATTLE, BLAST FM and
noise at the front, RISE the shot backwards, up 36 semitones out of the sub, BREAK bits, rate and dark, BITE 1/32 cuts.

**06 Scream.** *FM screech.* Sine four octaves over the bass, modulated at 1:1.41, torn by ring modulation with the bass wave itself (so it rasps at 43 Hz) and by a second ring modulator that moves the
opposite way. It shares one path with a growl and metal noise: fuzz, a band-pass at 1 to 6 kHz with 70 % resonance that follows the pitch, a fold, 5 bits and a falling sample rate (30 to 2 kHz: the scream comes back
down as a second, opposite line), a last clip. Without the scream the same blade drops to 250 to 1000 Hz and is the growl's mouth, 1/8T up to 1/32T. The chest (120 Hz) swells with that chatter. Gestures: fall of 22
semitones that ends in a shake, yelp up, long climb, high and low bark, siren that stutters from 1/16 to 1/64, collapse into the growl.

**07 Rail.** *Metal on metal, train brakes.* Two combs near the edge of ringing (97 % and 96 % feedback), 1.4 apart, one fed by a synced saw three octaves up, one by noise. An LFO steps them against each other in small
wrong intervals, 1/16T each, so the squeal stumbles while it slides. Then hard clip, ring modulation at 62 Hz (1.41 times the bass), 5 bits and a sample rate that falls to about 1 kHz, a zero-square stage, a last clip whose
low-pass sticks and slips with the same chatter. A comb growl at 87 Hz with FM from the tritone answers in the gaps, 1/8T to 1/32, through a band-pass as its mouth, and stays under the metal at a lower level. Gestures: long brake,
spark (2 steps, at the very top, in pairs), scrape (noise), squeal that climbs, stutter that slows down, and a brake that sinks into the growl.

**08 Break.** *Growl that breaks into a screech.* First print (`src/08-break-print.ichor`): saw with FM 1:1, over two beats FM depth, sync (up to 5 times) and a band-pass run away, between two clips. It becomes a table of 64
steps: the first half is growl, the second half scream, and the position is the state of the break. An LFO makes the position jump, 1/8T to 1/32T. Then it is destroyed again: FM from the tritone, lower sample rate,
an asymmetric clip, a band-pass that climbs from 320 Hz to 2 to 4 kHz with the break, a disperser at 300 Hz (every step smears downwards), a sine fold, a last clip; metal noise joins in as it breaks. When it is broken it
flips up an octave. Under it a grit layer at 87 Hz with FM from the sub, swelling with the jumps. Gestures: break late, at once, on the last third, fall back out of the scream, climb and return, stay a growl, bark,
stutter, collapse at the end with a dive of 7 semitones.

## The guard rail

Read with `drop.py ICHOR_RENDER look NN-name.ichor`. These numbers only say "not like last time". They are not the goal, and none of them hears dirt.

| | growls0b | here |
|---|---|---|
| sub% of the whole | 35 to 41 | 42 to 58 |
| chest%, energy at 60 to 200 Hz | 1 to 5 | 8 or more |
| heave, how much the chest comes and goes, growl alone, dB | 17 (one tone) | 12 or more |
| one%, share of the chest that is one steady tone, growl alone | 35 to 78 | 60 or less |
| hits, how far apart the hits of a phrase are, dB | 5 to 7 | 9 or more |
| dens, growl alone | -4 to -1 | -8 or more is enough |
| spit | under 2 | no single burst that is not in the recipe |

Dirt is checked stage by stage instead: switch every stage of destruction off on its own; if the sound hardly changes (under 2 dB between 200 Hz and 8 kHz), the stage is decoration and goes.
