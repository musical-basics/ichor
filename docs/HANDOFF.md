# Handoff, 31 December 2026, morning

For whoever builds on. Contributor contract: [WORKERS.md](WORKERS.md); overview: [README.md](../README.md); patch format: [PATCH_FORMAT.md](PATCH_FORMAT.md); Sound Design Lab CLI: [LAB.md](LAB.md); keys and Strike: [KEYS.md](KEYS.md); growls: [GROWLS.md](GROWLS.md) (pairs, line 1.5), [GROWL_GAPS.md](GROWL_GAPS.md), [GROWL_RECIPES.md](GROWL_RECIPES.md), [GROWL_REFERENCES.md](GROWL_REFERENCES.md); what v0.2 changed: [V0.2.md](V0.2.md). This page only says where things stand.

## State

* **Installed at Lionel's:** 1.2.1, since 31 December. **Built, checked, not installed:** 1.3.1 (`release/1.3.1/`, not in git, with `CLAIMS.txt`). 1.3.0 passed its check with weaknesses; 1.3.1 mends those and passed on 31 December. Leave `release/1.2.1` and `release/1.3.0` as they are.
* **New in 1.3.1**, against 1.3.0 (`e264098`), and nothing else ([V0.2.md](V0.2.md), last table): seven new growls 3.5 to 4.4 dB lower, at the loudness of the older basses; no click when another key is struck in Mono while a Strike note rings; a loud Reed stays below -1 dBFS;
  what the docs said about the dogs and about SHARE is corrected. **The files in `tools/growl/pairs` are no longer links to the factory sounds:** they keep the louder level of 1.3.0, because First Sketch and the lab read them.
* **New in 1.3.0**, against 1.2.1 (`ea5ddd6`), all of it off in older sounds:
  - **Strike** (`strike.*`), a source that is hit once and rings by itself: string, tine, reed, pluck. 18 new parameters at the end (505 now), parameter generation 4, `sound` stays 2, parameter list version 4. A page or tab in every layout, and in the three live pictures.
  - `ichor_render --moves` and phrases know the sustain pedal: id `pedal`, 0 or 1.
  - **14 new factory sounds (144 now):** four keys (Harbour Lamplight, Tin Roof Sunday, Wool and Walnut, Linen Strings); three basses out of round S8 (Steel Tongue, Bent Girder, Loose Gearbox, as they sounded there);
    the growls that share phrases (Dirty Robot, Hydraulic Jaw, Rust Throat, Bolt Cutter, Trip Hammer), and Yard Dog in two new versions (Yard Dog, Junkyard Dog).
* **Beside the plugin:** `tools/growl/pair.py` and `tools/growl/pairs`, two growls that share a phrase. **They lost in L34:** two growls inside one hit do not mix, each alone is fine. They stay in tools; the next try is turns of two bars (`*-turns-*.pair`; [GROWLS.md](GROWLS.md)).
* **For the next version, in the source and not in 1.3.1: eight new factory sounds (152 now)**, at the level of the older ones. The winners of L37: Banked Coals (warm pad), Kite String (saw lead), Struck Flint (pluck), Shutter Light (gated pad). Out of the mixes of L40: Fighting Kite, Kite String with 15 % of a biting sync under it (macro BITE); `--check` flags the two as near-duplicates, and with BITE at 0 they are nearly the same sound. For trap (`tools/trap`): Short Fuse and Night Freight, two 808s, one short and one that stays and slides. Out of S19: Rusted Hinge, the growl of the drop Lionel took, and a fifth macro for Kite String, CROWD, which lets a phrase grow from five voices to fifteen (`tools/synths/s19/lead-crowd.ichor`; at 0 it is the sound of L37.3 to the bit, so there is no second preset for it). The version number still says 1.3.1; raise it with the release.
* **Synths that are not growls:** [tools/synths](../tools/synths/README.md): the sounds of L37, what Lionel took, what First Sketch v0.3 takes from there and how loud, and the programs that make `demos/synths-1` (L37), `demos/song-v0.3` (sub and build), `demos/synths-2` (who leads in a drop, L40) and `demos/song-top-line` (offer h of First Sketch with Fighting Kite). In [tools/synths/s17](../tools/synths/s17/README.md): pairs 1 to 3 of round S17 and two sounds for pair 5.
* **Material for v0.2** (not in git): `demos/keys-1`, `demos/growls3` (L34), `demos/synths-1` (L37), `demos/synths-2` (L40), `demos/song-v0.3` and `demos/song-top-line` (both not given yet). The commander decides about them. Nobody has listened to any of the new sounds but the three of S8 and, in an earlier form, the growls of L25.
* **Decided:** Loose Gearbox, Steel Tongue and Bent Girder have more between 80 and 200 Hz than line 1.5 allows and stay as Lionel chose them in S8. The line holds for new sounds ([GROWLS.md](GROWLS.md)).
* **Half done, unchanged since 29 December:** reference tuning (`tools/growl/tune.py`, [GROWL_REFERENCES.md](GROWL_REFERENCES.md)): twelve requests are written, none sent (key missing, Lionel's approval missing).

## Next, in this order

1. If Lionel wants 1.3.1, it is installed, `auval` runs, and the two window tests (`--viztest Window`, `LayoutWindow`).
2. After the release: write the 18 new parameters into `tests/params_table.h` (`test_params --new` prints them). From then on they are permanent.
3. Lionel hears v0.2 as a whole. What they say about the keys decides whether Strike gets the rest of a piano: all free strings answering the pedal, half pedal, soft pedal ([KEYS.md](KEYS.md)).
4. Still missing in the engine, in our order: switching patterns by key while playing, and printing and cutting inside the plugin.
5. Also missing, found while making the pairs of S17 (`tools/synths/s17`): **an envelope that knows how long the note is.** A chord that swells right up to the next one needs an attack as long as the chord; envelopes have seconds only, so long and short chords had to be rendered apart. Times in beats for ATTACK, HOLD and DECAY would do for most of it; an attack that ends when the note ends needs the length of the note, which a plugin does not know in advance.
6. Also missing, found while making the 808s (`tools/trap`): **a) the way a slide takes.** Glide is a straight line in semitones over one fixed time; an 808 wants a curve (fast first, settling at the end), a time per semitone as a choice, and a time in beats. For the stems `global.glide` was moved before every slide. **b) A fall of pitch of its own:** start in semitones, time and curve, heard only on a note that is struck. Now it takes two envelopes and two matrix slots, and the depth is a share of 96 semitones. **c) Grit out of the low tone itself, while the low tone stays as it is.** An ordinary drive makes the fundamental 1.6 to 4.6 dB louder when it is turned up. KEEP LOW of the Grinder holds it exactly (measured: no change from DRIVE 0 to 1), but then a plain sine below that line gets no grit at all, because nothing of it is driven. Missing is a copy of the low band that is driven and heard only above the line. `tools/trap/hot-sub.ichor` does it with a second oscillator. **d) The wave starts anew on every struck note, also in Mono and Legato.** Now it goes on where it was if the voice before it still sounds, so a kick under it meets another phase each time; the stems end every note 42 ms before the next stroke to get round it.

