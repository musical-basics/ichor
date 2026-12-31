"""The parts of place d of round r004 (C4.1) one by one, for make.py: python stems_d.py OUT   (Python with numpy, scipy, soundfile). Reads the Composition Lab, writes only to OUT."""
import os, sys
from pathlib import Path
sys.dont_write_bytecode = True
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)
os.environ["R004_SCRATCH"] = str(out / "r004"); os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "Labs/Composition-Lab/rounds/r004"))
import render_round as R  # noqa: E402
import soundfile as sf  # noqa: E402

only = R.M.PLACES["d"]; R.M.PLACES.clear(); R.M.PLACES["d"] = only
for part, x in R.one_pass()["d"]["variant"].items():
    sf.write(out / f"variant-{part}.wav", x, 48000, subtype="FLOAT"); print(part, x.shape)
