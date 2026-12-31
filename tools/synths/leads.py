#!/usr/bin/env python3
"""Who leads in a drop: material for a round, demos/synths-2.   python leads.py PARTS [OUT]

Three places with a tune and a beat that were kept, each time one melody and three leads, equally loud:
  C  the saw lead (lead-soaring, taken over the trumpet in L37.3)     A  the synced lead of M4.5 and M5.4, as wide open as it was taken in M5.4     B  a round, pure one (lead-whistle)
  1  t15 at 104 over the brass and timpani of S5.2 B        2  t13 at 174 as in C4.3 A, everybody on the last chord; the tune an octave higher than the horns had it        3  t14 at 112 as in C4.2 B, half a beat early
PARTS is made by lead_parts.py: the parts of C4 without their lead, and the wheel of the preset drop-lead-moving-tone for A."""
import hashlib, json, re, struct, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly
import make as M

SR, LABS = M.SR, M.MUSIC / "Labs"; PARTS = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None
SYNC = LABS / "Musicality-Lab/patches/magnesium-arc-deep-wheel.ichor"


def wheel(path):
    """[(quarter from the first note's bar, wheel 0..1)] out of the MIDI file of the Musicality Lab; its first note is ours"""
    d = path.read_bytes(); tpq = struct.unpack(">H", d[12:14])[0]; p, on, cc = 14, None, []
    while p < len(d):
        n = struct.unpack(">I", d[p + 4:p + 8])[0]; q, end, t, run = p + 8, p + 8 + n, 0, 0
        def var(q):
            v = 0
            while True:
                b = d[q]; q += 1; v = v << 7 | b & 127
                if b < 128: return v, q
        while q < end:
            dt, q = var(q); t += dt; s = d[q]
            if s >= 128: run = s; q += 1
            if run == 255: kind = d[q]; size, q = var(q + 1); q += size
            elif run in (240, 247): size, q = var(q); q += size
            else:
                two = run & 240 not in (192, 208); a, b = d[q], d[q + 1] if two else 0; q += 1 + two
                if run & 240 == 144 and b and on is None: on = t
                if run & 240 == 176 and a == 1: cc.append((t / tpq, b / 127))
        p = end
    return [(q - on / tpq, v) for q, v in cc]


def play(text, place, moves=()):
    """The lead alone. In a loop the second time round, so that it does not begin from silence"""
    bpm, end, times = place["bpm"], place["end"], 3 if place["loop"] else 1; lead_in = 1.0        # a quarter, for what begins before the bar
    first = place["notes"][0][1]
    notes = [dict(note=k, start=lead_in + a + end * r, length=l + 0.06, vel=0.85) for r in range(times) for k, a, l in place["notes"]]
    m = [dict(at=round(max(0, lead_in + q + first + end * r), 4), id="wheel", value=round(v, 4)) for r in range(times) for q, v in moves if -0.5 < q + first < end + 1]
    (M.WORK / "l.ichor").write_text(text); (M.WORK / "l.json").write_text(json.dumps(dict(bpm=bpm, unit="beats", tail=3, notes=notes, **(dict(moves=sorted(m, key=lambda x: x["at"])) if m else {}))))
    r = subprocess.run([M.ICHOR, "--render", M.WORK / "l.ichor", M.WORK / "l.wav", "--phrase", M.WORK / "l.json"], capture_output=True, text=True)
    if r.returncode or "line " in r.stderr: raise SystemExit(r.stderr + r.stdout)
    x = sf.read(M.WORK / "l.wav")[0]; at = round((lead_in + (end if place["loop"] else 0)) * 60 / bpm * SR); n = place["frames"]; x = x[at:at + n]
    return np.vstack([x, np.zeros((n - len(x), 2))])


