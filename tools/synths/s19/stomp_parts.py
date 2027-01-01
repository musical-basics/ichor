"""The parts of place d of round r008 (C8.5) one by one, for lead.py: python stomp_parts.py OUT
The half-time drop of C4.1 over its drums since 1 January 2027, halftime-stomp-140 played at 148 BPM; bass, brass and run make room for the new strokes. Reads the Composition Lab, writes only to OUT."""
import os, sys
from pathlib import Path
sys.dont_write_bytecode = True
out = Path(sys.argv[1]).resolve(); out.mkdir(parents=True, exist_ok=True)
os.environ["R008_SCRATCH"] = str(out / "r008"); os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
sys.path.insert(0, str(Path(__file__).resolve().parents[5] / "Labs/Composition-Lab/rounds/r008"))
import render_round as R8  # noqa: E402
import soundfile as sf  # noqa: E402

only = R8.M.PLACES["d"]; R8.R.M.PLACES.clear(); R8.R.M.PLACES["d"] = only
for part, x in R8.R.one_pass()["d"]["source"].items():
    sf.write(out / f"{part}.wav", x, 48000, subtype="FLOAT"); print(part, x.shape, round(x.shape[0] / 48000 * 148 / 60, 3), "quarters")
