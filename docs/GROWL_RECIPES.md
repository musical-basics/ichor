# Machine growls and screeches: the recipes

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

## Set 2: eight growls and two screeches for 1.2.0 (`tools/growl/set2`)

30 December 2026, for a drop at 140 to 150 BPM. Nobody has heard them yet. They need no score and no macro moves: play the same note again and every hit is another one, because the hits themselves
move the step patterns and the Mouth. All ten share one path: source, filter, distortion, **Mouth, Grinder**, bits and rate, EQ, low-pass, mono. Each has its own sub, a sine that goes past all of it (overtones
below -110 dB) and lies 1.5 dB under the growl; for a drop with a sub of its own set `sub.level = 0`. Macros: four or five gestures each, all at 0; CHEST lifts 115 Hz in all of them.

| | What it is | Moved by the hits of a bar | Moved inside a note | Between the stages of dirt |
|---|---|---|---|---|
| **01 Hydraulic Jaw** | square with FM and noise, a saw 6 semitones up, comb | mouth AW EH OH A ER; table; the 3rd and 5th hit chew faster | six steps of 1/16T, two of them glide | Fuzz, band, Zero-Square, band, Hard Clip |
| **02 Yard Dog** | growl table, ring modulated saw | where the mouth begins | mouth OO AW A EE once through the note; four gliding steps of 1/16T | Diode 1, band, Fuzz, band, Asym |
| **03 Chain Hoist** | FM table with ring modulation, driven comb | mouth ER UH A; speed; distance of the two bands | eight steps chop, five others move the band: they meet again after 40 | Hard Clip, band, Rectify, band, Fuzz |
| **04 Trip Hammer** | square and reese, acid low-pass | reese table, size of the mouth | blow and fall in 1/16T; a second pattern sets how hard each blow is | Diode 2, peak, Linear Fold, peak, Hard Clip |
| **05 Gutter Choir** | growl table with soft sync, FM saw | where the row of vowels begins; the 5th hit talks twice as fast | eight vowels, 1/16T each | Asym, peak, Zero-Square, peak, Diode 1 |
| **06 Rust Throat** | saw torn by noise, Phase Grit 6 semitones up, two notches | mouth ER AH UH EH; second table; distance of the two peaks | one slow curve over the note, seven steps of 1/32 as a rattle | Fuzz, peak, Sine Fold, peak, Hard Clip |
| **07 Switchback** | two growls: a square through a comb, a screech table through a ladder | they take turns; the second one chews faster | four steps of 1/16T | Fuzz, band, Diode 1, band, Hard Clip |
| **08 Bolt Cutter** | hard sync square, ring modulated saw, flange | mouth AH OO ER A; size of the mouth | twelve uneven steps of 1/32; a curve closes it; the front falls 17 semitones | Zero-Square, peak, Fuzz, peak, Hard Clip |
| **09 Brake Line** (screech) | FM sine three octaves up, ring modulated by the bass square | height; mouth TEETH EE EH TEETH A | falls 13 semitones onto its note, shakes in 1/16T | Fuzz, peak, Sine Fold, peak, Hard Clip |
| **10 Wire Scream** (screech) | screech table with FM and noise, acid low-pass near screaming | how far it falls, up to 19 semitones | pitch, filter, FM and dirt on one curve; mouth EE EH A AH; steps of 1/32 | Diode 2, peak, Fuzz, peak, Hard Clip |

Measured on one phrase of two bars at 145 BPM without the sub, all at the same energy, against the version of Robot that Lionel called "MUCH better. (although still needs fine tuning before it is commercially viable)":

| | travel, octaves | speed, octaves/s | change, dB/s | dirt | below 120 Hz, dB | 80 to 200 Hz, dB | centre, Hz | hits apart, dB |
|---|---|---|---|---|---|---|---|---|
| Robot, dirty version | 1.60 | 19 | 165 | 0.62 | -20.4 | -28.6 | 773 | 2.3 |
| 01 Hydraulic Jaw | 3.06 | 34 | 218 | 0.60 | -12.8 | -25.5 | 714 | 3.2 |
| 02 Yard Dog | 2.57 | 27 | 180 | 0.59 | -8.7 | -27.3 | 794 | 3.3 |
| 03 Chain Hoist | 2.99 | 28 | 161 | 0.59 | -13.2 | -26.7 | 725 | 3.9 |
| 04 Trip Hammer | 2.40 | 29 | 187 | 0.64 | -10.0 | -25.7 | 834 | 3.1 |
| 05 Gutter Choir | 2.40 | 23 | 135 | 0.65 | -9.2 | -24.6 | 773 | 2.4 |
| 06 Rust Throat | 2.32 | 22 | 152 | 0.63 | -10.4 | -25.5 | 703 | 3.9 |
| 07 Switchback | 3.21 | 35 | 240 | 0.59 | -14.1 | -26.9 | 753 | 4.4 |
| 08 Bolt Cutter | 3.26 | 23 | 173 | 0.63 | -10.3 | -25.7 | 758 | 3.4 |
| 09 Brake Line | 2.22 | 16 | 156 | 0.58 | -12.4 | -30.0 | 1704 | 3.3 |
| 10 Wire Scream | 2.67 | 16 | 142 | 0.58 | -12.5 | -30.9 | 2015 | 4.4 |