def places():
    info = json.loads((PARTS / "info.json").read_text()); out = []
    beat = sf.read(LABS / "storage/sound-design-lab/rounds/r005/02b.wav")[0]                       # S5.2 B, one loop
    t = dict(info["t15"], frames=round(16 * 60 / 104 * SR)); under = np.vstack([beat, beat, beat])[:t["frames"]]; out.append((t, under * 10 ** ((-22 - M.loud(under)) / 20), -18.5, 1.0, wheel(PARTS / "mt-t15/drop-lead-moving-tone.mid")))
    for p, up, seconds in (("b", 12, 8.9), ("f", 0, 20 * 60 / 112)):
        t = dict(info[p], frames=round(seconds * SR)); t["notes"] = [(k + up, a, l) for k, a, l in t["notes"]]
        files = {f.stem.split("-", 1)[1]: sf.read(f)[0] for f in PARTS.glob(f"{p}-*.wav")}; lead = files.pop("lead")
        out.append((t, sum(files.values())[:t["frames"]], M.loud(np.vstack([lead, lead]) if t["loop"] else lead), 0.6 if p == "b" else 1.0, wheel(PARTS / f"mt-{p}/drop-lead-moving-tone.mid")))
    return out


TEXT = [("Heavy drop with brass and timpani", "Listen to who plays the melody. Beat and notes are the same on all three sides. Which lead works better in this drop?"),
        ("Fast drop that ends on a last chord", "Listen to who plays the melody. Beat and notes are the same on all three sides. Which lead works better in this drop?"),
        ("Slower beat with strings and running notes", "Listen to who plays the melody. Beat and notes are the same on all three sides. Which lead works better over this beat?")]
SIDES = {"C": ("soaring saw", "C: the wide saw lead that you took over the trumpet. It slides from note to note and leaves an echo."),
         "A": ("biting sync", "A: a sharper, narrower synth lead with a metallic bite. Each long note opens and closes again."),
         "B": ("round and pure", "B: a soft, round lead, between a whistle and a flute. No edge, a slow vibrato and a wide hall.")}


def main(out):
    M.WORK.mkdir(parents=True, exist_ok=True); out.mkdir(parents=True, exist_ok=True); groups, figures = [], {}
    for n, (t, under, level, fade, moves) in enumerate(places(), 1):
        files = {}
        for side, text, mv in (("C", M.sound("lead-soaring"), ()), ("A", SYNC.read_text(), moves), ("B", M.sound("lead-whistle"), ())):
            x = play(text, t, mv); x *= 10 ** ((level - M.loud(x)) / 20); sf.write(M.WORK / f"lead-{n}-{side}.wav", x, SR, subtype="FLOAT")
            y = under + x; f, g = int(0.006 * SR), int(fade * SR); y[:f] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; y[-g:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(1, g + 1) / g))[:, None]
            y *= 10 ** ((M.LUFS - M.loud(y)) / 20); peak = 20 * np.log10(np.abs(resample_poly(y, 4, 1, axis=0)).max()); name = f"{n}-{side}.wav"
            if peak > -1: raise SystemExit(f"{name}: true peak {peak:.2f} dB")
            sf.write(out / name, y, SR, subtype="PCM_24"); files[side] = [name, *SIDES[side]]
            figures[name] = dict(seconds=round(len(y) / SR, 2), lufs=round(M.loud(y), 2), true_peak_db=round(float(peak), 2), sha256=hashlib.sha256((out / name).read_bytes()).hexdigest()[:16]); print(name, figures[name])
        sf.write(M.WORK / f"under-{n}.wav", under, SR, subtype="FLOAT"); groups.append(dict(title=TEXT[n - 1][0], question=TEXT[n - 1][1], files=files))
    (out / "spec.json").write_text(json.dumps(dict(title="Who leads in a drop", groups=groups), indent=1, ensure_ascii=False) + "\n"); (out / "measured.json").write_text(json.dumps(figures, indent=1) + "\n")


if __name__ == "__main__":
    main(Path(sys.argv[2]) if len(sys.argv) > 2 else M.HERE.parents[1] / "demos/synths-2")
