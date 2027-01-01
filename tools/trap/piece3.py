"""The stems of the small piece of trap-3, versions A and B: sub, melody, figure, door. The notes are Talos's and the composition worker's (trap-3/lines/3A-ichor.json, 3B-ichor.json).

python3 piece3.py          -> Labs/storage/sound-tests/trap-3/ichor/3A-*.wav, 3B-*.wav, piece.json
48 kHz, 24 bit, no limiter, 150 quarters at 148 BPM, the first sample is quarter 0. A and B have the same gain in every part."""
import lines as L
from lines3 import *
LEAD = (HERE / "lead.ichor").read_text(); PEAK = -7.0


def main():
    dry = lambda t: setting(t, global__limiter="Off"); L.OUT = THREE / "ichor"; L.OUT.mkdir(parents=True, exist_ok=True); D = {v: json.loads((THREE / f"lines/3{v}-ichor.json").read_text()) for v in "AB"}; doc = {}; bpm = 148
    trap2, _ = same_gain(dry(LATCH), trapdoor(), [(0, "macro3", .5), (39.95, "macro3", 1)], 140, TWO / "ichor/2A-figure.wav"); sub = setting(SUB, **STEM, env1__attack=0.005)
    how = dict(sub=(sub, (), "the plain sub of the dubstep drops: a sine"), melody=(setting(dry(LEAD), global__glide=0), (), "Black Crane, no slides, every note struck anew"),
               figure=(dry(FIGURE), [(0, "macro1", .7), (7.9, "macro1", .45)], "Cold Stairwell, darker until 8"), door=(dry(LATCH), [(0, "macro3", .5), (71.95, "macro3", 1)], "Loose Latch, the gain of trap-2; the last note rings longer"))
    for part, (text, moves, words) in how.items():
        x, notes = {}, {}
        for v in "AB":
            n = sorted(D[v][part], key=lambda n: n[1]); notes[v] = apart(n, set(), bpm) if part == "sub" else apart(n, set(), bpm, 15) if part == "melody" else n       # the melody lifts for 15 ms before the next note: struck anew, not heard as a hole
            x[v] = play(text, notes[v], bpm, 150, loop=False, tag="p" + part + v, moves=moves)
        if part == "sub": up = {v: LOW_DB - float(np.mean([level(low(x[v]), n[1] * 60 / bpm + .03, n[1] * 60 / bpm + .13) for n in notes[v] if n[3] == 1])) for v in "AB"}
        elif part == "door": up = dict(A=trap2, B=trap2)
        else: up = dict.fromkeys("AB", PEAK - max(map(true_peak, x.values())))
        for v in "AB": doc[f"3{v}-{part}"] = write(f"3{v}-{part}", gain(x[v], up[v]), bpm, D[v]["samples"], words, [], up[v])
    (L.OUT / "piece.json").write_text(json.dumps(dict(made_by="Plugins/Ichor/tools/trap/piece3.py, Ichor 1.3.1 (release)", file="48 kHz, 24 bit, 150 quarters at 148 BPM, first sample = quarter 0, no limiter", stems=doc), indent=1, ensure_ascii=False) + "\n")


if __name__ == "__main__": main()
