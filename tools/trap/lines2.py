"""The stems of trap-2 that come from Ichor: the plain sub under every beat, a low tone for a fuller beginning, two figures.

python3 lines2.py          -> Labs/storage/sound-tests/trap-2/ichor/*.wav, stems.json
Dry, mono, 48 kHz, 24 bit, no limiter; the first sample is quarter 0. The lines of the sub are Talos's (trap-2/lines/*.json), what the figures leave empty is from trap-2/beats.json and the letter with it."""
import lines as L
from lines import *
TWO = ROOT / "Labs/storage/sound-tests/trap-2"; L.OUT = TWO / "ichor"
LATCH, LOW = (HERE / "latch.ichor").read_text(), (HERE / "low.ichor").read_text()
COLD_DB = 9.4           # Cold Stairwell 2.5 dB softer than in trap-1, because the octave below needs the room

# F sharp minor, two bars of (start, slot, key, how hard). It falls: C sharp, G, F sharp; turned round it climbs. Empty are 2 to 2.5 and 6 to 6.5, and their mirror images, so the clap stands free both ways
FALLS = [(0, .5, 73, .95), (.5, .5, 67, .85), (1, .5, 66, .95), (3, .5, 67, .6), (4.5, .5, 61, .9), (7, 1, 66, .6)]


def trapdoor():
    turned = sorted((round(8 - s - l, 4), l, k, v) for s, l, k, v in FALLS); notes = [(k, r + s, .3, v) for r in (0, 8, 16) for s, l, k, v in FALLS if r + s < 21.5] + [(k, r + s, .3, v) for r in (24, 32) for s, l, k, v in turned]
    return notes + [(66, 40, 3, .95)]


def piece():
    """Cold Stairwell for 110 quarters: the figure of trap-1 in rounds of two bars"""
    one = [(67, 0, .45, .9), (67, .75, .2, .6), (68, 1, .4, .85), (62, 2.5, .8, .8), (66, 7.25, .5, .55)]; notes = []
    for r in (*range(0, 48, 8), *range(64, 96, 8)):
        for k, s, l, v in one:
            if k == 66 and r in (32, 40, 80, 88): continue                                # silent: 38 to 40, 46 to 48, 86 to 88, 94 to 96
            v *= .8 if r < 16 else 1; notes += [(k, r + s, l, v)] + ([(k - 12, r + s, l, v * .75)] if r >= 64 else [])
    return notes + [(67, 96, .8, .9), (55, 96, .8, .68), (62, 98.5, .8, .75), (66, 103.25, .5, .6), (67, 104, 3, .8), (55, 104, 3, .6)]


def main():
    beats = json.loads((TWO / "beats.json").read_text())["beats"]; L.OUT.mkdir(parents=True, exist_ok=True); doc = {}; sub = setting(SUB, **STEM, env1__attack=0.005)
    for name in ("2A", "2B", "3"):
        d = json.loads((TWO / "lines" / f"{name}-sub.json").read_text()); bpm = d["bpm"]; notes = apart(d["notes [midi, start, length, velocity]"], set(), bpm); b = beats[name]
        x = play(sub, notes, bpm, b["quarters"], loop=False, tag="s" + name); y = low(x); up = LOW_DB - float(np.mean([level(y, n[1] * 60 / bpm + .03, n[1] * 60 / bpm + .13) for n in notes if n[3] == 1])); doc[f"{name}-sub"] = write(f"{name}-sub", gain(x, up), bpm, b["samples"], "the plain sub of the dubstep drops: a sine", [], up)
    b = beats["1"]; x = play(setting(LOW, global__limiter="Off"), [(43, 0, 7.75, .8)], b["bpm"], 45, loop=False, tag="low", moves=[(q / 8, "macro1", (q / 64) ** 2) for q in range(65)]); x[round(8 * 60 / b["bpm"] * SR):] = 0; up = -16 - true_peak(x)
    doc["1-low"] = write("1-low", gain(x, up), b["bpm"], b["samples"], "Cellar Light: one G2, opens slowly towards 8", [], up)
    b = beats["2A"]; notes = trapdoor(); x = play(setting(LATCH, global__limiter="Off"), notes, b["bpm"], 45, loop=False, tag="latch", moves=[(0, "macro3", .5), (39.95, "macro3", 1)]); up = -9 - true_peak(x)
    doc["2A-figure"] = write("2A-figure", gain(x, up), b["bpm"], b["samples"], "Loose Latch; backwards from 24 on; the last note rings longer", [], up); doc["2A-figure"]["notes [midi, start, length, velocity]"] = [list(n) for n in notes]
    b = beats["3"]; notes = piece(); x = play(setting(FIGURE, global__limiter="Off"), notes, b["bpm"], b["quarters"], loop=False, tag="piece", moves=[(0, "macro1", .7), (15.9, "macro1", .45)])
    doc["3-figure"] = write("3-figure", gain(x, COLD_DB), b["bpm"], b["samples"], "Cold Stairwell, darker until 16, from 64 on with the octave below", [], COLD_DB); doc["3-figure"]["notes [midi, start, length, velocity]"] = [[k, s, l, round(v, 2)] for k, s, l, v in notes]
    (L.OUT / "stems.json").write_text(json.dumps(dict(made_by="Plugins/Ichor/tools/trap/lines2.py, Ichor 1.3.1 (release)", file="48 kHz, 24 bit, first sample = quarter 0, dry, no limiter", levels=f"subs: the low tone (25 to 130 Hz) of a full stroke at {LOW_DB} dB; Cold Stairwell 2.5 dB softer than in trap-1", stems=doc), indent=1, ensure_ascii=False) + "\n")


if __name__ == "__main__": main()
