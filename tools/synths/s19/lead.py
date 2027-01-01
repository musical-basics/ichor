#!/usr/bin/env python3
"""S19, pair 1: a lead that is thicker in the second half of its phrase.   python lead.py OUT [PARTS]
After S17.1, where C won, the five voices of the soaring saw, with the note "maybe first half C and then second half A" (A there: fifteen voices, far apart). One macro, CROWD, goes from the one to the other (lead-crowd.ichor).
C: five voices throughout. A is the same until the second half begins; then CROWD grows, and the fifteen voices are reached when the highest note begins. B takes the note by the letter: fifteen voices at once from the first note of the second half.
PARTS: bass, brass, run, drums and lead of C8.5, written by stomp_parts.py: the half-time drop of C4.1 over the drums of halftime-stomp-140, played at 148 BPM. (Until 1 January 2027, 4 am, C and A stood on the drums of growl-drop, which Lionel has thrown out.)"""
import sys
from pathlib import Path
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "s17"))
import thick as T  # noqa: E402
from common import *  # noqa: E402, F403
CROWD = (Path(__file__).resolve().parent / "lead-crowd.ichor").read_text(); FROM, PEAK, END = 8, 13.5, 16          # quarters: the second half, the highest note (G5), the phrase begins again
GROWS = [(FROM + k / 16, "macro5", ((k / 16) / (PEAK - FROM)) ** 0.7) for k in range(round((PEAK - FROM) * 16) + 1)] + [(END - 0.02, "macro5", 0.0)]      # the thickness in cents rises evenly when the knob goes a little faster at first

JUMPS = [(FROM, "macro5", 1.0), (END - 0.02, "macro5", 0.0)]


def cents(x):
    """Thickness of every long note by itself"""
    keep, out = T.NOTES[:], []
    for n in keep: T.NOTES[:] = [n]; out.append(round(T.thick(x), 1))
    T.NOTES[:] = keep; return out


def main(out, parts):
    part = {k: sf.read(parts / f"{k}.wav")[0][:T.LONG] for k in ("bass", "brass", "run", "drums", "lead")}; N = 12          # the first 20 quarters of C8.5, as they follow one another there: the call, and the beginning of the same call again
    under, level = sum(part[k] for k in ("bass", "brass", "run", "drums")), loud(part["lead"]); how = dict(seconds=T.LONG / SR, n=N, extra=0.06, lead_in=0)
    lead = dict(c=takes(T.SAW, T.TUNE, T.BPM, T.LOOP, tag="growc", **how), a=takes(CROWD, T.TUNE, T.BPM, T.LOOP, tag="growa", moves=GROWS, **how), b=takes(CROWD, T.TUNE, T.BPM, T.LOOP, tag="growb", moves=JUMPS, **how)); still = takes(CROWD, T.TUNE, T.BPM, T.LOOP, tag="grow0", **{**how, "n": 1})[0]
    if not np.array_equal(still, lead["c"][0]): raise SystemExit("with CROWD at 0 it is not the soaring saw")
    fader = [level - loud(x) for x in lead["c"]]; mix = {s: [under + gain(x, f) for x, f in zip(v, fader)] for s, v in lead.items()}                     # one fader for all, set on C
    files = {}; files["c"], up = finish(mix["c"][0]); files.update({s: finish(mix[s][0], up=up)[0] for s in "ab"}); half = round(FROM * 60 / T.BPM * SR)
    if any(not np.array_equal(files[s][:half], files["c"][:half]) for s in "ab"): raise SystemExit("the first halves differ")
    notes = {s: [cents(x) for x in v] for s, v in mix.items()}; found = chance("how far the partials spread, cents, highest note (the fourth long one), finished file", {s: [n[3] for n in v] for s, v in notes.items()})
    found.update({"every long note, mean of 12 takes, cents": {s: [round(float(q), 1) for q in np.mean(v, 0)] for s, v in notes.items()}, "loudness of the lead in the second half against C, dB": {s: round(float(np.mean([loud(a[half:2 * half]) - loud(c[half:2 * half]) for a, c in zip(lead[s], lead["c"])])), 2) for s in "ab"}})
    beat = 60 / T.BPM; deliver(out, files, dict(
        pair=1, show="A synthesizer leads over a hard half-time drop, 148 BPM, D minor.", asks="thickness as a movement in the phrase", slot="lead", role="lead", section="train", context="half-time drop with brass chords, 148", c="c.wav", a="a.wav", b="b.wav",
        sentences=dict(C="C: the lead as you took it in S17.1, five voices from beginning to end.", A="A: the same five voices in the first half. In the second half more and more voices join and spread, until the highest note is a crowd of fifteen; then it begins small again.", B="B: the same five voices in the first half, and fifteen at once from the first note of the second half."),
        question="Which lead works better in this drop?", listen="Listen to the second half of the tune. The first half is the same on all sides.", ways=dict(c="lead, a few voices slightly apart", a="lead, grows from a few voices to many over the second half", b="lead, a few voices in the first half and many in the second"),
        one_part="voices of the saw over the phrase", settings_that_differ={"voices of the saw over the phrase": dict(a="CROWD 0 until quarter 8, then growing to 1 at quarter 13.5 (the highest note), 1 until quarter 16, 0 again: 5 voices up to 14 cents apart become 15 up to 45 cents apart", b="CROWD 0 until quarter 8, then 1 at once until quarter 16, then 0 again", c="CROWD 0")},
        matched={"fader of the lead, one for all, dB": round(fader[0], 2), "gain of the whole, one for all, C at -18 LUFS, dB": round(up, 2)}, same="everything until 3.24 s, to the bit; tune, glide, vibrato, filter, echo and hall, beat",
        places=[[round(a * beat, 2), round(z * beat, 2)] for a, z in ((8, 11.9), (13.5, 16))], first_moment=f"{FROM * beat:.2f} s, where the second half begins; the movement needs the first half to stand on", notes=T.NOTES, measured=found, slider=True, together=False,
        seed="fixed beforehand: the take of S17.1", from_="S17.1, C; the movement from Lionel's note there", why_this_way="A is grown over the whole second half and not opened at the peak: in O3.2 and M6.5 Lionel took what grows steadily over what rises steeply at the end, and the note names the halves of the phrase, not its last note."),
        "A lead that grows into a crowd", "C is the sound Lionel took in S17.1, now over the drums of C8.5. A makes the note there come true as one movement of one macro, B by the letter. 8.1 s, 48 kHz, 24 bit, one gain.", "Plugins/Ichor, tools/synths/s19, Ichor 1.3.1 (release)", "sound-design-lab, S19", made_of=dict(beats=["halftime-stomp-140"], growls=[], tunes=["t26"]))
    print(json.dumps(found, indent=1))


if __name__ == "__main__": main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(SCRATCH + "/ichor/syn/d8"))
