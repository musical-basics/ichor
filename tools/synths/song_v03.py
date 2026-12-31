#!/usr/bin/env python3
"""What First Sketch v0.3 takes from round L37, built into the song and rendered: demos/song-v0.3.   python song_v03.py [OUT]     What to put where: README.md

  1 the sub of the first drop: C as it is, A and B with a larger and a smaller share of the overtones of L37.2 B. The fundamental, the holes and the fader stay those of C, so the parts are not set to one loudness
  2 the second build: C the pluck alone (L37.4 A), A the pluck and the gated chords, which rise from nothing to the strength of L37.4 B where the music stops"""
import copy, hashlib, json, sys
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly
import make as M

PLUCK, CHORDS = 3.58, 3.88                        # faders, dB, as they were in L37.4
START, STOP, STEPS = 48 * M.BAR, 48 * M.BAR + 14 * M.BEAT, 14


def fader(db): return 10 ** ((db - 6) / 60)                                              # how Vessel writes a fader into an automation: 1 is +6 dB, and it goes by the cube
def rise(top): return [[START, 0.0]] + [[START + (STOP - START) * i // STEPS, round(fader(top + 20 * np.log10(i / STEPS)), 6)] for i in range(1, STEPS + 1)]       # the same step every beat


def build(chords):
    def edit(d):
        M.pulse(d, M.sound("pulse-pluck"), M.run, START, 4 * M.BAR); M.track(d, "Pulse")["gainDb"] = PLUCK
        if chords:
            M.track(d, "Pulse")["name"] = "Pluck"; M.pulse(d, M.sound("pulse-gate"), M.held, START, 4 * M.BAR); M.track(d, "Pulse").update(name="Gated chords", gainDb=CHORDS, automation=[dict(id=M.number(d), points=rise(CHORDS))])
    return edit


def main(out):
    M.WORK.mkdir(parents=True, exist_ok=True); out.mkdir(parents=True, exist_ok=True); M.song(); base, beat, groups, figures = json.loads((M.WORK / "base.vessel/project.json").read_text()), 60 / 145, [], {}
    sub = lambda name: lambda d: M.swap("Sub")(d, M.sound(name))
    jobs = [("First drop: the sub", "Listen to the bass line under the growl. Which one works better in this drop?", (9, 14), 20 * beat, 0.25, {
                "C": ("as it is", "C: the sub of the song, one pure low tone.", lambda d: None),
                "A": ("some overtones", "A: the same low tone, with the rougher overtones of the last round (L37.2 B) beside it, turned down slightly.", sub("sub-little")),
                "B": ("a hint of them", "B: the same again, with the overtones turned down much further.", sub("sub-hint"))}),
            ("Second build: pluck and gated chords", "Listen to what moves behind the robot voice before the drop. Which one works better in this build?", (49, 54), 8.0, 0.5, {
                "C": ("the pluck alone", "C: the plucked notes of the last round (L37.4 A).", build(False)),
                "A": ("the chords come in", "A: the same plucked notes, and behind them the gated chords. They start from nothing and are at full strength at the end of the build.", build(True))})]
    for n, (title, question, bars, seconds, fade, sides) in enumerate(jobs, 1):
        files = {}
        for side, (label, sentence, edit) in sides.items():
            d = copy.deepcopy(base); edit(d); x = M.render(d, f"v03-{n}-{side}", *bars)[0]; y = x[:int(seconds * M.SR)].copy(); f, g = int(0.006 * M.SR), int(fade * M.SR)
            y[:f] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; y[-g:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(1, g + 1) / g))[:, None]; y *= 10 ** ((M.LUFS - M.loud(y)) / 20); name = f"{n}-{side}.wav"
            peak = 20 * np.log10(np.abs(resample_poly(y, 4, 1, axis=0)).max()); assert peak < -1; sf.write(out / name, y, M.SR, subtype="PCM_24"); files[side] = [name, label, sentence]
            figures[name] = dict(seconds=round(len(y) / M.SR, 2), lufs=round(M.loud(y), 2), true_peak_db=round(float(peak), 2), sha256=hashlib.sha256((out / name).read_bytes()).hexdigest()[:16]); print(name, figures[name])
        groups.append(dict(title=title, question=question, files=files))
    (out / "spec.json").write_text(json.dumps(dict(title="First Sketch v0.3: sub and build", groups=groups), indent=1, ensure_ascii=False) + "\n"); (out / "measured.json").write_text(json.dumps(figures, indent=1) + "\n")


if __name__ == "__main__":
    main(Path(sys.argv[1]) if len(sys.argv) > 1 else M.HERE.parents[1] / "demos/song-v0.3")
