"""The parts of C4.3 A and C4.2 B one by one, and the wheel of the preset drop-lead-moving-tone for their tunes and for t15: python lead_parts.py OUT   (Python with numpy, scipy, soundfile)
Reads the Composition Lab and the Musicality Lab, writes only to OUT."""
import json, os, struct, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True); LABS = Path(__file__).resolve().parents[4] / "Labs"
os.environ["R004_SCRATCH"] = str(out / "r004"); os.environ["PYTHONDONTWRITEBYTECODE"] = "1"; sys.path.insert(0, str(LABS / "Composition-Lab/rounds/r004"))
import render_round as R  # noqa: E402
import soundfile as sf  # noqa: E402


def vlq(n):
    o = [n & 127]; n >>= 7
    while n: o.append(n & 127 | 128); n >>= 7
    return bytes(o[::-1])


def midi(notes, bpm):                                              # a bar of silence first
    ev = [(0, 0, b"\xff\x51\x03" + struct.pack(">I", round(6e7 / bpm))[1:]), (0, 1, b"\xff\x58\x04\x04\x02\x18\x08")]
    for k, a, l in notes: ev += [(round((a + 4) * 960), 3, bytes([0x90, k, 96])), (round((a + 4 + l) * 960), 2, bytes([0x80, k, 64]))]
    t, last = b"", 0
    for q, _, d in sorted(ev, key=lambda e: e[:2]): t += vlq(q - last) + d; last = q
    t += b"\0\xff\x2f\0"; return b"MThd" + struct.pack(">IHHH", 6, 0, 1, 960) + b"MTrk" + struct.pack(">I", len(t)) + t


plain = lambda notes: [(n.key, float(n.at), float(n.length)) for n in notes]
places = {k: R.M.PLACES[k] for k in ("b", "f")}; R.M.PLACES.clear(); R.M.PLACES.update(places); made = R.one_pass(); info = dict(t15=dict(bpm=104, end=16.0, loop=True, notes=plain(R.M.T15)))
for p, v in places.items():
    for part, x in made[p]["variant"].items(): sf.write(out / f"{p}-{part}.wav", x, 48000, subtype="FLOAT")
    info[p] = dict(bpm=v["tempo"], end=float(v["end"]), loop=v["loop"], notes=plain(n for line in R.M.stems(p, "variant")["lead"].values() for n in line))
(out / "info.json").write_text(json.dumps(info)); (out / "lab").mkdir(exist_ok=True)
for p, v in info.items():
    (out / f"{p}.mid").write_bytes(midi([(k + (12 if p == "b" else 0), a, l) for k, a, l in v["notes"]], v["bpm"])); to = out / f"mt-{p}"; to.mkdir(exist_ok=True)
    subprocess.run([sys.executable, "-m", "mlab.presets", "play", "drop-lead-moving-tone", out / f"{p}.mid", "--out", to], cwd=LABS / "Musicality-Lab", env={**os.environ, "LAB_WORK": str(out / "lab")}, check=True)
