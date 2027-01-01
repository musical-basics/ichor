#!/usr/bin/env python3
"""S19, pair 2: wind with gusts, for the Styx worker.   python wind.py OUT
After S17.5, where the bed of air won, with the note "i like the wind but maybe have the wind a little bit more variance".
air.wav is that air, to the bit (../s17/air.ichor through ../s17/sources.py). wind-gusts.wav is the same air, but it comes in gusts: loudness and brightness go up and down slowly and never twice the same way (wind-gusts.ichor, written here).
20 s, 48 kHz, 24 bit, equally loud on the whole (-28 LUFS). The first 12 s, the length of the place of S17.5, have three gusts of different size."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True; HERE = Path(__file__).resolve().parent; sys.path.insert(0, str(HERE.parent / "s17"))
from common import *  # noqa: E402, F403
from scipy.interpolate import PchipInterpolator
NAME = dict(c="air.wav", a="wind-gusts.wav"); LONG, AT = 20.0, 8.0                                                                                # seconds of the shape and of the file; where in the held note the file begins
# (second, 0 to 1): how strong the wind is, and how bright. The brightness follows the gusts, a little ahead of them, but not exactly
GUSTS = [(0, .30), (2.3, .74), (3.9, .30), (5.1, .46), (6.7, .04), (9.0, 1), (10.3, .62), (11.0, .66), (12.9, .10), (14.9, .80), (15.9, .52), (16.7, .60), (18.7, .06), (20, .30)]
LIGHT = [(0, .35), (2.0, .68), (3.6, .25), (4.9, .60), (6.5, .10), (8.5, 1), (10.0, .45), (11.1, .70), (12.8, .05), (14.3, .72), (15.7, .55), (16.8, .35), (18.5, .15), (20, .35)]


def shape(points):
    """As a shape for an LFO of 20 s that runs with the song: the file begins at second 8 of the note"""
    f = PchipInterpolator(*zip(*points)); xs = np.linspace(0, 1, 41); return "; ".join(f"{x:.3f},{float(f((x * LONG - AT) % LONG)):.3f},0" for x in xs)


def sound():
    t = (HERE.parent / "s17/air.ichor").read_text(); drop = ("filter.cutoff", "lfo1.rate", "lfo1.shape", "lfo2.", "mod = ", "fx.order", "desc", "name"); rows = [r for r in t.splitlines() if not r.startswith(drop)]
    rows[1:1] = ["name = Wind with Gusts"]; i = [k for k, r in enumerate(rows) if r.startswith("author")][0]
    rows.insert(i + 1, "desc = The bed of air, but it comes in gusts: every few seconds it rises and gets brighter and sinks away again, never twice the same way within 20 seconds. GUSTS sets how deep. Made to lie behind a quiet passage.")
    return "\n".join(rows) + f"""
filter.cutoff = 820
lfo1.rate = 0.05
lfo1.shape = {shape(GUSTS)}
lfo2.mode = Free
lfo2.sync = Off
lfo2.rate = 0.05
lfo2.shape = {shape(LIGHT)}
fx.order = eq, util, reverb
fx.util.on = On
macro1 = 0.5
macro1.name = GUSTS
mod = lfo1 -> fx.util.gain : 0.25 bi aux=macro1
mod = lfo2 -> filter.cutoff : 0.22 bi aux=macro1
"""


def air(text):
    (WORK / "wind.ichor").write_text(text); (WORK / "wind.json").write_text(json.dumps(dict(bpm=60, unit="beats", tail=1, notes=[dict(note=53, start=0, length=31, vel=0.8)])))
    r = subprocess.run([ICHOR, "--render", WORK / "wind.ichor", WORK / "wind.wav", "--phrase", WORK / "wind.json"], capture_output=True, text=True)
    if r.returncode or "line " in r.stderr: raise SystemExit(r.stderr + r.stdout)
    x = sf.read(WORK / "wind.wav")[0][round(AT * SR):round((AT + LONG) * SR)].copy(); f = int(0.03 * SR); ramp = (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; x[:f] *= ramp; x[-f:] *= ramp[::-1]; return gain(x, -28 - loud(x))


def course(x, seconds=12):
    """Half seconds: level against the mean, dB, and the middle of the spectrum, Hz"""
    w, lv, mid = SR // 2, [], []
    for i in range(1, seconds * 2 - 1):
        y = x[i * w:(i + 1) * w]; lv.append(10 * np.log10((y ** 2).sum(1).mean())); f, p = welch(y, SR, nperseg=4096, axis=0); p = p.sum(1); mid.append(float(np.exp((np.log(f[1:]) * p[1:]).sum() / p[1:].sum())))
    lv = np.array(lv); return [round(float(v), 1) for v in lv - lv.mean()], [round(m) for m in mid]


def main(out):
    (HERE / "wind-gusts.ichor").write_text(sound()); out.mkdir(parents=True, exist_ok=True); files = dict(c=air((HERE.parent / "s17/air.ichor").read_text()), a=air(sound())); info = {}
    for s, x in files.items():
        sf.write(out / NAME[s], x, SR, subtype="PCM_24"); lv, mid = course(x); tone = bands(x)
        info[s] = dict(file=NAME[s], lufs=round(loud(x), 2), true_peak_db=round(true_peak(x), 1), lowest_and_loudest_half_second_db=[min(lv), max(lv)], middle_of_the_spectrum_hz=[min(mid), max(mid)], level_every_half_second_db=lv, middle_every_half_second_hz=mid, octaves_from_60_hz=[round(float(v), 1) for v in tone], sha256=hashlib.sha256((out / NAME[s]).read_bytes()).hexdigest())
        print(s, {k: v for k, v in info[s].items() if k != "sha256"})
    (out / "sources.json").write_text(json.dumps(dict(format="sources/1", made_by="Plugins/Ichor, tools/synths/s19/wind.py, Ichor 1.3.1 (release)", for_="Styx worker, S19 pair 2, behind the quiet place of S17.5 (C major, 80 BPM)", asks="how much the wind behind a quiet part moves", ways=dict(c="a bed of air, even", a="a bed of air, in gusts"),
        sentences=dict(c="C: the air as you took it in S17.5, almost even.", a="A: the same air, but it comes in slow gusts: it rises and gets brighter, then sinks away, each time differently."), settings_that_differ={"how the air moves": dict(c="two slow sines, 1.4 dB up and down", a="gusts of 2 to 5 s and of different size, loudness and brightness together")},
        hint="Please begin both at their first sample and give both the same gain: on the whole they are equally loud.", measured_over_s=12, files=info), indent=1, ensure_ascii=False).replace('"for_"', '"for"') + "\n")


if __name__ == "__main__": main(Path(sys.argv[1]))
