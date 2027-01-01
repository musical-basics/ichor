"""The stems of trap-3 that come from Ichor: the figures of beat B and of Trapdoor with more notes, and a second voice that answers.

python3 lines3.py          -> Labs/storage/sound-tests/trap-3/ichor/*.wav, stems.json
48 kHz, 24 bit, no limiter; the first sample is quarter 0. What a figure had stays where it was, as loud as it was (the same gain). New notes are short and 2 to 3 dB softer than their neighbours (the sounds turn half of the velocity into loudness)."""
import lines as L, lines2 as L2
from lines2 import *
THREE = ROOT / "Labs/storage/sound-tests/trap-3"; L.OUT = THREE / "ichor"; ANSWER = (HERE / "answer.ichor").read_text()
T = 1 / 3; r3 = lambda x: round(x, 4)

# Beat B, G minor, two bars of (start, length, key, how hard). OWN is the figure of trap-1. 2 to 2.5 and 6 to 6.5 stay empty: the clap. Where the hats roll (they roll in triplets) the new notes stand on their grid
OWN = [(0, .45, 67, .9), (.75, .2, 67, .6), (1, .4, 68, .85), (2.5, .8, 62, .8), (7.25, .5, 66, .55)]
MORE = [(1.5, .2, 67, .25), (3 + T, .2, 62, .25), (4, .25, 62, .3), (5, .2, 63, .2), (5 + T, .16, 66, .2), (5 + 2 * T, .16, 67, .25), (6.5, .3, 68, .25)]                     # D, E flat, F sharp, G: it climbs back to where it began; A flat and F sharp stand around the G
BUSY = [(0, .3, 67, .9), (.5, .18, 62, .25), (.75, .18, 67, .3), (1, .35, 70, .85), (1.5, .25, 68, .6), (2.5, .35, 66, .8), (3, .2, 62, .25), (3 + T, .2, 63, .25),
        (4, .25, 67, .85), (4 + T, .16, 62, .25), (5, .2, 68, .8), (5 + T, .16, 66, .25), (5 + 2 * T, .16, 67, .3), (6.5, .3, 63, .7), (7, .25, 62, .3), (7.5, .2, 66, .25)]

# Trapdoor, F sharp minor, (start, slot, key, how hard): a stair that falls, and climbs when it is turned round
STAIR = [(2.5, .5, 69, .2), (3.5, .5, 66, .25), (4, .5, 64, .25), (5, T, 66, .25), (5 + T, 1 / 6, 67, .15), (6.5, .5, 67, .2)]
# The answers, an octave above: the fall of the figure once more, quicker, in triplets. Turned round they climb
REPLY = [(3.5, .3, 79, .7), (4, .3, 78, .8), (5, .25, 85, .8), (5 + T, .25, 79, .65), (5 + 2 * T, .2, 78, .7), (7.5, .3, 78, .55)]
REPLY_BACK = [(1, .25, 78, .7), (1 + T, .25, 79, .65), (1 + 2 * T, .2, 85, .8), (3.5, .3, 78, .8), (4, .3, 79, .7), (5 + T, .25, 78, .55)]


def rounds(two_bars):
    """Five rounds over beat B, softer before the beat, silent from 30 to 32 and from 38 to 40, a last note on 40"""
    notes = [(k, r3(8 * i + s), l, v * (.8 if i == 0 else 1)) for i in range(5) for s, l, k, v in two_bars if not (i in (3, 4) and s >= 6)]; return sorted(notes, key=lambda n: n[1]) + [(67, 40, 2.5, .9)]


def stairs():
    """The figure of trap-2, and six notes more; all in slots, so that the whole turns round as one"""
    turned = [(8 - s - l, l, k, v) for s, l, k, v in STAIR]; new = [(k, r3(r + s), r3(min(.3, l * .8)), v) for r, f in ((0, STAIR), (8, STAIR), (16, STAIR), (24, turned), (32, turned)) for s, l, k, v in f if not 21.2 < r + s < 24]
    return sorted(trapdoor() + new, key=lambda n: n[1])


def replies(): return [(k, r3(r + s), l, v) for r, f in ((0, REPLY), (8, REPLY), (16, REPLY), (24, REPLY_BACK), (32, REPLY_BACK)) for s, l, k, v in f if not 21.2 < r + s < 24]


