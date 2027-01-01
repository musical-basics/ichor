# Ichor for the Sound Design Lab

One-page guide to `ichor_render` for L0 parameter inspection, L1 exact patch edits, and repeatable rhythmic growl phrases. Work in a scratch folder (`W`) and copy presets there first; do not point `ichor_render` at files inside `Documents`.

```sh
R=/path/to/ichor_render
W=$(mktemp -d)
cp Presets/Factory/Bass/sump-growler.ichor "$W/"
```

## Five commands that work

### 1. Export the L0 parameter catalog (`--params --json`)

Lists every parameter (511 total, `version: 5`, `sound_version: 2`; the first 428 are those of 1.1.4, the first 487 those of 1.2.1, the first 505 those of 1.3.1, in the same order) with `id`, `name`, `group`, `type`, `range`, `step`, `default`, `unit`, `origin`, `reference`, `scale` (`linear`/`log`/`pow`/`int`/`choice`/`bool` + formula), `choices`, `modulatable`, plus top-level `mod_sources` and `fx_units`. Plain `--params` keeps its text output unchanged.

```sh
"$R" --params --json > "$W/params.json"
```

### 2. Guarded L1 parameter edit (`--edit`, `--expect`, `--set`, `--save`)

Checks every `--expect` against the loaded patch before applying any `--set`. Accepts bare numbers in plain units (`Hz`, `s`, `dB`, `0..1` fraction, `semitones`, `cents`, `octaves`, `deg`, `pan`, `ratio`, `bits`) or matching suffixes (`kHz`, `ms`, `%`, `st`, `ct`, `oct`, `L`/`R`). Unknown id, out-of-range value, wrong unit (e.g. `osc1.cutoff=500ms`), fractional integer, or unmet `--expect`: nothing is written or rendered, stderr prints one sentence explaining why, and exit code is non-zero. Loading and saving again produces the exact same bytes.

```sh
"$R" --edit "$W/sump-growler.ichor" \
  --expect osc1.cutoff=420 --expect fx.dist.mode="Diode 1" \
  --set osc1.cutoff=680Hz --set fx.dist.drive=55% \
  --save "$W/sump-edited.ichor"
```

### 3. Edit modulation matrix routes by name (`--mod-add`, `--mod-set`, `--mod-remove`)

Routes use either shell-safe colons (`source:dest:amount[:bi|:uni][:aux=src]`) or quoted patch syntax (`"source -> dest : amount [bi] [aux=src]"`). Depth is in `-1..1` (or `-100%..100%`) in destination normalized space. Adding a duplicate `(source, dest, aux)` or targeting a non-modulatable parameter or a full 32-slot matrix is refused; `--mod-set` and `--mod-remove` refuse if no route matches or if multiple routes match without `aux=`.

```sh
"$R" --edit "$W/sump-edited.ichor" \
  --mod-set lfo1:osc1.cutoff:0.55 \
  --mod-add macro2:fx.dist.drive:0.4 \
  --mod-remove velocity:global.volume \
  --save "$W/sump-routed.ichor"
```

### 4. Render a repeatable rhythmic growl phrase from JSON (`--phrase`)

A phrase file holds `bpm` (20..999), `unit` (`"seconds"` default or `"beats"`), `tail` (seconds), `vel` (0..1), `wheel` (0..1), initial `macros` (`"1".."8"` or `"macro1".."macro8"`), optional `loop` (`{"beats": 8, "times": 2}`), `notes` (`note`, `start`, `length`, optional `vel`), and `moves` (`at`, `id` = `"wheel"`, `"bend"`, `"pedal"` (the sustain pedal, 1 down, 0 up), or any parameter id, `value`). Running the same render twice produces bit-identical WAVs.

```sh
cat > "$W/phrase.json" <<'EOF'
{
  "bpm": 145,
  "unit": "beats",
  "tail": 0.4,
  "vel": 0.95,
  "wheel": 0.0,
  "macros": { "1": 0.5, "2": 0.6 },
  "notes": [
    { "note": 29, "start": 0.0, "length": 0.75, "vel": 1.0 },
    { "note": 29, "start": 1.0, "length": 0.5 },
    { "note": 32, "start": 1.5, "length": 0.5 }
  ],
  "moves": [
    { "at": 0.0, "id": "macro2", "value": 0.35 },
    { "at": 0.5, "id": "macro2", "value": 0.85 },
    { "at": 1.0, "id": "wheel",  "value": 0.75 },
    { "at": 1.5, "id": "bend",   "value": -0.5 }
  ]
}
EOF
"$R" --render "$W/sump-routed.ichor" "$W/growl.wav" --phrase "$W/phrase.json"
```

### 5. Atomic edit, save, and render in one call

Edits (`--set`, `--mod-*`) are saved to `--save` while phrase `macros` and `--macro` apply only to playback. If any check or edit fails, neither the WAV nor the saved patch is written.

```sh
"$R" --render "$W/sump-routed.ichor" "$W/growl-louder.wav" \
  --phrase "$W/phrase.json" \
  --expect global.volume=-5.9dB --set global.volume=-3.5dB \
  --save "$W/sump-louder.ichor"
```

## Three things that are easy to get wrong

* **`FM Noise` needs the noise switched on.** The warp takes its signal from the noise section: with `noise.on = Off` it does nothing at all. Use `noise.on = On` with `noise.level = 0` when only the warp should hear it. The same holds for FM and RM from another oscillator: it has to be on, its level does not matter.
* **`fx.comp.low`, `mid` and `high` are levels in dB, not depths.** They turn the three bands up or down after the compressor. How hard it works is `ratio` and `thresh`.
* **Repeating a phrase with step patterns** (since 1.2.0): a pattern moved by `Hits` counts through the phrase. `stepN.restart` decides when it begins again; for a loop of 4 bars take 1, 2 or 4 bars.
