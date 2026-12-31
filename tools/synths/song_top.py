#!/usr/bin/env python3
"""The upper line of First Sketch's last finale bars (offer h of v0.3, bars 98 to 102) with the lead of L40.   python song_top.py [OUT]      default demos/song-top-line

  C  two trumpets, as in the song      A  the soaring saw (lead-soaring), the offer as it stands      B  the saw with 15 % of the biting sync under it (lead-soaring-bite), in the place of A, same fader
The song is built by Songs/first-sketch/whole/build.py at COMMIT, in our own scratch, and rendered by Vessel with the installed plugins, cut and matched as pairs.py there does it. Nothing of others is changed."""
import json, os, shutil, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent; MUSIC = HERE.parents[3]; SCRATCH = "/private/tmp/claude-501/s/303675470610/scratchpad/claude"
SONG = Path(os.environ.get("SONG_WORK", SCRATCH + "/song")); WORK = Path(os.environ.get("SYN_WORK", SCRATCH + "/ichor/syn/make")); COMMIT = "d58c1a1"; CODE = WORK / f"song-{COMMIT}"
if not (CODE / "Songs").exists():
    (CODE / "Songs").mkdir(parents=True); tar = subprocess.run(["git", "-C", str(MUSIC / "Songs"), "archive", COMMIT, "first-sketch/whole"], capture_output=True, check=True).stdout; subprocess.run(["tar", "-x", "-C", str(CODE / "Songs")], input=tar, check=True)
    for f in (MUSIC / "Songs/first-sketch").iterdir():
        if f.name != "whole": (CODE / "Songs/first-sketch" / f.name).symlink_to(f)
    for name in ("Labs", "Plugins", "Vessel"): (CODE / name).symlink_to(MUSIC / name)
sys.path.insert(0, str(CODE / "Songs/first-sketch/whole"))
import numpy as np
import soundfile as sf
import build as B, measure as M, score as S  # noqa: E401, E402
FIRST, LAST, FROM = 98, 102, 95


def side(tag, lead):
    """lead: the text that plays in the place of lead-soaring; None: the trumpets"""
    song, stems = WORK / f"top-{tag}.vessel", WORK / f"top-{tag}_stems"
    if lead:
        sounds = WORK / "top-sounds"; shutil.rmtree(sounds, ignore_errors=True); shutil.copytree(HERE, sounds, ignore=shutil.ignore_patterns("*.py", "*.md", "__pycache__")); (sounds / "lead-soaring.ichor").write_text(lead); B.SYNTHS = sounds
    B.make(SONG, song, **{**B.FIRST, **(dict(finale_top="saw") if lead else {})}); shutil.rmtree(stems, ignore_errors=True)
    r = subprocess.run(["nice", "-n", "5", SONG / "v030/vessel_render", song, WORK / f"top-{tag}.wav", "--from", str(FROM), "--to", str(LAST + 1), "--no-tail", "--bits", "32", "--stems", stems], capture_output=True, text=True)
    if r.returncode or r.stderr.strip(): raise SystemExit(f"{tag}: {r.stdout}{r.stderr}")
    at, length = S.seconds(S.bar(FIRST)) - S.seconds(S.bar(FROM)), S.seconds(S.bar(LAST)) - S.seconds(S.bar(FIRST))
    def cut(f):
        x, sr = M.read(f); y = x[int(round(at * sr)):int(round((at + length + 0.1) * sr))].copy(); f, g = int(0.012 * sr), int(0.25 * sr)
        y[:f] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; y[-g:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(1, g + 1) / g))[:, None]; return y, sr
    y, sr = cut(WORK / f"top-{tag}.wav"); parts = {f.stem[3:]: cut(f)[0] for f in sorted(stems.glob("*.wav"))}; shutil.rmtree(stems); shutil.rmtree(song); return y, sr, parts


def main(out):
    out.mkdir(parents=True, exist_ok=True); text = lambda n: (HERE / f"{n}.ichor").read_text(); figures = {}
    made = {k: side(k, t) for k, t in (("C", None), ("A", text("lead-soaring")), ("B", text("lead-soaring-bite")))}; loud = {k: float(M.safety.loudness(y, sr)) for k, (y, sr, _) in made.items()}
    goal = min(max(loud.values()), min(loud[k] - 1.1 - float(M.true_peak(y)) for k, (y, _, _) in made.items()))
    for k, (y, sr, parts) in made.items():
        sf.write(out / f"h-top-line-{k}.wav", y * 10 ** ((goal - loud[k]) / 20), sr, subtype="PCM_24"); lead = parts.get("Saw lead"); own = {n: p for n, p in parts.items() if n not in ("Saw lead", "Hall")}
        figures[k] = dict(seconds=round(len(y) / sr, 2), mix_lufs=round(loud[k], 2), lead_lufs=None if lead is None else round(float(M.safety.loudness(lead, sr)), 2), written_lufs=round(goal, 2)); made[k] = (y, sr, own); print(k, figures[k], flush=True)
    same = [n for n in made["A"][2] if n in made["B"][2] and np.array_equal(made["A"][2][n], made["B"][2][n])]; print("A and B: the same to the bit", len(same), "others", [n for n in made["A"][2] if n not in same]); (out / "measured.json").write_text(json.dumps(figures, indent=1) + "\n")


if __name__ == "__main__":
    main(Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parents[1] / "demos/song-top-line")
