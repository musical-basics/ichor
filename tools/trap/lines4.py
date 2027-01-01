"""The stems of trap-4 that come from Ichor, for Trapdoor: a dirty layer under the figure, a sub with overtones, a growl that answers twice.

python3 lines4.py          -> Labs/storage/sound-tests/trap-4/ichor/*.wav, stems.json
48 kHz, 24 bit, mono, dry, no limiter; the first sample is quarter 0. The figure itself is 2A-figure of trap-2 and stays as it is."""
import lines as L
from lines3 import *
FOUR = ROOT / "Labs/storage/sound-tests/trap-4"; FLOOR, HOT = (HERE / "floor.ichor").read_text(), (HERE / "hot-sub.ichor").read_text(); DOG = (BASS / "yard-dog.ichor").read_text()
BPM = 140
# Yard Dog, taken in S12.4. In the hole it speaks alone and has a sine under it: a long bark that closes, and two short ones, the fall of the figure once more. At 37 it is short and sharp and lets the sub carry the low tone, so it stands on the sub's note
BARKS = [(30, 22, .95, .95), (31, 23, .28, .8), (30, 23 + 1 / 3, .44, .95), (31, 37, .28, .85), (31, 37 + 1 / 3, .5, 1)]

DOG_MOVES = [(0, "macro5", .6), (21.9, "macro3", .5), (21.9, "macro2", 0), *((22 + i / 16, "macro2", .6 * i / 15) for i in range(16)), (22.98, "macro2", 0), (22.98, "macro3", 0), (23.3, "macro1", .5), (30, "macro5", 0), (36.9, "macro1", .9), (36.9, "macro4", .6), (36.9, "macro2", .3)]          # SUB, BIG, HOARSE; BITE and RATTLE


def dirty(x, kick=None):
    """How much stands above the low tone: 120 Hz to 1 kHz against 25 to 90 Hz, dB"""
    f, p = welch(x.mean(1), SR, nperseg=16384); e = lambda a, b: p[(f >= a) & (f < b)].sum(); return float(10 * np.log10(e(120, 1000) / e(25, 90)))


def main():
    L.OUT = FOUR / "ichor"; L.OUT.mkdir(parents=True, exist_ok=True); doc, n = {}, 925714; dry = lambda t: setting(t, global__limiter="Off"); plain, hot = setting(SUB, **STEM, env1__attack=0.005), dry(HOT)
    def put(name, x, words, up, notes, **more): doc[name] = dict(write(name, gain(x, up), BPM, n, words, [], up), **more, **{"notes [midi, start, length, velocity]": [[k, r3(s), l, v] for k, s, l, v in notes]})
    low_notes = [(k - 12, s, l, v) for k, s, l, v in trapdoor()]; x = play(dry(FLOOR), low_notes, BPM, 45, loop=False, tag="floor", moves=[(0, "macro3", .5), (39.95, "macro3", 1)]); put("A-low", x, "Under The Latch: the figure an octave lower, torn and clipped; it opens within 14 ms, behind the front of Loose Latch", -8 - true_peak(x), low_notes)
    for name, line, text, words in (("A-sub", "A-sub", hot, "Hot Floor: the plain sub, with a torn copy of it above 110 Hz"), ("B-sub", "B-sub", plain, "the plain sub of the dubstep drops: a sine"), ("AB-sub", "B-sub", hot, "Hot Floor with the line of B")):
        notes = apart(json.loads((FOUR / f"lines/{line}.json").read_text())["notes [midi, start, length, velocity]"], set(), BPM); x = play(text, notes, BPM, 45, loop=False, tag=name); y = low(x)
        up = LOW_DB - float(np.mean([level(y, q[1] * 60 / BPM + .03, q[1] * 60 / BPM + .13) for q in notes if q[3] == 1])); put(name, x, words, up, notes, **{"120 Hz to 1 kHz against the low tone, dB": round(dirty(x), 1)})
    x = play(dry(DOG), BARKS, BPM, 45, loop=False, tag="dog", moves=DOG_MOVES); at = lambda q: int(q * 60 / BPM * SR); out = np.zeros_like(x)
    for a, z in ((22, 23.8), (37, 37.9)):          # nothing but the two answers in the file, both equally loud; 10 ms to close
        y = x[at(a):at(z)].copy(); y[-480:] *= np.linspace(1, 0, 480)[:, None]; out[at(a):at(z)] = gain(y, -loud(np.tile(y, (4, 1))))
    put("AB-growl", out, "Yard Dog: in the hole a long bark that grows hoarse and two short ones, with a sine under it; before the clap two short, sharp ones without the sine", -8 - true_peak(out), BARKS)
    (L.OUT / "stems.json").write_text(json.dumps(dict(made_by="Plugins/Ichor/tools/trap/lines4.py, Ichor 1.3.1 (release)", file="48 kHz, 24 bit, mono, first sample = quarter 0, dry, no limiter", levels=f"subs: the low tone (25 to 130 Hz) of a full stroke at {LOW_DB} dB", stems=doc), indent=1, ensure_ascii=False) + "\n")


if __name__ == "__main__": main()