## Proposal for 1.4.0 (1 January 2027; not decided, no release)

Since 1.3.1 nothing in the engine has changed; new are sounds only, eight of them in the source. What Lionel took is in, what Lionel has not heard or not taken is named as that.

| | Sound | What Lionel said |
|---|---|---|
| **Taken** | Banked Coals, Kite String, Struck Flint | L37.1, L37.3, L37.4; the three are in the source already |
| | **Rusted Hinge** | S19.3, as the growl of the whole drop with Wide Steps; no words, and not compared as a sound alone |
| | **CROWD**, the fifth macro of Kite String | S19.1, grown until the highest note, over a jump and over five voices throughout |
| | Bed of Air (`tools/synths/s17/air.ichor`) | S17.5, S19.2 without gusts; "actually maybe just tone down the wind a bit in terms of volume". Needs named macros (LEVEL first) |
| | Cold Stairwell, Loose Latch (`tools/trap`) | the figures of the trap beats: L47.1, L48.1, L48.2, L51. Need 8 to 10 dB more to sit among the other sounds |
| | Plain Sub (`tools/growl/pairs/sub.ichor`) | L47.3, over both 808s |
| **Not judged by themselves** | Fighting Kite | made after Lionel's mixes in L40, not heard as one sound |
| | Shutter Light | L37.4 B, not taken, "B is also a nice effect" |
| **Lost once, kept** | Short Fuse, Night Freight | L47.3, one answer |
| **Waits for an answer** | Black Crane | with the small trap piece |
| | Hot Floor, Under The Latch | trap-4 |
| **Stays in tools** | Ratchet Wheel, Keyhole, Cellar Light, the gusts | asked and not taken |

**In the engine, if it is to be more than sounds,** in this order, every new parameter at the end of the list and off in older sounds: the wave that starts anew on every struck note (6d; the plain sub lies under every trap beat, and now the program has to cut its notes), envelope times in beats (5), grit out of the low tone (6c), a fall of pitch and a curve for slides (6a, 6b; the 808s lost, so last).

**Before a release:** the 18 parameters of 1.3.0 go into `tests/params_table.h`, the version number goes up, the universal build and all checks of 1.3.1 run again. 1.3.1 itself is released and not installed; 1.4.0 could take its place.

## Commands

```sh
B=/tmp/ichor-build                                                              # outside the repository
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release                                   # universal arm64;x86_64
cmake --build "$B" --target ichor_render ichor_tests -j 2
ctest --test-dir "$B" -R '^test_' --output-on-failure                           # 22 core/DSP/lab tests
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
* Parameter ids, defaults, choice ordering (`Source/core/Names.h`), and `paramGeneration()` (`Source/core/Params.h`) are permanent; new parameters go at the end with the next generation (5 after 1.3.0) and off by default. `test_params` fails if a released one moves: correct the source, not the table.
* Effects are not all in one block of parameters any more: Mouth and Grinder stand behind the step patterns. Always go through `P::fx(unit, p)` and `P::fxBase(unit)`.
* A new parameter needs a place in **all five** layouts, or `--layouttest` fails. `StrikePanel`, `StepsPanel`, `MouthShapes`, `MouthView` and `GrindView` in the kit do it for these. A new source also needs its place in the three pictures (`Source/ui/viz`): they count springs and seeds by number.
* `FM Noise` is silent while the noise is off, and `fx.comp.low/mid/high` are levels, not depths ([LAB.md](LAB.md)). Both have cost us a sound already.
* Only entry points may be exported from the plugin bundles (`Source/plugin/exports_*.txt`, verified by `symbols_vst3` and `symbols_au`).
* No real windows or audio output in tests (`ichor_shots` renders offscreen). How many jobs, and when to wait: `../../tools/SPEED`.
* Always name files explicitly in git (`git add FILE`, `git commit --only FILE`); never `git add -A`, `stash`, `reset --hard`, or force-push.

## Who decides

* **Lionel:** how anything sounds, which growls and presets stay, spending ElevenLabs credits, real windows in Live and Logic. Nobody here can hear: report measurements only.
* **The commander:** installing, order of work, rounds, limits, and releases.