Travel, speed, change and dirt: `growl_metrics` of the Sound Design Lab (dirt = share of the energy that is not on the overtones). Hits apart: mean difference between the spectra of two hits. So all eight growls
move further and faster and have 6 to 12 dB more below 120 Hz, in the same register. They are **about as dirty, not dirtier**: four lie above Robot, four up to 0.03 below, and three change less from moment to moment.
The numbers were a target while the patches were built (drives, bits, noise and tone were searched by program), so they show that the aim was met, not that the sounds are good.

What each new part does, found by switching it off: without the step patterns speed falls to between 6 and 22 octaves/s, without the Grinder dirt falls to between 0.45 and 0.60 and the travel to a third or a half in most of them;
the Mouth mostly separates the hits. A **narrow band** between the stages moved the sound more than a peak did in 01, 02, 03 and 07, which fits the "tight band-pass" in the write-ups ([GROWL_GAPS.md](GROWL_GAPS.md)).

## The three from round S8 that are factory sounds, and set 3 (`tools/growl/set3`)

30 December 2026. In S8 Lionel compared six growls inside three kinds of drop, two at a time, each with a sub of the drop's own under it. Three of them are factory basses now:

| Factory sound | Name in S8 | Lionel's answers |
|---|---|---|
| Steel Tongue | Talkbox Yoi Snap | won in 2 of 2 kinds of drop |
| Bent Girder | Fold Phaser OTT Stack | won once, once "both" |
| Loose Gearbox | Growl1 Syncopated | 1 of 2; where it lost: "B feels more fitting but A's drop is also interesting" |

**They are the sounds of the round**, 6.5 dB quieter to sit among the other presets. Played through the VST3 with the notes of all three drops and compared with the program and the patches of the round, nothing else is
left but rounding (-119 dB or less); with the old volume `ichor_render` gives the same file to the bit. In Intel mode the last digits of the arithmetic differ, as they always did, and the distortion makes
them larger: -22 to -57 dB, no octave band moves by more than 0.03 dB. Their sub is silent, as in the round; the SUB macro brings it in.

Macros, all at a point where they change nothing: **OPENING** (0 = as heard; up, every hit starts with a shut mouth that takes up to 0.6 s to open), **DIRT** and **CHEST** (both ways from the middle: drives, bits and FM; the
second oscillator and 170 Hz), **RHYTHM** (both ways: the chatter from 1/8 to 1/64, in Loose Gearbox the two pushes from 1/4. to 1/16), **SUB**. The wheel opens the mouth wider. Over all their corners the loudness
stays within -2.2 and +2.9 dB.

**Set 3** are four relatives of Steel Tongue, for later comparisons. **Nobody has heard them, and nobody has said that they are good.** They keep what won, as far as it can be measured: the mouth opens at once, few movements,
less between the overtones. Each differs in one thing:

