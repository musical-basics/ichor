# The 808s, subs and dark figures for the trap beats

Made for `Labs/TRAP.md` (trap-1). Ichor 1.3.1 (release). The sounds are not in git: `Labs/storage/sound-tests/trap-1/ichor/`.

* **Short Fuse** and **Night Freight** lost to the plain sub in L47 and are not in the release (`Presets/NotReleased/Bass`): one hits and is gone, the other stays and slides when notes overlap. The third one is the plain sub of the dubstep drops, `../growl/pairs/sub.ichor`.
* `figure.ichor` is Cold Stairwell, a short dark tone for two bars with much room.
* `lines.py` reads the lines the Talos worker wrote (`trap-1/lines/*.json`) and writes every stem: dry, mono, no limiter, first sample = quarter 0, the low tone of a full stroke equally strong in all of them. `stems.json` says what was changed in each sound.

* `lines2.py` does the same for trap-2, where the plain sub carries everything (in L47 Lionel took it over both 808s; one answer, no rule yet): three subs, a low tone under the beginning (`low.ichor`, Cellar Light: one G2 that stands still and opens slowly), and two figures: Cold Stairwell for the long piece, with the octave below in its second half, and a new one on `latch.ichor` (Loose Latch: short, dry, hard), which falls, and climbs when it is turned round.
* `lines3.py` is for trap-3, where the notes of the figures are the question: the figure of beat B with seven notes more and a busier one, the figure of Trapdoor with six notes more, and a second voice that only answers (`answer.ichor`, Keyhole). What a figure had stays where it was and as loud as it was. The program stops if a note stands in the clap or in a silence, or a new one beside the grid of a roll of the hats.
* `lead.ichor` is Black Crane, the voice for the melody of the small piece: two saws and a synced one through a low, driven filter, clipped. Its energy lies between 1 and 4 kHz, above both figures (theirs lies between 250 and 500 Hz); a stroke begins about 3 dB louder than it goes on, a long note opens slowly and begins to shake a little.
* `piece3.py` renders sub, melody, figure and door of the small piece of trap-3 in its two versions, with one gain for A and B in every part.
* `lines4.py` is for trap-4, which asks what makes Trapdoor bolder: `floor.ichor` (Under The Latch, the figure an octave lower, torn), `hot-sub.ichor` (Hot Floor, the plain sub untouched and a torn copy of it above 110 Hz) and two answers by Yard Dog. Hot Floor does by hand what point 6c of the handoff asks of a drive: the low tone stays as it is, whatever GRIT says.

**Measured:** in tune within 3 cents in the stems (0.3 on single notes from E1 to E2); every slide takes the time written for it; equal notes begin at the same point of the wave; true peaks below -6 dB. Nobody has listened yet.

* `lines5.py` is for trap-5: the sub of the small piece of trap-2 on other notes, and a melody in the sound of its figure.

**In the factory list since 1.4.0:** Cold Stairwell (`figure.ichor`, 10 dB louder there), Loose Latch (`latch.ichor`, 8 dB louder), Under The Latch (`floor.ichor`; the short end of LENGTH no longer goes silent in these two, at 50 and 100 %, where they were heard, they are as here), Hot Floor (`hot-sub.ichor`; there every source has RESTART on, and the lines of trap-4 come out the same to the bit) and Plain Sub (`../growl/pairs/sub.ichor`, with RESTART on and a macro GRIT that rests at 0; notes that stand apart come out the same to the bit). The files here stay as they are, because the stems are made of them. Not taken, so only here: Black Crane, Keyhole, Cellar Light.

With RESTART the notes of a sub no longer have to be cut for the wave to begin at the same point (`apart()` in `lines.py` does that for 1.3.1).

What Ichor lacks for an 808 stands in `docs/HANDOFF.md`, point 6 of what is missing.
