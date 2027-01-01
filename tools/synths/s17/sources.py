#!/usr/bin/env python3
"""Two sounds to lie behind a quiet passage, for the Styx worker's pair 5 of S17.   python sources.py OUT
air.wav: moving air without a pitch. drone.wav: a low F that stands still. 20 s each, 48 kHz, 24 bit, stereo, equally loud (-28 LUFS), cut out of the middle of a held note, so that they are there at once; 30 ms of fade at both ends."""
import json, os, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
HERE = Path(__file__).resolve().parent; sys.path.insert(0, str(HERE))
from common import ICHOR, SR, WORK, loud, true_peak


def main(out):
    out.mkdir(parents=True, exist_ok=True)
    for name, note in (("air", 53), ("drone", 41)):
        (WORK / "src.ichor").write_text((HERE / f"{name}.ichor").read_text()); (WORK / "src.json").write_text(json.dumps(dict(bpm=60, unit="beats", tail=1, notes=[dict(note=note, start=0, length=31, vel=0.8)])))
        r = subprocess.run([ICHOR, "--render", WORK / "src.ichor", WORK / "src.wav", "--phrase", WORK / "src.json"], capture_output=True, text=True)
        if r.returncode or "line " in r.stderr: raise SystemExit(r.stderr + r.stdout)
        x = sf.read(WORK / "src.wav")[0][8 * SR:28 * SR].copy(); f = int(0.03 * SR); ramp = (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; x[:f] *= ramp; x[-f:] *= ramp[::-1]
        x *= 10 ** ((-28 - loud(x)) / 20); sf.write(out / f"{name}.wav", x, SR, subtype="PCM_24"); w = SR // 2; e = 10 * np.log10((x[:len(x) // w * w] ** 2).sum(1).reshape(-1, w).mean(1))[1:-1]
        f, p = np.fft.rfftfreq(len(x), 1 / SR), (np.abs(np.fft.rfft(x, axis=0)) ** 2).sum(1); k = [round(10 * np.log10(p[(f >= a) & (f < b)].sum() / p.sum()), 1) for a, b in zip((30, 60, 120, 250, 500, 1000, 2000, 4000, 8000), (60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000))]; m = x.mean(1)
        print(name, f"{loud(x):.1f} LUFS, true peak {true_peak(x):.1f} dB; half seconds from {e.min() - e.mean():+.1f} to {e.max() - e.mean():+.1f} dB; octaves from 30 Hz {k}; in mono {10 * np.log10(2 * (m ** 2).mean() / (x ** 2).sum(1).mean()):.1f} dB")


if __name__ == "__main__": main(Path(sys.argv[1]))
