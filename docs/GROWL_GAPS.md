# What Ichor lacked for riddim growls, and what 1.2.0 adds

30 December 2026. Lionel wants "virtual riot style growls so yeah riddim", and said about our earlier ones that "they need to add dirtier effects and also have more bass. they also
need more movement and more intentinoally modeling of dubstep growls and screeches". This page compares how such growls are described in public with what Ichor 1.1.4 could do. Nobody here
can hear; everything below is read, counted or measured. No presets, samples or tracks were downloaded or used.

## How they are made, according to people who publish about it

* Two or three gentle distortions in a row with filtering between them, not one hard one; dirt before *and* behind the moving filter; drawn or stepped movement instead of a plain
  wave; two movers at different speeds; a multiband compressor that lifts and presses at once; the sub on its own, clean and mono below about 120 Hz; then print, cut and rearrange
  into a two-bar phrase. [1]
* The growl that Virtual Riot is known for is described as a wavetable that already has formants, a tight band-pass and several multiband compressors on top of each other. [2]
* Riddim: a filter that moves in front of the distortion, the multiband compressor behind it, single hits of a phrase replaced by another sound, and a sub that follows the bass. [3]
* Synths made for this draw the movement over bars: one drawn pattern drives several targets at once, and the pattern changes from hit to hit. [4] A step sequencer on a formant filter
  makes it "talk". [5]
* The up and down compressor flattens the shape of a hit when it is overdone. [6]

[1] musicproductionwiki.com, "How to recreate the dubstep growl bass". [2] arturia.com/stories/virtual-riot. [3] edmprod.com/how-to-make-riddim. [4] docs.native-instruments.com, Massive X
manual, Performers. [5] Computer Music, step LFO on a formant filter in Zebra. [6] edmprod.com and samplefocus.com, guides to OTT. Earlier sources: [GROWLS.md](GROWLS.md),
[GROWL_RECIPES.md](GROWL_RECIPES.md).

## What our own patches had to work around

* **Hits that differ.** A 4-bar score in `tools/growl/set1` needs 77 to 123 macro moves, written into the score, because nothing in the synth knew which hit it was playing. A person who
  plays the patch gets the same hit every time. Five LFOs and 23 to 32 of the 32 matrix slots went into movement inside a single note.
* **Dirt.** Two distortions existed, and a compressor in three bands. But filter, compressor and distortion had to be laid out as separate effects, two of each at most, and nothing kept the
  bass out of it. The patches in `tools/growl/next` lift 180 Hz by 14 to 24 dB with an equalizer to get the chest back.
* **Mouth.** The Formant and Vocal filters slide along one fixed line of vowels. "OO, EH, AW" is not on that line, and at every hit an LFO had to be aimed again.

## The three gaps, and what fills them

| Gap | New in 1.2.0 | Where |
|---|---|---|
| Movement that is drawn and that knows the hit | four **step patterns**, 1 to 32 steps, moved by hits, by the note, once through the note, or by the song; every step may glide; each can drive any number of targets | Mod, Steps |
| Stages of dirt with something between them | **Grinder**: three stages with 14 modes, between them a filter and an up and down compressor in three bands; everything below KEEP LOW stays clean | FX, Grinder |
| A mouth that says what you want | **Mouth**: up to eight shapes in your own order, moved by hits, notes, the song or by hand; the chest below 170 Hz has its own control | FX, Mouth |

In Stage: [Steps](layouts/4-stage-mod-steps.png), [Mouth](layouts/4-stage-fx-mouth.png), [Grinder](layouts/4-stage-fx-grinder.png). The other four layouts have them too.

The commander's guess was these three. We tested it against the list above, and it held: what else came up (formant wavetables, FM, combs, a sub of its own, resampling) Ichor has already.
What is still missing, in our order: moving a note's own **pattern by key or by hand while it plays** (key switches), and **printing and cutting** inside the plugin instead of with `ichor_render`.

## What was measured

* All of it is off in older sounds: 141 patches (130 factory sounds and 11 growls) come out the same to the bit as with the version before.
* Step patterns: 0.02 % of a core for each voice, used or not. Mouth 0.1 %, Grinder 1.9 % of a core at 48 kHz (Apple Silicon).
* Grinder: three stages put the overtones of a bass at -4 dB against the root, one stage alone at -17 dB. A sine at 45 Hz comes through with -0.9 dB, its first overtone at -46 dB.
* Mouth: the drawn curve and the measured one agree within 0.001 dB.
