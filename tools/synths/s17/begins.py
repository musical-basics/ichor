#!/usr/bin/env python3
"""S17, pair 2: how a chord begins.   python begins.py OUT [PARTS]
Synthesizer chords over the beat that builds of C4.2 (112 BPM, C minor), under its trumpet. The chords are those of its strings, note for note, played by the warm pad that Lionel took in L37.1, in the place of the strings. What differs: how each chord begins.
PARTS: f-bass, -drums, -lead, -run.wav, written by ../lead_parts.py."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402, F403
BPM, LOOP, BEHIND, HELD = 112, 20, 1.0, 0.9                                                                    # the chords so many LU behind the trumpet
CHORDS = [(0, 4, "F3 G3 B3"), (4, 2, "Eb3 G3 C4"), (6, 2, "Eb3 G3 C4"), (8, 2, "Eb3 G3 C4"), (10, 2, "D3 F#3 C4"), (12, 2, "D3 G3 C4"), (14, 2, "D3 G3 B3"), (16, 4, "Eb3 G3 C4")]
STEP = dict(C=0, D=2, E=4, F=5, G=7, A=9, B=11); key = lambda n: STEP[n[0]] + ("#" in n) - ("b" in n[1:]) + 12 * (int(n[-1]) + 1)
# the pad of L37.1; on all sides opened a little further, so that it is heard through the beat, with less hall, and let go sooner, because the chords change every second
PAD = setting((Path(__file__).resolve().parents[1] / "pad-warm.ichor").read_text(), macro1=0.8, macro4=0.15, env1__release=0.06, env2__release=0.06, fx__util__on="On", fx__order="dist, chorus, eq, util, reverb")
LONG = {2: 2 * 60 / BPM * HELD, 4: 4 * 60 / BPM * HELD}                                              # seconds a chord is held
START = {"env1.attack", "env1.acurve", "env3.attack", "env3.decay", "env3.sustain", "env3.release", "env3.dcurve"}                       # all that may differ, and the routes of envelope 3
SNAP = "mod = env3 -> filter.cutoff : 0.27\nmod = env3 -> osc1.level : 0.45\nmod = env3 -> osc2.level : 0.4\nmod = env3 -> fx.util.gain : 0.13\n"
def snap(t): return setting(t, env1__attack=0.002, env3__attack=0.001, env3__decay=0.16, env3__sustain=0, env3__release=0.05, env3__dcurve=-0.4) + SNAP
def swell(t, beats): return setting(t, env1__attack=round(LONG[beats], 3), env1__acurve=0.3)
SIDES = {"c": {2: PAD, 4: PAD}, "a": {2: snap(PAD), 4: snap(PAD)}, "b": {2: swell(PAD, 2), 4: swell(PAD, 4)}}
PLAIN = {"c": "each chord fades in softly within 0.6 s, as the pad does by itself", "a": "each chord is there at once (2 ms), with a bright, strong stroke that is gone after 0.16 s", "b": "each chord begins at nothing and is at its strongest just before the next one (0.96 s, the long ones 1.93 s)"}


def chords(side, n, take):
    """Long and short chords are two passes of the same pad, because the swell takes as long as the chord"""
    return sum(play(SIDES[side][d], [(key(k), a, l * HELD, 0.8) for a, l, c in CHORDS if l == d for k in c.split()], BPM, LOOP, seconds=n / SR, take=take, tag=f"begin{side}{d}") for d in (2, 4))


def rise(x):
    """(level of the first 0.1 s of a chord against its middle, level of its last 0.15 s against its middle), dB, mean over the chords, 200 Hz to 4 kHz"""
    y = (sosfilt(butter(3, [200, 4000], "band", fs=SR, output="sos"), x, axis=0) ** 2).sum(1); db = lambda p, q: 10 * np.log10(y[int(p * SR):int(q * SR)].mean() + 1e-15); out = []
    for a, l, _ in CHORDS: s, d = a * 60 / BPM, l * 60 / BPM * HELD; out.append((db(s, s + 0.1) - db(s + 0.4 * d, s + 0.6 * d), db(s + d - 0.15, s + d) - db(s + 0.4 * d, s + 0.6 * d)))
    return np.mean(out, 0)


def front(lead, rest):
    sos = butter(4, [600, 4000], "band", fs=SR, output="sos"); w = SR // 20; e = lambda x: (sosfilt(sos, x, axis=0) ** 2).sum(1)[:len(x) // w * w].reshape(-1, w).mean(1); a, b = e(lead), e(rest); on = a > 0.1 * np.percentile(a, 90); return round(float(np.median(10 * np.log10(a[on] / b[on]))), 1)


def main(out, parts):
    p = {k: sf.read(parts / f"f-{k}.wav")[0] for k in ("bass", "drums", "lead", "run", "strings")}; n, N = len(p["bass"]), 8; under, level = p["bass"] + p["drums"] + p["lead"] + p["run"], loud(p["lead"]) - BEHIND
    pad = {s: [chords(s, n, i) for i in range(N)] for s in SIDES}; moved = {s: round(level - loud(v[0]), 2) for s, v in pad.items()}; pad = {s: [gain(x, level - loud(x)) for x in v] for s, v in pad.items()}
    files, up = {}, {}
    for s in SIDES: files[s], up[s] = finish(under + pad[s][0], fade=0.25)
    faster = setting(PAD, env1__attack=0.002); SIDES_X = {2: faster, 4: faster}; control = []
    for i in range(3): x = sum(play(SIDES_X[d], [(key(k), a, l * HELD, 0.8) for a, l, c in CHORDS if l == d for k in c.split()], BPM, LOOP, seconds=n / SR, take=i, tag=f"beginx{d}") for d in (2, 4)); control.append(gain(x, level - loud(x)))
    for a, b in ("ab", "ca", "cb"):
        for d in (2, 4):
            if [k for k in differ(SIDES[a][d], SIDES[b][d]) if k not in START and "env3" not in k]: raise SystemExit(f"{a} and {b} differ in more than how a chord begins")
    stands = {s: np.mean([bands(np.vstack([x[int((a + l * 0.55) * 60 / BPM * SR):int((a + l * 0.95) * 60 / BPM * SR)] for a, l, _ in CHORDS])) for x in v], 0) for s, v in pad.items()}; stands = {s: v - 10 * np.log10(sum(10 ** (v / 10))) for s, v in stands.items()}
    found = {"begins": chance("the first 0.1 s of a chord against its middle, dB, 200 Hz to 4 kHz, finished file", {s: [rise(under + x)[0] for x in v] for s, v in pad.items()}), "ends": chance("the last 0.15 s of a chord against its middle, the same way", {s: [rise(under + x)[1] for x in v] for s, v in pad.items()}),
             "the chords alone, first 0.1 s and last 0.15 s against the middle, dB": {s: [round(float(q), 1) for q in np.mean([rise(x) for x in v], 0)] for s, v in pad.items()}, "control, C there at once (2 ms) but without the stroke, finished file, first 0.1 s and last 0.15 s": [round(float(q), 1) for q in np.mean([rise(under + x) for x in control], 0)],
             "the trumpet against everybody else while it plays, 600 Hz to 4 kHz, dB, middle of its notes": {s: front(p["lead"], under - p["lead"] + v[0]) for s, v in pad.items()}, "the beat without chords, the same": [round(float(q), 1) for q in rise(under)],
             "tone in the second half of the chords against C, octaves from 60 Hz to 4 kHz, dB": {s: [round(float(q), 1) for q in (stands[s] - stands["c"])[:6]] for s in "ab"}}
    beat = 60 / BPM; deliver(out, files, dict(
        pair=2, show="Synthesizer chords under a trumpet, over a beat that builds, 112 BPM, C minor.", asks="how a chord begins", slot="chords", role="support", section="transition", context="backbeat that builds, 112", c="c.wav", a="a.wav", b="b.wav",
        sentences=dict(C="C: the warm pad of L37.1, beginning as it does by itself: each chord fades in softly.", A="A: the same chords, but each one snaps: it is there at once, with a short bright stroke.", B="B: the same chords, but each one swells: it begins at nothing and is strongest just before the next one."),
        question="Which chords work better in this build?", listen="Listen to the chords behind the trumpet: notes, length and loudness are the same, only how each one begins differs.", ways=dict(c="chords, soft start", a="chords, each one snaps", b="chords, each one swells"),
        one_part="how each chord begins", settings_that_differ={"how each chord begins": {s: PLAIN[s] for s in "ab"}}, c_is=PLAIN["c"], settings_in_detail={f"{d} beats": {k: dict(a=a, b=b) for k, (a, b) in differ(SIDES["a"][d], SIDES["b"][d]).items()} for d in (2, 4)},
        matched={"fader of the chords, so that they are equally loud, dB": moved, "gain of the whole for -18 LUFS, dB": {s: round(v, 2) for s, v in up.items()}}, same="notes, length, sound of the pad once the chord stands, its level; trumpet, running cellos, bass and drums to the sample. Against the pad of L37.1 it is opened further, has less hall and is let go sooner, on all three sides",
        places=[[round(a * beat, 2), round((a + 4) * beat, 2)] for a in (0, 6, 12)], first_moment="the first chord, 0.0 s", measured=found, slider=True, together=False, seed="fixed beforehand: the first take; the further seven are the same at other places in the song", from_="beat, trumpet, cellos and chords of C4.2 B, the pad of L37.1 A in the place of the strings, louder than they were"),
        "How a chord begins", "The chords of a build Lionel has kept, played by the pad Lionel has taken. A and B change one thing, how each chord begins. 10.7 s, 48 kHz, 24 bit, -18 LUFS.")
    print(json.dumps(found, indent=1)); print("strings were", round(loud(p["strings"]), 1), "chords now", round(level, 1)); return pad


if __name__ == "__main__": main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(SCRATCH + "/ichor/syn/lead3"))
