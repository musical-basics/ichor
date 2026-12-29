# From a picked sound to a better growl

Lionel, 29 December 2026: "use elevenlabs to generate sounds that can then be used as references to tune the recipes". The AI does "the measurements like a scientist", Lionel chooses the target.

**Close to the target is only the means. Lionel's ear decides, blind, at the end.** Nothing has been sent or tuned yet: the key is missing. What stands is ready to run and was tested with our own growls.

## Rules

* The sounds, their texts and their figures lie in `Labs/storage/references/ichor-growls`. They never go into git, into a preset or into the plugin; the programs refuse to write them where git would take them.
* Only a sound that Lionel picked becomes a target. Without that we would tune towards a machine's idea of a growl.
* Each tuned patch says in its description what it was tuned against, with a fingerprint of the file, from which patch it started, and the distance before and after.
* Requests describe a sound. They never name an artist, a track or a preset.

## The steps

`R` stands for `ichor_render`, `T` for `tools/growl/tune.py`.

1. **Ask.** `T ask G01 G02 ...` shows the texts and the price and sends nothing. With `--send --at-most CREDITS` it asks for what is missing, one sound after the other, and stops at the first refusal. It needs `ELEVENLABS_API_KEY` in `Labs/keys.env`. WAV may need a higher plan; `--format mp3_44100_128` works as well (an MP3 copy of a growl gave the same figures).
   Sounds fetched by hand: `T take G02 file.wav`.
2. **Learn from the words.** `T lesson` sets each request against the base. Six takes of the base show how far two answers to the same words lie apart; only what goes beyond that counts as the effect of the changed phrase.
3. **Lionel picks.** They hear the takes and say which one is the growl they mean, if any. `T pick G02-1 "their words"`. A sound nobody picked stays what it is: one answer of a machine.
4. **Look at the target.** `tools/growl/target.py describe` gives its figures; `target.py compare G02-1.target.json ours.ichor --render R` sets one of ours beside it and lists the controls that bring it closer, one step at a time.
5. **Choose where to start.** `T nearest G02-1 --render R` sorts our growls by distance. The nearest is a proposal; if Lionel liked another one better, that one.
6. **Tune.** `T tune G02-1 --from set1/02-chain.ichor --to tuned/01-name.ichor --name NAME --render R`. It finds the tempo at which the steps of the target are one of our divisions, tries other filters, distortions, divisions and effects not in use, gives the LFOs the course that the target's colour really takes, and then turns the controls.
   It leaves alone: macros and the amounts of their lines (they are the gestures), key tracking, tables, pan and width, reverb and delay, everything of the player and the host.
   It is one quiet job: one Python program and one `ichor_render`, and it pauses by itself while the load average is above 20 (`ICHOR_LOAD`). Start it with `taskpolicy -b nice -n 19`. In this way 2,000 tries took 40 minutes while Lionel was working, so a full tuning takes hours; at night with `--jobs 2` the same 2,000 take two minutes. `--only osc,lfo,fx.dist` keeps it to a part of the patch.
7. **Check that it is still an instrument.** The end of `tune` prints other notes, a soft one and each macro at both ends, before and after. A warning means: look at it, or go back.
8. **The recipe.** Whoever built the patch reads what changed and writes into `GROWL_RECIPES.md` what it means. Settings that only please the measure go back out.
9. **The blind pair.** `T pair before.ichor after.ichor FOLDER --render R`: the same phrase with both, alone and over a beat, equally loud; which is which stands in KEY.txt only. Then it goes to the Listening Room. Preferred: the tuned one becomes the recipe. Not preferred or no difference: the target or the measure was wrong, and the old one stays.

## The twelve requests

`tools/growl/requests.json`. One text, and in each request one phrase of it replaced. Always a low F (44 Hz), two seconds, 145 bpm, dry, mono, alone. 39 sounds, about 3,120 credits.

| | Request | What changes | Meant to teach us |
|---|---|---|---|
| G01 | Robot | nothing, this is the base | How far six answers to the same words lie apart (every other result is only worth what goes beyond that), and whether the body really moves with the steps, as ours should. |
| G02 | Dirtier | the distortion | What dirt is in figures: noise, partials between the harmonics, or fast flutter. Today we have no target for it at all. |
| G03 | More bass | the low end | How much sub and body a growl can carry before it stops growling, and how the two share the room between 40 and 300 Hz. |
| G04 | Metallic | the ring of metal is added | Whether metal means partials between the harmonics or only a sharp comb in tune, and how long it may ring between two steps. |
| G05 | Hollow | the hollow tone is added | Which part is missing when a growl is called hollow: the low mids, every second harmonic, or moving holes. |
| G06 | Gated | how each step ends | How long the silence between two steps is, how hard the next one starts, and whether the sub stops too or goes on underneath. |
| G07 | Speeding up | the pace of the steps | Whether the speed glides or jumps, where it starts and ends, and whether the colour changes along with it. |
| G08 | Falling pitch | the pitch | The shape of the fall: how high it starts, how much of it happens in the first tenth of a second, and whether brightness and dirt fall with it. |
| G09 | Torn, no steps | the steps are gone | Whether Lionel likes the robot for its steps or for its metal and dirt; and what moves in a growl when nothing steps. |
| G10 | Screeching | a screech is added | How high the screech lies, how rough it is, and what happens to body and sub while it screams. |
| G11 | Talking | the colour of each step | Where cheesy begins. Our talker had the best figures for mouth and movement, and Lionel turned it down: which figure tells this one from the robot? |
| G12 | Slow opening | a second, slow movement is added | How two movements share a growl: whether the steps stay as deep while the slow one opens, and how far it travels in two seconds. |