def rules(name, notes, own, silent, rolls):
    """Stops if a note stands in the clap or in a silence, and if a new one stands beside the grid of a roll (six to the quarter)"""
    old = {(k, r3(s)) for k, s, *_ in own}
    for k, s, l, v in notes:
        if s < 40 and (s % 4 + l > 2 + 1e-6 and s % 4 < 2.5 - 1e-6): raise SystemExit(f"{name}: {k} on {s} stands in the clap")
        if any(s < b and s + l > a for a, b in silent): raise SystemExit(f"{name}: {k} on {s} stands in a silence")
        if (k, r3(s)) not in old and any(a - .01 <= s <= b + .01 for a, b in rolls) and abs(s * 6 - round(s * 6)) > .01: raise SystemExit(f"{name}: {k} on {s} stands beside a roll")


def same_gain(text, notes, moves, bpm, file):
    """The gain the old file had, and proof that it is that file"""
    x = play(text, notes, bpm, 45, loop=False, tag="was", moves=moves); up = -9 - true_peak(x); y = sf.read(file)[0]
    if np.abs(gain(x, up) - y).max() > 2e-7: raise SystemExit(f"this is not {file}")
    return up, y


def main():
    spec = json.loads((THREE / "beats.json").read_text()); b, d = spec["1 and 4, beat B"], spec["2, Trapdoor"]; L.OUT.mkdir(parents=True, exist_ok=True); doc = {}; dry = lambda t: setting(t, global__limiter="Off"); dark, ring = [(0, "macro1", .7), (7.9, "macro1", .45)], [(0, "macro3", .5), (39.95, "macro3", 1)]
    rolls = lambda x: [(p, q) for p, q in x["rolls of the hats"]]; count = lambda notes: len([n for n in notes if 8 <= n[1] < 16]); listed = lambda notes: [[k, s, l, round(v, 2)] for k, s, l, v in notes]

    def put(name, x, beat, words, up, notes): doc[name] = dict(write(name, x, beat["bpm"], beat["samples"], words, [], up), **{"notes in two bars": count(notes), "notes [midi, start, length, velocity]": listed(notes)}); print("  notes in two bars", count(notes))
    up, _ = same_gain(dry(FIGURE), L.figure(), dark, b["bpm"], TRAP / "ichor/B-figure.wav"); more, busy, hole = rounds(OWN + MORE), rounds(BUSY), [(30, 32), (38, 40)]
    for n, x in (("1A", more), ("1B", busy)): rules(n, x, L.figure(), hole, rolls(b))
    x = play(dry(FIGURE), more, b["bpm"], 45, loop=False, tag="1a", moves=dark); put("1A-figure", gain(x, up), b, "Cold Stairwell, the figure of trap-1 with seven notes more, the gain of trap-1", up, more); as_loud = loud(gain(x, up))
    x = play(dry(FIGURE), busy, b["bpm"], 45, loop=False, tag="1b", moves=dark); u = as_loud - loud(x); put("1B-figure", gain(x, u), b, "Cold Stairwell, a busier figure, as loud as 1A by LUFS", u, busy)
    up, plain = same_gain(dry(LATCH), trapdoor(), ring, d["bpm"], TWO / "ichor/2A-figure.wav"); all_, reply, hole = stairs(), replies(), [(21.5, 24)]
    for n, x in (("2A", all_), ("2B", reply)): rules(n, x, trapdoor(), hole, rolls(d))
    x = play(dry(LATCH), all_, d["bpm"], 45, loop=False, tag="2a", moves=ring); put("2A-figure", gain(x, up), d, "Loose Latch, the figure of trap-2 with six notes more, the gain of trap-2; backwards from 24 on", up, all_)
    x = play(dry(ANSWER), reply, d["bpm"], 45, loop=False, tag="2b"); u = loud(plain) - 5 - loud(x); put("2B-answer", gain(x, u), d, "Keyhole: only the answers, 5 LU softer than the plain figure of trap-2", u, reply)
    (L.OUT / "stems.json").write_text(json.dumps(dict(made_by="Plugins/Ichor/tools/trap/lines3.py, Ichor 1.3.1 (release)", file="48 kHz, 24 bit, first sample = quarter 0, no limiter. Cold Stairwell and Keyhole have a small room of their own, a little of it in the sides; Loose Latch is mono and dry", stems=doc), indent=1, ensure_ascii=False) + "\n")


if __name__ == "__main__": main()
