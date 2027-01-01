# tools/tangent: "less shine, everything else the same", for Ichor

What it is, the qualities and how the calculation goes: `Labs/Sound-Design-Lab/docs/TANGENTS.md`. Here stands what only Ichor needs.

| | |
|---|---|
| `ichor.py` | plays one sound with the notes and the knob moves of some bars of a song, through `ichor_render --serve`; says which knobs may be turned (smooth ones and every amount of the matrix; not the tune, the loudness, the voices, or what the song moves itself); writes the sound with knobs moved |
| `vessel.py` | the sound, the notes and the automation of a track in a `.vessel` project, and the way back with another sound in it |
| `song.py` | renders such a project with the released plugins, in a scratch folder |
| `sounds.py` | the sounds Lionel has taken, and where |
| `run.py` | `table SOUND`, `can SOUND` (what the table says is possible), `wish SOUND QUALITY AMOUNT` |
| `page.py`, `pairs.json` | the folders for a listening page: C as it is, A less, B more, and one pair "several knobs a little against one knob" |
| `selftest.py` | the tests, half a minute |

`ICHOR` names the `ichor_render` to play with (default: that of release 1.4.0 in the worker's scratch folder; `tools/render_cli.cpp` builds it), `TANGENT_WORK` the folder for everything that is kept.