"Wet" was on the list and is left out: beside "dry" the word reads as reverb, and as a gurgle it is close to the talking growl Lionel turned down. Slow opening stands in its place. The texts say "a low F", never "F1", which a sound-effects model could take for a racing car.

## What is measured

One held note, brought to 48 kHz and the same loudness, from its first sound to its last, every 10 ms. The figures and their units: `target.py describe`.

* **Pitch**: the note, and how far the sound falls onto it. Falls shorter than a tenth of a second read up to a quarter too small.
* **Sub, body, air**: shares of the energy.
* **Colours**: the two strongest regions between 250 Hz and 6 kHz, their paths, how far they travel and how much they stand out.
* **Movement**: its strongest rates, how deep, whether it speeds up, gaps, attack.
* **Dirt**: beating between 25 and 250 Hz that is not the note; what does not come back with the next cycle, split into noise and partials beside the note.
* **Density, brightness, width.**

The **distance** adds four parts: moment by moment (the lowest bands, which hold note and sub, count three times), the range of every colour, the rhythm of the movement, and the figures. 1 is as far as two different growls of ours are from each other (median of 12).

What it cannot do:

* It does not know whether a growl is good, and not even whether it is a growl.
* Fast movement reads as noise: a clean tone whose colour moves fifteen times a second reads as about 25 % noise, and Robot reads 68 % with its movement and 0 % without. Compare the dirt of two sounds only if they move alike.
* One held note cannot tell a cutoff from its key tracking, nor a macro from the setting it adds to. That is why both stay as they are.
* Phase is not measured, nor how a growl behaves in a phrase. One held note is all it hears.

## Tests

29 December 2026, with our own growls, where the answer is known. F1 held for 1.9 s.

**The measures** (`target.py selftest`): 46 checks on sounds built for it (notes, falls of 12 to 36 semitones, colours that move 3.6 to 19.3 times a second, gaps, noise, partials beside the note, beating, sides, sub), all inside their limits. The limits are ours; the noise of fast movement is one of the allowed errors.

**One setting changed in secret**, about 105 to 130 controls to choose from. The program found the right control and its place every time:

| Growl | Hidden | Was | Hidden behind | Found | Distance |
|---|---|---|---|---|---|
| Maul | how far LFO 1 moves the FX filter | 0.67 | 0.23 | 0.67 | 1.42 to 0.04 |
| Press | fine tuning of oscillator 3 | 0.50 | 0.08 | 0.50 | 0.40 to 0.00 |
| Chain | cutoff of the FX filter | 0.39 | 0.05 | 0.40 | 0.82 to 0.05 |
| Robot | delay of the flanger | 0.00 | 0.23 | 0.00 | 0.42 to 0.00 |
| Scream | how far LFO 1 moves the FX filter | 0.53 | 0.10 | 0.52 | 0.78 to 0.11 |

**Several settings changed in secret.** It comes closer, but mostly by other settings than the hidden ones:

| Growl | Hidden | Found again | Distance |
|---|---|---|---|
| Maul | 3 | 0 | 0.45 to 0.19 |
| Robot | 5 | 1 | 1.73 to 0.18 |
| Maul | 5 | 0 | 0.50 to 0.23 |
| Press | 5 | 0 | 0.87 to 0.27 |
| Chain | 5 | 1 | 1.77 to 0.33 |

(The four rows with 5 were measured before the low bands got more weight; earlier versions of the search found 2 or 3 of 5.) So the result is *a* way to get near the target, not the way it was made. Turning one strong control by a twelfth of its range is worth about 0.2; that is roughly what remains.

**A growl of another family as the target** (a stand-in for a reference): Robot towards Break, 1.27 to 0.53 with a short search, by four changes: another distortion, another filter, LFO 2 twice as fast, and an LFO that takes the course of the target's colour. All later steps ran too: the guard found nothing broken, and the blind pair was made. Whether the result sounds any better nobody has heard. `compare` had put the same two things on top: the cutoff of the FX filter down from 650 Hz, because Break is darker (centre at 718 against 2,077 Hz), and Tape in place of the last hard clip.

**Asking and filing** ran against a stand-in server on this Mac: key only in the header and in no file, price limit, stop at the first refusal, going on later without asking twice, MP3 and AAC copies. ElevenLabs itself was never called, so its answers may still hold a surprise.

## Not known yet

* Whether a sound made from words holds the note, the length and the steps it was asked for. Every take is measured on arrival and says so if it is on another note.
* How near our engine can get to a foreign growl at all. If it stays above about 0.6, the target wants something Ichor cannot do yet, and that is worth knowing too.
* Whether nearer is better. That is the question of the blind pair.
