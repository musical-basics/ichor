# Handoff, 1 January 2027

For whoever builds on. Contributor contract: [WORKERS.md](WORKERS.md); overview: [README.md](../README.md); patch format: [PATCH_FORMAT.md](PATCH_FORMAT.md); Sound Design Lab CLI: [LAB.md](LAB.md); keys and Strike: [KEYS.md](KEYS.md); growls: [GROWLS.md](GROWLS.md) (pairs, line 1.5), [GROWL_GAPS.md](GROWL_GAPS.md), [GROWL_RECIPES.md](GROWL_RECIPES.md), [GROWL_REFERENCES.md](GROWL_REFERENCES.md); what v0.2 changed: [V0.2.md](V0.2.md). This page only says where things stand.

## State

* **Installed at Lionel's:** 1.2.1, since 31 December. **Built and not installed:** 1.3.1 (`release/1.3.1/`, checked) and 1.4.0 (`release/1.4.0/`, built on 1 January 2027 from `0bd641b`; it passed the independent check and is the version offered to Lionel; it takes the place of 1.3.1). Neither is in git; each has its `CLAIMS.txt`. Leave the older folders in `release` as they are.
* **New in 1.4.0**, against 1.3.1 (`8d721cb`), what the commander decided on 1 January and nothing else; all of it off in older sounds:
  - **RESTART** (`osc1.restart` .. `osc3.restart`, `sub.restart`): the wave begins anew at its PHASE on every struck note, also where notes touch in Mono and Legato. Off by default, on in Plain Sub and in all three sources of Hot Floor.
  - **KEEP LOW** in both distortions (`fx.dist.keep`, `fx.dist2.keep`, 20 Hz = off): the low tone stays as it is, and its new partials are heard ([fx_drive.md](fx_drive.md)).
  - Six new parameters at the end (511 now), parameter generation 5, parameter list version 5, `sound` stays 2. In all five layouts: RESTART beside PHASE or KEYTRACK and in the sub, KEEP LOW in the distortions.
  - **Ten new factory sounds (154 now), all of them taken by Lionel:** Banked Coals, Kite String with CROWD, Struck Flint (L37); Rusted Hinge (S19.3, again in the drop of L53); Bed of Air (S17.5, S19.2, with macros, LEVEL first); Cold Stairwell and Loose Latch, the two figures of the trap beats, 10 and 8 dB louder than in `tools/trap`; Plain Sub (L47.3; macro GRIT at 0 is the bare sine); Hot Floor and Under The Latch (L54).
  - Golden Hour has sixteen voices instead of six, because a chord of seven notes lost its first one. What is saved in songs keeps its six.
* **Not in the release, kept in the source** (`Presets/NotReleased`): Shutter Light (L37.4 B, "B is also a nice effect"), Short Fuse and Night Freight (lost L47.3, one answer), Fighting Kite (never judged as one sound). Only in `tools`: Black Crane (two pieces with it were not taken), Keyhole, Cellar Light, Ratchet Wheel, the gusts.
* **New in 1.3.1**, against 1.3.0 (`e264098`), and nothing else ([V0.2.md](V0.2.md), last table): seven new growls 3.5 to 4.4 dB lower, at the loudness of the older basses; no click when another key is struck in Mono while a Strike note rings; a loud Reed stays below -1 dBFS;
  what the docs said about the dogs and about SHARE is corrected. **The files in `tools/growl/pairs` are no longer links to the factory sounds:** they keep the louder level of 1.3.0, because First Sketch and the lab read them.
* **New in 1.3.0**, against 1.2.1 (`ea5ddd6`), all of it off in older sounds:
  - **Strike** (`strike.*`), a source that is hit once and rings by itself: string, tine, reed, pluck. 18 new parameters at the end (505 now), parameter generation 4, `sound` stays 2, parameter list version 4. A page or tab in every layout, and in the three live pictures.
  - `ichor_render --moves` and phrases know the sustain pedal: id `pedal`, 0 or 1.
  - **14 new factory sounds (144 now):** four keys (Harbour Lamplight, Tin Roof Sunday, Wool and Walnut, Linen Strings); three basses out of round S8 (Steel Tongue, Bent Girder, Loose Gearbox, as they sounded there);
    the growls that share phrases (Dirty Robot, Hydraulic Jaw, Rust Throat, Bolt Cutter, Trip Hammer), and Yard Dog in two new versions (Yard Dog, Junkyard Dog).
