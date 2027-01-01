"""The stems of trap-1 that come from Ichor: the 808 lines Talos wrote, and the two-bar figure for beat B.

python3 lines.py           -> Labs/storage/sound-tests/trap-1/ichor/*.wav, stems.json
Dry, mono, 48 kHz, 24 bit, no limiter; the first sample is quarter 0, 45 quarters long. Every slide takes the time Talos wrote for it (global.glide is moved before it)."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent; sys.path.insert(0, str(HERE.parent / "synths" / "s17"))
from common import *
from scipy.signal import sosfiltfilt
ROOT = HERE.parents[3]; TRAP = ROOT / "Labs/storage/sound-tests/trap-1"; OUT = TRAP / "ichor"; BASS = HERE.parents[1] / "Presets/Factory/Bass"; REST = HERE.parents[1] / "Presets/NotReleased/Bass"
LONG, SHORT, SUB, FIGURE = (p.read_text() for p in (REST / "night-freight.ichor", REST / "short-fuse.ichor", HERE.parent / "growl/pairs/sub.ichor", HERE / "figure.ichor"))

# The front belongs to the kick that Talos puts on every stroke: no fall of pitch, no noise, a start of 5 ms. A release of 30 ms lets the voice end in the gap before the next stroke, so that every stroke begins at the same point of the wave.
NO_FRONT = dict(macro1=0, noise__on="Off", env1__attack=0.005)
STEM = dict(global__limiter="Off", env1__release=0.03)
STEMS = {  # file: (line, sound, what is changed in it, in words)
    "A-long": ("A-long", LONG, dict(NO_FRONT, **STEM, macro3=0.4, macro4=0, fx__eq__highfreq=1700), "Night Freight without its front, darker (nothing above 1.7 kHz), DRIVE 40 %"),
    "B-long": ("B-long", LONG, dict(NO_FRONT, **STEM, macro3=0.75, macro4=0), "Night Freight without its front, DRIVE 75 %"),
    "C-long": ("C-long", LONG, dict(NO_FRONT, **STEM, macro3=0.12, macro4=0, fx__eq__highfreq=1700), "Night Freight without its front, DRIVE 12 %, nothing above 1.7 kHz"),
    "B-short": ("B-short", SHORT, dict(NO_FRONT, **{**STEM, "env1__release": 0.08}, macro3=0.75), "Short Fuse without its front, DRIVE 75 %"),
    "B-sub": ("B-sub", SUB, dict(**STEM, env1__attack=0.005), "the plain sub of the dubstep drops: a sine"),
    "B-short-with-front": ("B-short", SHORT, dict(**{**STEM, "env1__release": 0.08}, macro3=0.75), "Short Fuse as it is, with its own fall of pitch and its knock, DRIVE 75 %"),
    "B-long-with-front": ("B-long", LONG, dict(**STEM, macro3=0.75, macro4=0), "Night Freight with its own fall of pitch, DRIVE 75 %"),
}
LOW_DB = -14.0          # the low tone of every 808 stem at a full stroke, 25 to 130 Hz, first tenth of a second: equally strong in all of them


def figure():
    """G minor, two bars: G G Ab, a D after the clap, and in the empty bar one F sharp that leads back. Nothing in the clap (1.5 to 2.5), nothing before the 808 on 3.5 of odd bars."""
    notes = []
    for two in range(5):
        q = 8 * two; soft = 0.8 if two == 0 else 1
        notes += [(67, q, .45, .9 * soft), (67, q + .75, .2, .6 * soft), (68, q + 1, .4, .85 * soft), (62, q + 2.5, .8, .8 * soft)]
        if two not in (3, 4): notes += [(66, q + 7.25, .5, .55 * soft)]
    return notes + [(67, 40, 2.5, .9)]


def apart(notes, slides, bpm, ms=42):
    """A note that is struck anew needs the voice before it to have ended (30 ms of release), or the wave goes on where it was: the note before it ends 42 ms earlier"""
    return [[k, a, round(min([l] + [n[1] - ms * bpm / 60000 - a for n in notes if n[1] > a and n[1] not in slides and n[1] - a < l + .2]), 4), v] for k, a, l, v in notes]


def low(x): return sosfiltfilt(butter(4, [25, 130], "band", fs=SR, output="sos"), x.mean(1))
def level(y, a, b): return float(10 * np.log10((y[int(a * SR):int(b * SR)] ** 2).mean() + 1e-12))


def main():
    beats = json.loads((TRAP / "beats.json").read_text())["beats"]; OUT.mkdir(parents=True, exist_ok=True); doc = {}
    for name, (line, sound, change, words) in STEMS.items():
        d = json.loads((TRAP / "lines" / f"{line}.json").read_text()); notes = d["notes [midi, start, length, velocity]"]; slides = d["slides [where, seconds it takes]"]; bpm = d["bpm"]; notes = apart(notes, {s[0] for s in slides}, bpm)
        x = play(setting(sound, **change), notes, bpm, 45, loop=False, tag=name, moves=[(at - .05, "global.glide", s) for at, s in slides] if "long" in name else ())
        full = [n for n in notes if n[3] == 1 and n[1] not in [s[0] for s in slides]]; y = low(x); up = LOW_DB - float(np.mean([level(y, n[1] * 60 / bpm + .03, n[1] * 60 / bpm + .13) for n in full])); x = gain(x, up)
        doc[name] = write(name, x, bpm, beats[name[0]]["samples"], words, [dict(at=q, id=i, value=v) for q, i, v in [(at, "slide, seconds", s) for at, s in slides]] if "long" in name else [], up)
    notes = figure(); bpm = beats["B"]["bpm"]; x = play(setting(FIGURE, global__limiter="Off"), notes, bpm, 45, loop=False, tag="figure", moves=[(0, "macro1", .7), (7.9, "macro1", .45)]); up = -9 - true_peak(x)
    doc["B-figure"] = write("B-figure", gain(x, up), bpm, beats["B"]["samples"], "Cold Stairwell; darker until the beat comes in on 8", [], up); doc["B-figure"]["notes [midi, start, length, velocity]"] = [[k, a, l, round(v, 2)] for k, a, l, v in notes]
    (OUT / "stems.json").write_text(json.dumps(dict(made_by="Plugins/Ichor/tools/trap/lines.py, Ichor 1.3.1 (release)", file="48 kHz, 24 bit, 45 quarters, first sample = quarter 0, dry, no limiter", levels=f"808: the low tone (25 to 130 Hz) of a full stroke at {LOW_DB} dB in all stems", stems=doc), indent=1, ensure_ascii=False) + "\n")


def write(name, x, bpm, samples, words, slides, up):
    if len(x) != samples: raise SystemExit(f"{name}: {len(x)} samples, {samples} wanted")
    p = true_peak(x)
    if p > -6: raise SystemExit(f"{name}: true peak {p:.1f} dB")
    sf.write(OUT / f"{name}.wav", x, SR, subtype="PCM_24"); r = dict(sound=words, bpm=bpm, samples=len(x), true_peak_db=round(p, 1), lufs=round(loud(x), 1), gain_db=round(up, 1), **(dict(slides=slides) if slides else {})); print(name, {k: v for k, v in r.items() if k not in ("slides", "sound")}); return r


if __name__ == "__main__": main()
