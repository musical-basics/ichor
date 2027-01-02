`Factory`: the presets that are built into the plugin, one text file each. Format: docs/PATCH_FORMAT.md.
Check them with `ichor_render --check Presets/Factory`.

`NotReleased`: finished sounds that are not built in, because Lionel did not take them or has not judged them. They wait here; nothing reads them but `tools/trap/lines.py`.
Since 2 January also the variants below.

## Variants Lionel took, beside their originals

One quality of a factory sound turned with the table of `tools/tangent`, everything else as it was, equally loud. They stand beside the original and never in its place. Lionel took them in round S25 of the sound design lab (2 January 2027) in the song named here.
"Meant for" is Lionel's where it is in quotation marks; what stands in brackets is our guess.

| Sound (`NotReleased/`) | Beside | What is other | From | Meant for |
|---|---|---|---|---|
| `Bass/hot-floor-less-body` | Hot Floor | overtones from 110 to 450 Hz 4.1 dB softer than in the beat, 8.7 dB softer than in the factory sound: in the beat its torn part is 5 dB lower than there | S25.1, taken over the original | the trap beat of L54.1, under the figure |
| `Lead/kite-string-more-edge` | Kite String (Kite Crowd in the rounds) | 1.4 to 4 kHz 2.2 dB stronger | S25.3, taken over the original | the half-time drop of S19.1 |
| `Lead/kite-string-less-edge` | Kite String | 1.4 to 4 kHz 3.9 dB softer, the shine stays | S25.4, taken over the plain Cutoff knob and the original | "A's sound works but in different parts of the piece probably" (a verse, or behind a voice) |
| `Bass/rusted-hinge-narrow-mouth` | Rusted Hinge | the mouth opens 0.18 octaves less far, a third of its way | S25.5, taken over the original | the growl drop in eight bars, L53.1. In other bars of it 0.14 octaves are left and the width changes by 4 dB |
| `Synth/cold-stairwell-longer-tail` | Cold Stairwell | what rings after the notes 4.6 dB stronger, the ends of the notes 1 dB | S25.7, no side taken: "A version works but i also like C (the original) so use them for diff parts of the piece"; in S25.6 the original was taken over it | another part than the original (one with room: a break, the beginning) |

Played with the notes of their songs they are the sounds of the round: what differs lies 119 dB or more below them (Rusted Hinge: with the wheel at rest; the factory sound has the wheel where the sound in the song has macro 8). The two leads are 0.5 dB louder than in the round, as the factory Kite String is.
`ichor_render --check` calls three of them near-duplicates, which they are on purpose, and the longer tail 0.4 dB too soft for the list. That has to be decided before any of them goes into a release.