* **Beside the plugin:** `tools/growl/pair.py` and `tools/growl/pairs`, two growls that share a phrase. **They lost in L34:** two growls inside one hit do not mix, each alone is fine. They stay in tools; the next try is turns of two bars (`*-turns-*.pair`; [GROWLS.md](GROWLS.md)).
* **Synths that are not growls:** [tools/synths](../tools/synths/README.md): the sounds of L37, what Lionel took, what First Sketch v0.3 takes from there and how loud, and the programs that make `demos/synths-1` (L37), `demos/song-v0.3` (sub and build), `demos/synths-2` (who leads in a drop, L40) and `demos/song-top-line` (offer h of First Sketch with Fighting Kite). In [tools/synths/s17](../tools/synths/s17/README.md): pairs 1 to 3 of round S17 and two sounds for pair 5.
* **Material for v0.2** (not in git): `demos/keys-1`, `demos/growls3` (L34), `demos/synths-1` (L37), `demos/synths-2` (L40), `demos/song-v0.3` and `demos/song-top-line` (both not given yet). The commander decides about them. Nobody has listened to any of the new sounds but the three of S8 and, in an earlier form, the growls of L25.
* **Decided:** Loose Gearbox, Steel Tongue and Bent Girder have more between 80 and 200 Hz than line 1.5 allows and stay as Lionel chose them in S8. The line holds for new sounds ([GROWLS.md](GROWLS.md)).
* **Half done, unchanged since 29 December:** reference tuning (`tools/growl/tune.py`, [GROWL_REFERENCES.md](GROWL_REFERENCES.md)): twelve requests are written, none sent (key missing, Lionel's approval missing).

## Next, in this order

1. 1.4.0 passed its check; its folder stays exactly as it is. If Lionel wants it, it is installed, `auval` runs, and the two window tests (`--viztest Window`, `LayoutWindow`).
2. After the release of 1.4.0: write its 6 new parameters into `tests/params_table.h` (`test_params --new` prints them) and the order of its Audio Unit into `tests/plugin/au_order_140.txt` (`plugin_family --order Ichor.component` prints it). From then on they are permanent. Those of 1.3.0 are in.
3. Lionel hears v0.2 as a whole. What they say about the keys decides whether Strike gets the rest of a piano: all free strings answering the pedal, half pedal, soft pedal ([KEYS.md](KEYS.md)).
4. Still missing in the engine, in our order: switching patterns by key while playing, and printing and cutting inside the plugin.
5. Also missing, found while making the pairs of S17 (`tools/synths/s17`): **an envelope that knows how long the note is.** A chord that swells right up to the next one needs an attack as long as the chord; envelopes have seconds only, so long and short chords had to be rendered apart. Times in beats for ATTACK, HOLD and DECAY would do for most of it; an attack that ends when the note ends needs the length of the note, which a plugin does not know in advance.
6. Also missing, found while making the 808s (`tools/trap`): **a) the way a slide takes.** Glide is a straight line in semitones over one fixed time; an 808 wants a curve (fast first, settling at the end), a time per semitone as a choice, and a time in beats. For the stems `global.glide` was moved before every slide. **b) A fall of pitch of its own:** start in semitones, time and curve, heard only on a note that is struck. Now it takes two envelopes and two matrix slots, and the depth is a share of 96 semitones. (Points c, grit out of the low tone itself, and d, the wave that starts anew, are in 1.4.0.)

## Qualities and tangents (`tools/tangent`, since 1 January)

"4 dB less shine, everything else the same": a sound is played with the notes of its song, every smooth knob and every amount of the matrix is turned a little, the table of what each of them moves is made, and several small turns are calculated that bring only the wish.
What it is, the numbers of ten sounds and what does not work: `Labs/Sound-Design-Lab/docs/TANGENTS.md`; Ichor's part: `tools/tangent/README.md`. Seven pairs made with it were round S25, answered on 2 January; their folders in `Labs/storage/sound-tests/s25` stay
as they are (`"given"` in `tools/tangent/pairs.json`). **Five variants Lionel took or wants for another part of a piece** lie in `Presets/NotReleased`, each with where it came from and what it is meant for: `Presets/README.md`.
**In the drawer for a second round, with ONE question for each pair** (Lionel skips second questions): `10-banked-coals-movement`, `15-banked-coals-middle`, `16-loose-latch-edge`, `12-golden-hour-tail`. Found and not built: the roughness of Yard Dog (6), the width of Struck Flint (17), the air of Bed of Air (19).
**Two states of one sound with a move between them:** planned, not built. One macro can carry it for tones in the plugin as it is; growls need something new. Plan, numbers and effort: "Two states of one sound" in TANGENTS.md.
The trap songs play Hot Floor with its torn part 5 dB lower (`fx.util.gain = -5`) than the factory sound has it. That is the sound Lionel knows.

