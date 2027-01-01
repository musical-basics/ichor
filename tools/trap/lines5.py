"""The stems of trap-5 that come from Ichor: the sub of the piece of trap-2 on other notes, and a melody in the sound of its figure.

python3 lines5.py          -> Labs/storage/sound-tests/trap-5/ichor/*.wav, stems.json
Everything else is as in lines2.py: the gain of the sub is the one its old line had there, to the last digit, and Cold Stairwell stands as it does from quarter 16 on."""
import lines as L, lines2 as T
from lines import *
FIVE = ROOT / "Labs/storage/sound-tests/trap-5"; L.OUT = FIVE / "ichor"


def sub(line, tag):
    d = json.loads(line.read_text()); bpm = d["bpm"]; notes = apart(d["notes [midi, start, length, velocity]"], set(), bpm)
    return play(setting(SUB, **STEM, env1__attack=0.005), notes, bpm, 110, loop=False, tag=tag), notes, bpm


def main():
    L.OUT.mkdir(parents=True, exist_ok=True); doc = {}; old, notes, bpm = sub(T.TWO / "lines/3-sub.json", "old"); y = low(old)
    up = LOW_DB - float(np.mean([level(y, n[1] * 60 / bpm + .03, n[1] * 60 / bpm + .13) for n in notes if n[3] == 1])); was = sf.read(T.TWO / "ichor/3-sub.wav", always_2d=True)[0]
    print("the old stem again, difference", float(np.abs(gain(old, up) - was).max()))
    d = json.loads((FIVE / "lines/A-sub.json").read_text()); x = gain(sub(FIVE / "lines/A-sub.json", "new")[0], up)
    doc["A-sub"] = write("A-sub", x, bpm, d["samples"], "the plain sub of the dubstep drops: a sine", [], up)
    d = json.loads((FIVE / "lines/B-melody.json").read_text()); x = play(setting(FIGURE, global__limiter="Off", macro1=.45), d["notes"], d["bpm"], 110, loop=False, tag="melody")
    doc["B-melody"] = write("B-melody", gain(x, T.COLD_DB), d["bpm"], d["samples"], "Cold Stairwell as in 3-figure of trap-2 from quarter 16 on, without the octave below", [], T.COLD_DB)
    (L.OUT / "stems.json").write_text(json.dumps(dict(made_by="Plugins/Ichor/tools/trap/lines5.py, Ichor 1.3.1 (release)", file="48 kHz, 24 bit, first sample = quarter 0, dry, no limiter", levels="both gains as in trap-2", stems=doc), indent=1, ensure_ascii=False) + "\n")


if __name__ == "__main__": main()
