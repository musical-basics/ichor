# Handoff, 30 December 2026

For whoever builds on. Contributor contract: [WORKERS.md](WORKERS.md); overview: [README.md](../README.md); patch format: [PATCH_FORMAT.md](PATCH_FORMAT.md); Sound Design Lab CLI: [LAB.md](LAB.md); growls and references: [GROWLS.md](GROWLS.md), [GROWL_RECIPES.md](GROWL_RECIPES.md), [GROWL_REFERENCES.md](GROWL_REFERENCES.md). This page only says where things stand.

## State

* **Finished:** 1.1.4 (`ff8a93f`, `73747db`), repeatable offline exports (`global.vary`), `ichor_render --serve` (`c4267a1`), and the growl measuring/search/tuning pipeline (`03cc2d7`, `8bc0dba`, tested against our own growls). Added the Sound Design Lab L0/L1 CLI interface (`a3c2a39`, `126473a`): `ichor_render --params --json` (428 parameters, list version 2, units, origins, references, scaling formulas, choices, modulatable flags, mod sources and FX units), guarded CLI edits (`--expect`, `--set`, `--mod-add`, `--mod-set`, `--mod-remove`, `--save`, `--edit`), repeatable JSON phrases (`--phrase`), `tests/test_lab.cpp`, and `docs/LAB.md`. No changes to DSP, presets, UI, or plugin parameters; `tools/check_same.sh` passed 130/130 factory presets bit-for-bit on Apple Silicon and Intel mode.
* **Half done:** machine growl and screech recipes (`tools/growl/set1`, [GROWL_RECIPES.md](GROWL_RECIPES.md)) and reference tuning (`tools/growl/tune.py`, [GROWL_REFERENCES.md](GROWL_REFERENCES.md)): twelve requests (`G01`..`G12`) are prepared, none sent yet (API key missing, awaiting Lionel's approval and picks).
* **Not begun:** Sound Design Lab automated growl experiments driving `ichor_render` via L0/L1 change cards and JSON phrases; Listening Room blind pairs for tuned machine growls.

## Next, in this order

1. **Wire the Sound Design Lab to `ichor_render`.** Use `--params --json` as the L0 address table, `--edit`/`--render` with `--expect`, `--set`, `--mod-*`, `--save` as L1 exact operations, and `--phrase` for repeatable rhythmic growl phrases ([LAB.md](LAB.md)).
2. **Growl references and tuning.** Once `ELEVENLABS_API_KEY` is set and Lionel approves spending credits, fetch references with `tools/growl/tune.py ask --send`, record Lionel's picks (`tune.py pick`), tune from `tools/growl/set1`, and send blind pairs (`tune.py pair`) to the Listening Room.
3. **Recipe and sound updates.** Only after Lionel's blind listening verdicts; update [GROWL_RECIPES.md](GROWL_RECIPES.md) alongside any patch changes and leave factory presets untouched unless requested.
4. **Plugin checks and release.** After any change under `Source/core`, `Source/dsp`, `Source/plugin`, or `Source/ui`, build `Ichor_VST3`, `Ichor_AU`, `plugin_family`, and `ichor_shots`, run all `ctest` suites (`test_*`, `symbols_vst3`, `symbols_au`, `plugin_family`, `au_order`), `ichor_shots --viztest`, and `tools/check_same.sh` on arm64 and Intel. Only the Mac debugger installs and runs `auval`.

## Commands

```sh
B=/tmp/ichor-build                                                              # outside the repository
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release                                   # universal arm64;x86_64
cmake --build "$B" --target ichor_render ichor_tests -j 2
ctest --test-dir "$B" -R '^test_' --output-on-failure                           # 16 core/DSP/lab tests
arch -x86_64 "$B/test_lab"                                                      # Intel mode check
# bit-identical factory preset check (copy Presets/Factory to scratch first so binaries never touch Documents)
cp -R Presets/Factory "$B/presets"
tools/check_same.sh /path/to/old_ichor_render "$B/ichor_render" "$B/presets"
# Sound Design Lab CLI (see docs/LAB.md for all five working examples)
"$B/ichor_render" --params --json > "$B/params.json"
"$B/ichor_render" --render "$B/presets/Bass/sump-growler.ichor" "$B/out.wav" --phrase "$B/phrase.json" --expect osc1.cutoff=420 --set osc1.cutoff=680 --save "$B/edited.ichor"
```

## Traps

* Built binaries must not read or write inside `Documents`, `Desktop`, or `Downloads` (macOS opens permission dialogs): copy patches into a scratch directory with shell commands first.
* Never touch `~/Library/Audio/Plug-Ins`, `~/Library/Audio/Presets/Musicalbasics`, Live, Logic, or `Labs/keys.env`. `ICHOR_INSTALL` stays `OFF`. Never run `auval -a`.
* Parameter ids, defaults, choice ordering (`Source/core/Names.h`), and `paramGeneration()` (`Source/core/Params.h`) are permanent; new parameters go at the end with generation 3 and off by default.
* Only entry points may be exported from the plugin bundles (`Source/plugin/exports_*.txt`, verified by `symbols_vst3` and `symbols_au`).
* No real windows or audio output in tests (`ichor_shots` renders offscreen). Wait while `sysctl -n vm.loadavg` first value is above 20, at most `-j 2`, one build/test/render at a time.
* Always name files explicitly in git (`git add FILE`, `git commit --only FILE`); never `git add -A`, `stash`, `reset --hard`, or force-push.

## Who decides

* **Lionel:** how anything sounds, which growls and presets stay, spending ElevenLabs credits, real windows in Live and Logic. Nobody here can hear: report measurements only.
* **The coordinator:** installing, order of work, limits, and releases.