## What the check of 1.4.0 found, for the version after it

None of it held the release up. Only in the source, and only when there is other work there anyway; no build for these alone. The numbers are the checker's.

1. **RESTART, a released note struck again 10 to 25 ms later** (Mono and Legato, G1 and C0, a sine sub like Plain Sub): above 250 Hz the stroke reaches -26.5 to -28 dB under the peak of the note, against -31 to -33 after silence. That is up to 5 dB more knock than point 1 of `CLAIMS.txt` says; what was measured there, and what `knock()` in `tests/test_anew.cpp` holds, are notes that touch. Either the tail of the old wave goes away more gently in this case (`Voice::beginAnew`, `blendAnew`), or the claim is worded accordingly. Either way `knock()` should get this case.
2. **A2 struck again 15 to 25 ms after letting go** is up to 8 dB sharper above 1 kHz than after silence, with RESTART on or off, and already in 1.3.1. So it is not new, and older songs have it: any change there must stay behind a new sound version (`kSound` 3).
3. **Little room at the top.** With all macros at 100 % on 16 keys Struck Flint peaks at -0.1 dBFS, Banked Coals and Cold Stairwell at -0.7. Nothing goes over. Keep it in mind when a later sound is made louder: measure it with all macros up and many keys, not only with the phrase of `--check`.
4. **GRIT in Plain Sub moves the tone by 0.045 dB at C1**; `CLAIMS.txt` says 0.03 at most (point 8). Words only, for the next claims.

## Commands

```sh
B=/tmp/ichor-build                                                              # outside the repository
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release                                   # universal arm64;x86_64
cmake --build "$B" --target ichor_render ichor_tests -j 2
ctest --test-dir "$B" -R '^test_' --output-on-failure                           # 23 core/DSP/lab tests
arch -x86_64 "$B/test_lab"                                                      # Intel mode check
# bit-identical check against an older version (copy the presets to scratch first so binaries never touch Documents)
cp -R Presets/Factory "$B/presets"
tools/check_same.sh /path/to/old_ichor_render "$B/ichor_render" "$B/presets"
# interface, drawn into images: everything reachable, nothing overlaps, nothing stale; then the live pictures; then every control at bad moments (15 minutes)
"$B/ichor_shots_artefacts/Release/ichor_shots" --layouttest
"$B/ichor_shots_artefacts/Release/ichor_shots" --viztest
"$B/ichor_shots_artefacts/Release/ichor_shots" --viztest Layouts
```

## Traps

* Built binaries must not read or write inside `Documents`, `Desktop`, or `Downloads` (macOS opens permission dialogs): copy patches into a scratch directory with shell commands first.
* Never touch `~/Library/Audio/Plug-Ins`, `~/Library/Audio/Presets/Musicalbasics`, Live, Logic, or `Labs/keys.env`. `ICHOR_INSTALL` stays `OFF`. Never run `auval -a`.
* Parameter ids, defaults, choice ordering (`Source/core/Names.h`), and `paramGeneration()` (`Source/core/Params.h`) are permanent; new parameters go at the end with the next generation (6 after 1.4.0) and off by default. `test_params` fails if a released one moves: correct the source, not the table.
* Effects are not all in one block of parameters any more: Mouth and Grinder stand behind the step patterns. Always go through `P::fx(unit, p)` and `P::fxBase(unit)`.
* A new parameter needs a place in **all five** layouts, or `--layouttest` fails. `StrikePanel`, `StepsPanel`, `MouthShapes`, `MouthView` and `GrindView` in the kit do it for these. A new source also needs its place in the three pictures (`Source/ui/viz`): they count springs and seeds by number.
* `FM Noise` is silent while the noise is off, and `fx.comp.low/mid/high` are levels, not depths ([LAB.md](LAB.md)). Both have cost us a sound already.
* Only entry points may be exported from the plugin bundles (`Source/plugin/exports_*.txt`, verified by `symbols_vst3` and `symbols_au`).
* No real windows or audio output in tests (`ichor_shots` renders offscreen). How many jobs, and when to wait: `../../tools/SPEED`.
* Always name files explicitly in git (`git add FILE`, `git commit --only FILE`); never `git add -A`, `stash`, `reset --hard`, or force-push.

## Who decides

* **Lionel:** how anything sounds, which growls and presets stay, spending ElevenLabs credits, real windows in Live and Logic. Nobody here can hear: report measurements only.
* **The commander:** installing, order of work, rounds, limits, and releases.