| | What is different | Octaves around 63, 125, 250, 500, 1k, 2k, 4k, 8k Hz against Steel Tongue, dB | Mouth open after, ms | Movements per beat | Rough, dB | Speed, octaves/s |
|---|---|---|---|---|---|---|
| Steel Tongue | | | 135 / 145 / 143 | 4.7 / 5.6 / 5.2 | 2.7 / 2.0 / 2.3 | 18 / 16 / 16 |
| 01 Tar Tongue | deep and slow: mouth, comb and band an octave lower, chatter in 1/8T, no top | +4.0 +3.6 +5.3 -2.2 -0.1 -7.2 -3.6 -6.2 | 140 / 150 / 163 | 2.2 / 3.0 / 2.6 | 0.1 / 0.0 / 0.4 | 14 / 16 / 14 |
| 02 Wire Tongue | high, as an answer: two octaves up, mouth and band above 2 kHz, hardly any chest | -8.1 -13.1 -12.8 -16.7 -10.4 +1.8 +6.8 +6.2 | 135 / 145 / 143 | 4.5 / 5.0 / 5.1 | -0.4 / -0.9 / -0.8 | 15 / 15 / 15 |
| 03 Triple Tongue | rhythm: three "yoi" per beat with a gap after each, the first one widest | +1.4 +2.6 +1.9 -4.6 +2.5 -3.2 -0.5 -1.9 | 135 / 145 / 138 | 2.3 / 3.1 / 3.1 | 0.9 / -0.2 / -0.2 | 14 / 15 / 14 |
| 04 Forked Tongue | two syllables: shuts before the second eighth and opens on a darker vowel | +0.4 +0.7 +3.3 0.0 +0.6 -2.4 -1.2 -2.9 | 135 / 145 / 135 | 4.4 / 5.0 / 5.2 | 2.3 / 2.1 / 1.8 | 18 / 16 / 15 |

Three numbers are the three drops (150, 140, 145 BPM); octaves are their mean at equal energy. The measures are those of the lab's `lab/growls.py`. How clear the rhythms are: three strokes per beat have a strength of 0.26 in
Triple Tongue and 0.03 in Steel Tongue. Forked Tongue drops by 13 dB for a twentieth of a beat, where Steel Tongue goes on, and its second syllable has 5.5 dB more around 250 Hz and 5.0 and 3.2 dB less around 2 and
8 kHz than the first; over the whole note it is close to Steel Tongue, so listen to the word, not to the colour. Notes shorter than an eighth say only the first syllable.

## Rusted Hinge and Ratchet Wheel (`tools/growl/s19`), for the new growl drop

1 January 2027. In S17.4 Lionel threw out the drop these two replace: "the growls and beat bot h suck". **Nobody has heard them yet.**

**What the rejected part had that the taken growls do not**, measured with the lab's `growls.features` at 148 BPM. It was Press, a sound that Lionel had kept in First Sketch ("one growl all the way", L42.6), but in the song it plays 20 hits in four bars with a
gesture for each of them and real rests, and here it played 8 long ones, each a quarter of a beat late, 10.5 dB down whenever the kick came.

| | mouth open after, ms | spectral centre, Hz | octaves around 4 and 8 kHz against the whole, dB | between the overtones, dB |
|---|---|---|---|---|
| the rejected part | 273 | 412 (with its own sub) | -20, -35 | -0.6 |
| Steel Tongue, Bent Girder, Dirty Robot, Loose Gearbox, Yard Dog | 60 to 93 | 729 to 835 | -14 to -16, -16 to -29 | 2.0 to 2.6 |
| Rusted Hinge | 60 | 759 | -15, -18 | 2.4 |
| Ratchet Wheel | 35 | 730 | -14, -19 | 2.4 |

* **Rusted Hinge** comes from the talkers. Square with FM and noise, talkbox, combs in tune with the key that step through fifths and octaves, fuzz, a tight band, Zero-Square. One curve of a quarter is the word: open within 60 ms, sink, open once more, close. It does not chatter unless CHATTER asks for it.
* **Ratchet Wheel** comes from the robots. Saw torn by an oscillator a fifth above, hollow combs, Diode 2, a tight band that moves 3.6 octaves, Sine Fold. Every blow of an eighth triplet is thrown open and falls shut, in colour and in level.
* **Gestures, the same words in both:** SHUT (half closed, for short hits), TEAR (sharp and bright), FALL (from above onto the note), METAL (ring modulation), SUB; then CHATTER and SPEED, or SPEED, TEETH and HOLD. One word per growl and no new vowel on every hit, because that lost twice (S8.2, S8.6).
* **Silent when it is silent.** The gate is the envelope on `global.volume` (0.56 of 72 dB, from -44 dB). Combs and compressors ring on in the older growls, at about -16 dB in Steel Tongue; in the silent windows of the drop these two and the sub lie 42 dB and more below themselves.
* **Wide only above 500 Hz** (`fx.util.bassmono`), 1 to 2 % of the energy; in mono they lose 0.1 dB.
* Some of the numbers (levels, drives, resonances, depths) were searched by program until the measures lay in the range of the growls that Lionel took. That shows that they are not wrong in the way the rejected one was, not that they are good.
* **The phrases** (`phrases.py`) leave the snare alone and breathe after it, and nothing plays in the last quarter of the fourth bar. The sine follows every hit with a hole of 24 ms before the next one and is away while the kick's own low F sounds.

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
