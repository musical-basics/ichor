# Building a layout

A layout is one file, `Source/ui/layouts/<Name>.cpp`, exporting `ui::<name>Layout()`. It defines a `Theme` subclass (palette, fonts, draw hooks)
and a `Layout` subclass that arranges widgets from `Source/ui/kit`. No synth logic, no raw parameter handling.

The user's choice is saved as an index into `ui::layouts()`, so new layouts go at the end of that list. `ui::kLayoutMenu` sets the order in the menu; its
first entry, Stage, is what a new user sees.

All five layouts drive the same synth, so each must reach **everything**, in however many pages suits its concept:

* Oscillators A, B, C: on, table, graph, position, octave/semi/fine, keytrack, level, pan, phase, random, unison voices/detune/blend/width,
  both warp slots with amounts, and **each oscillator's own filter** (on, type, graph, cutoff, res, drive, var, mix, key), route
* Sub (on, shape, oct, semi, level, pan, route), Noise (on, type, level, pan, tone, width, key, route)
* Strike: on, type, route, picture and fifteen knobs (`StrikePanel` has everything in one piece, `StrikePanel::used` says which knobs do something for this type). Grid shows it in the tile of the step patterns: a button switches, and a sound that uses it opens it
* Main filter: on, type, graph, cutoff, res, drive, var, mix, key
* Envelopes 1-4: graph plus delay/attack/hold/decay/sustain/release (curves can be graph-only)
* LFOs 1-8: editor, rate/sync, mode, phase, delay, rise, smooth
* Step patterns 1-4: editor, move by, step length, number of steps, glide, restart (`StepsPanel` has everything in one piece)
* All mod-source chips (envelopes, LFOs, step patterns, velocity, note, wheel, bend, aftertouch, random, alternate, constant) reachable for dragging while the
  oscillators and filters are visible; macros 1-8 (knob, name, chip)
* Matrix, FX order plus every FX unit's panel (use EqView for the EQ, FilterView for the FX filter, MouthView for the Mouth and GrindView for the Grinder where there is room; the eight shapes of the Mouth are not in its panel: MouthShapes)
* Arpeggiator: on, mode, rate, gate, octaves, swing, latch, pattern, length, velocity amount, chance, transpose, step editor
* Global: volume, polyphony, voice mode, glide + glide mode, bend up/down, velocity sensitivity, tune, transpose, limiter, vary
* PresetBar + PresetBrowser, LayoutSwitcher (always visible), meter, keyboard

Design rules

* Real hierarchy: the things people touch most (position, cutoff, level, macros) are largest. Sections that are off look off (dim their widgets).
* A strict spacing system and aligned baselines. No overlapping, clipped or truncated text at 100% zoom; smallest text about 10 px; contrast at
  least 4.5:1 for text that matters.
* It must look designed, not generated: no default-dashboard look, no decoration without a job, and it must not imitate any commercial
  synth's artwork or trade dress. The name on it is ICHOR.
* Follow kit minimum sizes (top of `Controls.h` and `Displays.h`).
