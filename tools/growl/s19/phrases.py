"""Two growls for the new drop (S19.3), each with a phrase of its own of four bars, and the sine under it. 148 BPM, F minor, a loop of 16 quarters, snares on 2, 6, 10, 14.

A hit: (start, length, key, {gesture: value or [(part of the hit 0..1, value), ...]}). What a hit does not name goes back to the sound's own value."""
import json, re, sys
from pathlib import Path
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent; sys.path.insert(0, str(HERE.parents[1] / "synths" / "s17"))
from common import *
BPM, LOOP = 148, 16
Q = 60 / BPM
T = 1 / 3
F, GB, AB, EB, C, DB = 29, 30, 32, 27, 24, 25

# one word, said again and again; long ones wander, short ones stay shut; the top of the phrase is the long fall in bar 4
HINGE = [
    (0, .95, F, {}), (1.25, .3, F, dict(SHUT=.7)),
    (2.75, .22, F, dict(SHUT=.5)), (3, .7, GB, dict(TEAR=.4)), (4, .7, F, dict(CHATTER=1)), (5, .3, F + 12, dict(FALL=.5, METAL=.6)),
    (6.5, .22, F, dict(SHUT=.7)), (6.75, .22, F, dict(SHUT=.4)), (7, .7, AB, dict(TEAR=.3)), (8, .95, F, {}), (9.25, .38, F, dict(CHATTER=1, SPEED=1, TEAR=.4)),
    (10.75, .22, F, dict(SHUT=.5)), (11, .7, GB, dict(TEAR=.4)), (12, 1.3, F, dict(TEAR=[(0, .1), (1, 1)], CHATTER=[(0, .2), (.4, .2), (.55, 1), (1, 1)], SPEED=[(0, 0), (.55, 0), (1, 1)])),
    (14.5, .2, F, dict(SHUT=.7)), (14.75, .2, F + 12, dict(FALL=1, TEAR=.8)),
]
# a gallop in triplets that runs down once like a ratchet, jumps an octave for an answer and stops dead
RATCHET = [
    (0, .6, F, dict(TEAR=.3)), (2 * T, .28, F, dict(SHUT=.5)), (1, .28, F, dict(SHUT=.3)), (4 * T, .3, F + 12, dict(FALL=.6)),
    (8 * T, .28, F, dict(SHUT=.5)), (3, .6, GB, dict(TEAR=.3)), (11 * T, .28, F, dict(SHUT=.3)), (4, 1.3, F, dict(SPEED=[(0, 1), (.25, 1), (.3, .6), (.55, .6), (.6, 0), (1, 0)], TEAR=[(0, .8), (1, .1)], HOLD=[(0, .6), (.6, 0)])),
    (20 * T, .28, F, dict(SHUT=.5)), (7, .28, F, dict(SHUT=.3)), (22 * T, .6, AB, dict(TEAR=.3)), (8, .6, F, dict(TEAR=.3)), (26 * T, .28, F, dict(SHUT=.5)), (9, .28, F, dict(SHUT=.3)), (28 * T, .3, F + 12, dict(FALL=.6)),
    (32 * T, .28, F, dict(SHUT=.5)), (11, .6, GB, dict(TEAR=.4)), (35 * T, .28, F, dict(SHUT=.3)), (12, .94, F, dict(TEAR=[(0, .2), (1, .9)])), (13, .3, EB, dict(METAL=.5, TEAR=.5)),
    (43 * T, .28, F + 12, dict(FALL=.8, TEAR=.6)), (44 * T, .28, F, dict(SHUT=.3)),
]


def names(text): return {**{m[2].strip(): f"macro{m[1]}" for m in re.finditer(r"^macro(\d)\.name = (.+)$", text, re.M)}, "WHEEL": "wheel"}


def moves(text, hits):
    """Every macro a phrase touches gets a value at every hit, a moment before it; ramps in steps of a 32nd of a quarter"""
    ids = names(text); rest = {n: float(m[1]) if (m := re.search(rf"^{i} = (.+)$", text, re.M)) else 0.0 for n, i in ids.items()}; used = sorted({n for h in hits for n in h[3]}); out = []
    for s, l, _, g in hits:
        for n in used:
            v = g.get(n, rest[n])
            if not isinstance(v, list): out.append((max(0, s - .03), ids[n], v)); continue
            for i in range(round(l * 32) + 1): out.append((max(0, s - (.03 if i == 0 else 0)) + i / 32, ids[n], float(np.interp(i / 32 / l, [p for p, _ in v], [q for _, q in v]))))
    return sorted(out, key=lambda m: m[0])


def growl(text, hits, take=0, tag="g", **k): return play(text, [(n, s, l, .95) for s, l, n, _ in hits], BPM, LOOP, take=take, tag=tag, moves=moves(text, hits), **k)
