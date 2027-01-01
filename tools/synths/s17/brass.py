#!/usr/bin/env python3
"""S17, pair 3: what a synthesizer adds to brass stabs in a drop.   python brass.py OUT PARTS
Four bars of brass stabs over drums and kettledrums (M6.1 C, 104 BPM, D minor). C: the brass alone. A and B: one and the same synthesizer (stab.ichor) on the same ten hits, at the bottom or an octave above the trumpets.
PARTS: drums.wav and brass.wav from drop_parts.py."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import *  # noqa: E402, F403
BPM, LOOP, BRASS_DOWN = 104, 16, 2.0                                                                # A and B: the brass 2 dB softer, the same on both, which makes room for the synthesizer, so that the whole is as loud as in C
HITS = [(0, .55, 108), (1.5, .45, 100), (4, .55, 108), (5.5, .5, 104), (6.5, .6, 112), (8, .55, 108), (9.5, .45, 100), (12, .55, 108), (13.5, .5, 104), (14.5, .6, 112)]                     # those of the tuba
LINES = {"a": "D2 D2 Bb1 Bb1 Bb1 G1 G1 A1 A1 A1", "b": "D5 F5 F5 D5 A5 F5 F5 E5 C5 E5"}             # the roots, as deep as the tuba or an octave below it; the trumpets' notes an octave higher (where they rest, a note of the chord)
STEP = dict(C=0, D=2, E=4, F=5, G=7, A=9, B=11); key = lambda n: STEP[n[0]] - (n[1] == "b") + 12 * (int(n[-1]) + 1)
SOUND = (Path(__file__).resolve().parent / "stab.ichor").read_text()


def fitted(under, slot, want):
    lo, hi = -50.0, 40.0
    for _ in range(40):
        mid = (lo + hi) / 2; lo, hi = (mid, hi) if loud(under + gain(slot, mid)) < want else (lo, mid)
    return lo


def hits_in(x, low, high, over=0.25):
    """Energy of a band in the first quarter of a second of every hit, dB, mean over the hits"""
    sos = butter(4, [low, high], "band", fs=SR, output="sos"); y = (sosfilt(sos, x, axis=0) ** 2).sum(1); return float(np.mean([10 * np.log10(y[int(a * 60 / BPM * SR):int((a * 60 / BPM + over) * SR)].mean() + 1e-15) for a, _, _ in HITS]))


def main(out, parts):
    drums, brass = (sf.read(parts / f"{n}.wav")[0] for n in ("drums", "brass")); n, N = len(drums), 12; want = loud(drums + brass); duck = np.ones((n, 1))
    for q in (0.0, 1.5, 2.5, 4.0, 5.5, 6.5, 8.0, 9.5, 10.5, 12.0, 13.5, 14.5):                      # the kick of the beat pushes the brass down by 3.5 dB for a moment (4 and 110 ms): the same for the synthesizer
        i, d, r = round(q * 60 / BPM * SR), round(0.004 * SR), round(0.11 * SR); low = 10 ** (-3.5 / 20); dip = np.concatenate([1 - (1 - low) * 0.5 * (1 - np.cos(np.pi * np.arange(d) / d)), low + (1 - low) * 0.5 * (1 - np.cos(np.pi * np.arange(r) / r))])[:n - i]; duck[i:i + len(dip), 0] = np.minimum(duck[i:i + len(dip), 0], dip)
    notes = {s: [(key(k), a, l, v / 127) for k, (a, l, v) in zip(line.split(), HITS)] for s, line in LINES.items()}
    synth = {s: [x[:n] * duck for x in takes(SOUND, notes[s], BPM, LOOP, seconds=n / SR, n=N, tag=f"brass{s}")] for s in "ab"}; under = drums + gain(brass, -BRASS_DOWN); level = {s: fitted(under, synth[s][0], want) for s in "ab"}
    mix = {"c": [drums + brass] * N, **{s: [under + gain(x, level[s]) for x in synth[s]] for s in "ab"}}; files, up = {}, {}
    for s in "cab": files[s], up[s] = finish(mix[s][0], fade=0.15)
    found = {"low": chance("60 to 250 Hz in the first quarter of a second of each hit, dB, finished file", {s: [hits_in(finish(x, fade=0.15)[0], 60, 250) for x in v] for s, v in mix.items()}), "high": chance("1.5 to 6 kHz in the same moments, dB, finished file", {s: [hits_in(finish(x, fade=0.15)[0], 1500, 6000) for x in v] for s, v in mix.items()}),
             "synthesizer against the brass beside it, LU": {s: round(loud(gain(synth[s][0], level[s])) - loud(gain(brass, -BRASS_DOWN)), 1) for s in "ab"}, "kick and kettledrum: 30 to 60 Hz against C, dB": {s: round(hits_in(files[s], 30, 60) - hits_in(files["c"], 30, 60), 1) for s in "ab"},
             "control, the synthesizer of each side 6 dB softer: low of A, high of B": [round(hits_in(finish(under + gain(synth["a"][0], level["a"] - 6))[0], 60, 250), 1), round(hits_in(finish(under + gain(synth["b"][0], level["b"] - 6))[0], 1500, 6000), 1)],
             "octaves from 60 Hz to 16 kHz against C, dB": {s: [round(float(v), 1) for v in bands(files[s]) - bands(files["c"])] for s in "ab"}}
    beat = 60 / BPM; deliver(out, files, dict(
        pair=3, show="Brass stabs over drums and kettledrums in a drop, 104 BPM, D minor.", asks="what a synthesizer adds to the brass", slot="beside the brass", role="support", section="train", context="the drop of beats/brass-timpani, four bars; 104 bpm", c="c.wav", a="a.wav", b="b.wav",
        sentences=dict(C="C: the brass alone.", A="A: the brass, and a synthesizer bass that strikes the same hits at the bottom.", B="B: the brass, and the same synthesizer an octave above the trumpets, on the same hits."),
        question="Which stabs work better in this drop?", listen="Listen to the stabs: brass and drums play the same on all three sides, only what the synthesizer adds to them differs.", ways=dict(c="brass stabs, the brass alone", a="brass stabs, a synthesizer bass on the same hits", b="brass stabs, a synthesizer an octave above on the same hits"),
        one_part="where the synthesizer plays", settings_that_differ={"where the synthesizer plays": {s: LINES[s] for s in "ab"}}, c_is="no synthesizer, and the brass 2 dB stronger than in A and B",
        matched={"brass against C, dB": {s: -BRASS_DOWN for s in "ab"}, "fader of the synthesizer, so that the whole is as loud as C, dB": {s: round(v, 2) for s, v in level.items()}, "gain of the whole for -18 LUFS, dB": {s: round(v, 2) for s, v in up.items()}},
        same="drums and kettledrums to the sample, the take of the brass, the sound of the synthesizer, its ten hits, their lengths and strengths", places=[[round(a * beat, 2), round((a + 2) * beat, 2)] for a in (0, 5.5, 13.5)], first_moment="the first hit, 0.0 s",
        measured=found, slider=True, together=True, seed="fixed beforehand: brass 44 as in the beat, the synthesizer's first take; the further eleven are the same at other places in the song", from_="the drums of M6.1 C to the sample, its notes and seats for the brass, played anew by Orpheus 0.2.3 (828be04)"),
        "What a synthesizer adds to brass stabs", "C is the brass of a drop Lionel has kept (M6.1 C). A and B add one synthesizer on the same hits, in two places. 9.2 s, 48 kHz, 24 bit, -18 LUFS.")
    print(json.dumps(found, indent=1))


if __name__ == "__main__": main(Path(sys.argv[1]), Path(sys.argv[2]))
