# Handoff, 30 December 2026, evening

For whoever builds on. Contributor contract: [WORKERS.md](WORKERS.md); overview: [README.md](../README.md); patch format: [PATCH_FORMAT.md](PATCH_FORMAT.md); Sound Design Lab CLI: [LAB.md](LAB.md); growls: [GROWL_GAPS.md](GROWL_GAPS.md), [GROWL_RECIPES.md](GROWL_RECIPES.md), [GROWLS.md](GROWLS.md), [GROWL_REFERENCES.md](GROWL_REFERENCES.md). This page only says where things stand.

## State

* **Installed at Lionel's:** 1.1.4. **Checked and offered to Lionel, not installed:** 1.2.1 (`release/1.2.1/`, not in git; do not touch it). It takes the place of 1.2.0, which was never installed.
* **For the next version, in the source and in no release:** three factory basses out of round S8, Steel Tongue, Bent Girder and Loose Gearbox (133 factory sounds now), and `tools/growl/set3`, four relatives of Steel Tongue that nobody has heard. No change to the engine or the interface. How it was shown that the three sound as in the round, and the numbers of the four: [GROWL_RECIPES.md](GROWL_RECIPES.md).
* **New in 1.2.0**, all of it off in older sounds: four step patterns that move with hits, notes or the song (`stepN.*`, sources `step1..4`); the Mouth (`fx.mouth.*`), a formant filter with an order of its own;
  the Grinder (`fx.grind.*`), three stages of dirt with a filter and an up and down compressor between them. 59 new parameters at the end (487 now), parameter generation 3, `sound` stays 2, parameter list version 3.
  In all five layouts. Why these three: [GROWL_GAPS.md](GROWL_GAPS.md).
* **New in 1.2.1**, against 1.2.0 (`2ec7906`):
  - Mouth and Grinder stand in front of chorus, delay and reverb in sounds whose effect order does not name them, as long as they are off ([PATCH_FORMAT.md](PATCH_FORMAT.md)).
  - `tests/test_params.cpp` holds every released parameter against a stored table.
  - The first block after loading a sound: another engine plays the sound beforehand, unheard, while it loads (`Source/dsp/Rehearsal`). In Intel mode at 44.1 kHz and 128 samples the first block with a note went from
    103 to 129 % of its time to 9 to 10 % in most runs (28 % once). It costs about 1 ms for each sound and 13 MB for each program that has Ichor open, however many of them.
* **Sounds:** `tools/growl/set2`, eight growls and two screeches made with them, measured against the dirty version of Robot (round S6, pair 1). Not factory sounds, and not heard by anybody.
* **For Lionel:** `demos/growls2` (not in git), four comparisons in a drop, A and B new, C the dirty Robot. The commander puts them into a round.
* **Half done, unchanged since 29 December:** reference tuning (`tools/growl/tune.py`, [GROWL_REFERENCES.md](GROWL_REFERENCES.md)): twelve requests are written, none sent (key missing, Lionel's approval missing).

## Next, in this order

1. If Lionel wants 1.2.1, the Mac debugger installs it and runs `auval` and the two window tests (`--viztest Window`, `LayoutWindow`).
2. Lionel hears `demos/growls2`. What wins is built on; what loses to C in its drop is dropped. The four of set 3 are for comparisons after that. The next release waits for these answers.
3. Growls as dirty as Robot are there, clearly dirtier ones are not: four of eight lie up to 0.03 below it in the lab's number. If Lionel wants more dirt, the Grinder's drives, a lower sample rate and noise in the FM are the levers; change one at a time.
4. Still missing in the engine, in our order: switching patterns by key while playing, and printing and cutting inside the plugin.

## Commands

```sh
B=/tmp/ichor-build                                                              # outside the repository
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release                                   # universal arm64;x86_64
cmake --build "$B" --target ichor_render ichor_tests -j 2
ctest --test-dir "$B" -R '^test_' --output-on-failure                           # 21 core/DSP/lab tests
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
* Parameter ids, defaults, choice ordering (`Source/core/Names.h`), and `paramGeneration()` (`Source/core/Params.h`) are permanent; new parameters go at the end with the next generation (4) and off by default. `test_params` fails if a released one moves: correct the source, not the table.
* Effects are not all in one block of parameters any more: Mouth and Grinder stand behind the step patterns. Always go through `P::fx(unit, p)` and `P::fxBase(unit)`.
* A new parameter needs a place in **all five** layouts, or `--layouttest` fails. `StepsPanel`, `MouthShapes`, `MouthView` and `GrindView` in the kit do it for these.
* `FM Noise` is silent while the noise is off, and `fx.comp.low/mid/high` are levels, not depths ([LAB.md](LAB.md)). Both have cost us a sound already.
* Only entry points may be exported from the plugin bundles (`Source/plugin/exports_*.txt`, verified by `symbols_vst3` and `symbols_au`).
* No real windows or audio output in tests (`ichor_shots` renders offscreen). How many jobs, and when to wait: `../../tools/SPEED`.
* Always name files explicitly in git (`git add FILE`, `git commit --only FILE`); never `git add -A`, `stash`, `reset --hard`, or force-push.

## Who decides

* **Lionel:** how anything sounds, which growls and presets stay, spending ElevenLabs credits, real windows in Live and Logic. Nobody here can hear: report measurements only.
* **The commander:** installing, order of work, rounds, limits, and releases.
