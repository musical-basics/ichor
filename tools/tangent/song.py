"""A song of Labs/storage/open-in-vessel with one Ichor sound exchanged, rendered with the released plugins. Everything happens in WORK: no installed plugin is asked, no song is changed."""
import json, os, re, shutil, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
import sounds
WORK = Path(os.environ.setdefault("TANGENT_WORK", "/private/tmp/claude-501/s/303675470610/scratchpad/claude/ichor/tangent")); RATE = 48000
OUTER = sounds.OUTER; VERSIONS = {"Ichor": "1.4.0", "Talos": "0.5.1", "Styx Mix": "0.4.4", "Siren": "0.2.1"}; FOLDER = {"Styx Mix": "Styx"}


def _copied(name):
    to = WORK / "plugins" / f"{name}.vst3"
    if not to.exists(): to.parent.mkdir(parents=True, exist_ok=True); subprocess.run(["ditto", str(OUTER / "Plugins" / FOLDER.get(name, name) / "release" / VERSIONS[name] / f"{name}.vst3"), str(to)], check=True)
    return to


def _program():
    to = WORK / "plugins" / "vessel_render"
    if not to.exists(): to.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(OUTER / "Vessel/release/tools/vessel_render", to)
    return to


def render(project, name, from_bar, seconds, before=2, stems=False):
    """`seconds` of the song from a bar on, samples x 2. It is played from some bars before, so that what rings there is there"""
    work = WORK / "songs" / f"{name}.vessel"; out = WORK / "songs" / f"{name}.wav"
    if work.exists(): shutil.rmtree(work)
    if out.with_suffix("").exists(): shutil.rmtree(out.with_suffix(""))
    work.parent.mkdir(exist_ok=True); project.save(work); f = work / "project.json"; t = f.read_text()
    for p in set(re.findall(r'file=\\"([^"\\]*/([^/"\\]+)\.vst3)\\"', t)): t = t.replace(p[0], str(_copied(p[1])))
    f.write_text(t); start = max(1, from_bar - before); bpm = project.bpm((from_bar - 1) * 4 * 40320); bar = 240 / bpm          # the tempo must not change inside
    end = from_bar + int(np.ceil(seconds / bar)) + 1
    r = subprocess.run(["nice", "-n", "5", str(_program()), str(work), str(out), "--from", str(start), "--to", str(end), "--bits", "32", "--no-tail"] + (["--stems", str(out.with_suffix(""))] if stems else []), capture_output=True, text=True, env={**os.environ, "CFFIXED_USER_HOME": str(WORK / "home")})
    if r.returncode: raise SystemExit(f"{name}: vessel_render {r.returncode}\n{r.stdout}{r.stderr}")
    x = sf.read(out)[0]; at = round((from_bar - start) * bar * RATE); return x[at:at + round(seconds * RATE)]
