#!/usr/bin/env python3
"""The drums and the brass of M6.1 C, apart, for brass.py:   python drop_parts.py OUT
Four bars of the drop over the kept beat brass-timpani (104 BPM, D minor), made by the programs of the Orchestration Lab (rounds/r001 and r002, only read) with the players of Orpheus 0.2.3.
LAB_ORPHEUS_STAGE is the orpheus_stage of its release commit 828be04, built in our own scratch: the release folder has the plugin and orpheus_play, which cannot seat a whole brass section in one hall. RELEASE.txt there says that all three programs are the same player."""
import os, sys
from pathlib import Path
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import SCRATCH, SR, gain, sf
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True); LAB = Path(__file__).resolve().parents[5] / "Labs/Orchestration-Lab"
os.environ.setdefault("LAB_ORPHEUS_STAGE", SCRATCH + "/ichor/s17/orpheus/out/orpheus_stage"); os.environ["LAB_SCRATCH"] = str(out / "lab"); os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
sys.path[:0] = [str(LAB / "rounds/r002"), str(LAB / "rounds/r001"), str(LAB)]
import places as P  # noqa: E402
drums, _, brass, _ = P.the_drop(P.N.M.lead("trumpet", 1, 0.0, 2.6))
sf.write(out / "drums.wav", drums, SR, subtype="FLOAT"); sf.write(out / "brass.wav", gain(brass, 2.0), SR, subtype="FLOAT"); print(drums.shape, brass.shape)        # 2 dB louder than in the beat, as in M6.1
