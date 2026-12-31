# The live pictures

`Source/ui/viz` holds three pictures of how a sound is made, each true to one question:

| | question | file |
|---|---|---|
| **River** | *Where* does the sound change? | `River.cpp` |
| **Lifeline** | *When* does it change? | `Lifeline.cpp`, `LifelineRecord.cpp` (what it remembers) |
| **Organism** | *Who* is changing it? | `Organism.cpp`, `OrganismParts.h` |

**Ground rule: honest pictures.** Everything drawn comes from the real signal or real modulation values. No decorative motion. Someone who
doesn't know synthesis should be able to point at the screen and say what each part does to the sound.

## How to read them

* **River**: the sound flows from the left to the right, low notes at the bottom, high ones at the top, brighter is louder. Every oscillator is a spring, and so is what Strike hits,
  filters are gates that lean away from what they hold back, the amp is a sluice, every effect a line the stream passes. Modulation runs along the top and
  drops onto what it moves. Everything travels at one speed (`RiverMap::kSpeed`), so what is seen at the right end was made about 0.9 s earlier.
* **Lifeline**: one note from key down to silence. Thickness is loudness (left ear above, right ear below), the strands are the spectrum, bass in the
  core. Below it one ribbon per modulator; strings tie its peaks to what they do to the body. What rings after the voices have ended is grey. Keys within
  30 ms are one chord; a key within 0.6 s of the last one (2.5 s with the arp) joins the same life. Before the first note the dashed lines are a forecast,
  calculated by the engine's own modulators.
* **Organism**: the oscillators in the middle, around them the main filter as a wall, the amp as a skin that opens with the note, and one ring per effect.
  The angle is the pitch, bass below, treble above, left and right ear on their sides. On the left everything that moves the sound, thicker arms pull
  harder.

What they cannot show exactly: after distortion, bitcrusher or frequency shifter the colours (which oscillator a tone came from) are an estimate. With a chord
the modulation shown is that of the newest note. Lifeline draws the five strongest modulators and one filter line, Organism names the rest as "and n more".

## What they are built on

* `ichor::Probe` (`Source/dsp/Probe.h`): written by the audio thread while something is watching. Stereo audio at every stage (`Tap`), about 1500
  modulation frames a second (sources, LFO phases, envelope stages, voices, and in `routed` / `fxRouted` exactly what each matrix slot adds), and
  note events on their exact sample. Taps up to `TapMainOut` are *in front of* the amp envelope; `TapFxIn` and `TapDirect` come after it.
* `Watch`: the message-thread side. `advance()` runs after it has been updated. `fresh()` and `events()` are everything new since the last frame,
  `recent()` about two seconds, `bands(tap)` the spectrum now, `bandsAt(tap, time, out)` at any moment of the last third of a second,
  `partials(tap, hzPerBin)` a fine linear spectrum. All 27 taps together cost about 1 ms a frame.
* `Influence`: which sources move a parameter, how much, ranked, as sentences with real units. `kLoudness` stands for what the amp does to the note.
  `causes(param, frames)` works on any stretch of frames, so it also explains the past. Cutoffs are quoted as heard, key tracking included.
* `Visual`: the base class. Draw in `picture()` inside `stage()`; `say()` fills the two caption lines below it; `onEdit(param)` opens the page where a
  parameter is edited (`kLoudness`, any parameter; for an envelope or LFO pass one of its parameters, for a macro its own, for velocity and the like
  the amount of the slot that uses it, `P::amt(slot)`).

## Rules

* Colours, type and surfaces come from `ctx.theme`, sources from `theme.sourceColour()`, parts of the sound from `tapColour()`. No fixed colours, so any
  layout can host a picture. Stage is the first host: black, off-white, one vermilion, no boxes, alignment instead.
* Smallest text 10 px. Text goes through `ui::detail::drawFit`.
* Time is the engine's (`watch.now()`, `watch.elapsed()`), never the wall clock, so pictures are the same however often they are drawn.
* The host may stop calling the engine, change the sample rate, or load another sound at any moment.
* Under 10 ms a frame at 2x while playing (`ichor_shots --framecost --layout 3 --page n`). Repaint only what changed; keep still parts in an image.
* Point: the element and everything that affects it light up, the rest dims, one plain sentence explains it. Click: `onEdit`.
* Silent: a calm picture that still shows the structure.

## Looking and checking

```sh
ichor_shots out --layout 3 --page 2 --preset f.ichor --notes 36 --hold 1.5 --times idle,0.03,0.4,1.4,1.7 [--point 600,300] [--click 600,300]
ichor_shots --explain f.ichor --at 0.5        # every cause as a sentence
ichor_shots --viztest [River]                 # tools/viztests/*.cpp
```

In Stage, River, Lifeline and Organism are pages 2, 3 and 4.
