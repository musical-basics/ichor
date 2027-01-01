#!/usr/bin/env python3
"""S17, pair 1: how thick a lead is.   python thick.py OUT [PARTS]
The soaring saw over the half-time drop of C4.1, as Lionel took it over the trumpet in L37.3 (its file A is C here, to the sample but for the level). What differs: how many voices the saw has and how far apart they are. One gain for all three files, so drums and everybody else are equally loud to the sample.
(Until 1 January 2027, 3 am, A was one single voice: 16.9 cents thick against 17.6 in C, hardly to be told from it.)
PARTS: variant-bass, -brass, -run, -drums, -lead.wav of place d of that round, one loop each, written by ../stems_d.py."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402, F403
from scipy.signal import butter, hilbert, sosfiltfilt
BPM, LOOP, LONG = 148, 16, round(20 * 60 / 148 * SR)
TUNE = [(62, 0, 1.5, .85), (69, 1.5, 2.5, .85), (74, 4, 1.5, .85), (73, 5.5, 2.5, .85), (69, 8, 1.5, .85), (77, 9.5, 2.5, .85), (74, 12, 1.5, .85), (79, 13.5, 2.5, .85)]
SAW = (Path(__file__).resolve().parents[1] / "lead-soaring.ichor").read_text()
VOICES = {"osc1.level", "osc2.level", "osc2.unison", "osc2.detune"}                       # all that may differ: one voice in the middle (osc1), the others around it (osc2). Together always as strong as in C: 0.72 and 0.5
SIDES = {"c": SAW, "a": setting(SAW, osc1__level=0.25, osc2__level=0.84, osc2__unison=8, osc2__detune=0.28), "b": setting(SAW, osc1__level=0.25, osc2__level=0.84, osc2__unison=14, osc2__detune=0.45)}
PLAIN = {"c": "5 voices: one in the middle, two 3 cents and two 14 cents beside it", "a": "9 voices: one in the middle, eight up to 28 cents beside it", "b": "15 voices: one in the middle, fourteen up to 45 cents beside it"}


NOTES = [[0.892, 1.622, 69], [2.514, 3.243, 73], [4.135, 4.865, 77], [5.757, 6.486, 79], [7.378, 7.946, 69]]          # [from s, to s, midi]: the long notes, without the slide into them


def thick(x):
    """How far the partials of a note spread, cents, middle of the notes: one voice is a line, many voices out of tune are a band. The measure of the Sound Design Lab (lab/heard.py, thick), so that both say the same number"""
    size, out = 2 ** 17, []
    for a, b, k in NOTES:
        y = x[int((a + 0.02) * SR):int(b * SR)].T; p, step, rows = (np.abs(np.fft.rfft(y * np.hanning(y.shape[1]), size, axis=1)) ** 2).sum(0), SR / size, []
        for h in range(1, 41):
            hz = h * 440 * 2 ** ((k - 69) / 12)
            if 900 <= hz <= 5000 and hz * (2 ** (1 / 12) - 1) > 3 / (b - a):
                i = np.arange(int(hz * 2 ** (-0.05) / step), int(hz * 2 ** 0.05 / step) + 1); c = 1200 * np.log2(i * step / hz); q = p[i]; mid = (q * c).sum() / q.sum(); rows.append((q.sum(), np.sqrt((q * (c - mid) ** 2).sum() / q.sum())))
        w, v = np.array(rows).T; out.append(float((np.sqrt(w) * v).sum() / np.sqrt(w).sum()))
    return float(np.median(out))


def wobble(x):
    """How much the partials 2 to 6 of the four long notes come and go, dB: voices that lie apart beat against each other, one voice does not"""
    m, out = x.mean(1), []
    for k, a, l, _ in TUNE:
        if l < 2: continue
        f, i, j = 440 * 2 ** ((k - 69) / 12), int((a + 0.9) * 60 / BPM * SR), int((a + l - 0.15) * 60 / BPM * SR)
        for h in range(2, 7): out.append((20 * np.log10(np.abs(hilbert(sosfiltfilt(butter(3, [f * h * 2 ** (-1 / 12), f * h * 2 ** (1 / 12)], "band", fs=SR, output="sos"), m))[i:j]) + 1e-9)).std())
    return float(np.mean(out))


def main(out, parts):
    loop = {k: sf.read(parts / f"variant-{k}.wav")[0] for k in ("bass", "brass", "run", "drums", "lead")}; tile = lambda x: np.vstack([x, x])[:LONG]
    under, level = sum(tile(loop[k]) for k in ("bass", "brass", "run", "drums")), loud(tile(loop["lead"])); N = 12
    lead = {s: [x for x in takes(t, TUNE, BPM, LOOP, seconds=LONG / SR, n=N, tag=f"thick{s}", extra=0.06, lead_in=0)] for s, t in SIDES.items()}; control = takes(setting(SAW, osc2__detune=0.03), TUNE, BPM, LOOP, seconds=LONG / SR, n=N, tag="thickx", extra=0.06, lead_in=0)
    lead, moved = {s: [gain(x, level - loud(x)) for x in v] for s, v in lead.items()}, {s: round(level - loud(v[0]), 2) for s, v in lead.items()}; control = [gain(x, level - loud(x)) for x in control]
    files, up = {}, {}
    for s in SIDES: files[s], up[s] = finish(under + lead[s][0], up=up.get("c"))                     # C at -18 LUFS, A and B with the same gain
    for a, b in ("ab", "ca", "cb"):
        if not set(differ(SIDES[a], SIDES[b])) <= VOICES: raise SystemExit(f"{a} and {b} differ in more than their voices")
    tone = {s: np.mean([bands(x) for x in v], 0) for s, v in lead.items()}; found = chance("how far the partials of the long notes spread, cents, in the finished file", {s: [thick(under + x) for x in v] for s, v in lead.items()}); found["beating"] = chance("how much the partials 2 to 6 of the long notes come and go, dB, in the finished file (voices that lie apart beat against each other)", {s: [wobble(under + x) for x in v] for s, v in lead.items()})
    found.update({"control, C with its side voices drawn together to 3 cents, cents": round(float(np.mean([thick(under + x) for x in control])), 1),
                  "tone of the lead against C, octaves from 120 Hz to 16 kHz, dB": {s: [round(float(v), 1) for v in tone[s] - tone["c"]][1:] for s in "ab"}, "the lead in mono, dB": {s: round(float(np.mean([loud(np.repeat(x.mean(1, keepdims=True), 2, 1)) - loud(x) for x in v])), 1) for s, v in lead.items()}})
    beat = 60 / BPM; deliver(out, files, dict(
        pair=1, show="A synthesizer leads over a hard half-time drop, 148 BPM, D minor.", asks="how thick a lead is", slot="lead", role="lead", section="train", context="half-time drop with brass chords, 148", c="c.wav", a="a.wav", b="b.wav",
        sentences=dict(C="C: the soaring saw as you took it over the trumpet: a few voices, slightly out of tune with each other.", A="A: the same saw with more voices, twice as far apart. Fuller than C, every note is a little broader.", B="B: the same saw with many voices, far apart. Thick and wide, like a crowd on every note."),
        question="Which lead works better in this drop?", listen="Listen to the tune: notes, tone and loudness are the same, only how many voices play it differs.", ways=dict(c="lead, a few voices slightly apart", a="lead, more voices wider apart", b="lead, many voices far apart"),
        one_part="voices of the saw", settings_that_differ={"voices of the saw": {s: PLAIN[s] + " (" + ", ".join(f"{k} {v[0 if s == 'a' else 1]}" for k, v in differ(SIDES["a"], SIDES["b"]).items()) + ")" for s in "ab"}}, c_is=PLAIN["c"],
        settings_in_detail={k: dict(a=a, b=b) for k, (a, b) in differ(SIDES["a"], SIDES["b"]).items()}, matched={"the lead set to the loudness that the trumpet had there, dB": moved, "gain of the whole, one for all, C at -18 LUFS, dB": {s: round(v, 2) for s, v in up.items()}},
        same="tune, glide, vibrato, filter, echo and hall; the deep octave stays one voice on all sides, so nothing beats in the low notes; the beat to the sample", places=[[round(a * beat, 2), round((a + l) * beat, 2)] for _, a, l, _ in TUNE if l > 2], first_moment="the first note, 0.0 s", notes=NOTES,
        measured=found, slider=True, together=False, seed="fixed beforehand: the first take is the one that is given; the further eleven are the same at other places in the song", from_="beat and tune of C4.1 A, the saw of L37.3 A"),
        "How thick a lead is", "C is what Lionel took in L37.3. A and B change one thing, the voices of the saw, and go the same way: more of them, further apart, B further than A. 8.1 s, 48 kHz, 24 bit, -18 LUFS.")
    print(json.dumps(found, indent=1)); return files


if __name__ == "__main__": main(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else Path(SCRATCH + "/ichor/syn/d"))
