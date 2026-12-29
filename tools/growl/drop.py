#!/usr/bin/env python3
"""Plays growls as phrases and builds a drop out of them. numpy only.

  drop.py ICHOR_RENDER phrase OUT_FOLDER 01-name.ichor ...    each patch plays the score next to it (01-name.score), alone and over the beat
  drop.py ICHOR_RENDER drop OUT_FOLDER drop.arrange           a passage put together from the bars of several scores
  drop.py ICHOR_RENDER set OUT_FOLDER drop.arrange            a whole take: every growl beside the arrangement, the passage, and a READ ME
  drop.py ICHOR_RENDER look 01-name.ichor ...                 measures them, sub and growl apart, and how different the hits of a phrase are

A score is text. A bar has 48 steps: 1/16 = 3, 1/16 triplet = 2, 1/8 triplet = 4, 1/8 = 6, a beat = 12; the snare falls on step 24. One line per note:

  bars 4
  1:0   10  F1   0.9   m1=0.2>0.9  m3=0        bar:step, length in steps, note, velocity, then macros (m1 to m8) and bend
  1:24  6   F1+12 1    bend=0>-1               a>b moves over the note, also a>b>c; a single value is set just before the note and stays

Notes are names (F1 = 29) with an optional +/- number of semitones. The macros of a sound are its gestures: give every hit its own.

An arrangement lists what stands where, and the drums of every bar (A plain, B with a pick-up kick, S with a stop on the last beat, F fill, - none):

  bars 16
  drums A B A S  A B A F ...
  5  03-scream  1-2                  at bar 5 bars 1 to 2 of 03-scream.score; optional: a transposition (+3), and only steps 0-23 of them (@0-23)
  gain 03-scream -1.5                dB, if one sound needs it

Bass and drums always meet at the same level. All files of a run come out equally loud. Existing files are never overwritten.
"""
import re, subprocess, sys, tempfile
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import measure as ms, listening_set as ls

SR, BPM, LUFS, CEIL = 48000, 145.0, -12.0, 10 ** (-1 / 20)
BASS, DRUMS = -14.0, -16.0                                           # loudness of the two before they meet
BAR = 240 / BPM; STEP = BAR / 48; TAIL = 0.6
NAMES = dict(C=0, D=2, E=4, F=5, G=7, A=9, B=11)


def note(s):
    m = re.fullmatch(r'([A-G])([#b]?)(-?\d)([+-]\d+)?', s)
    if not m: sys.exit('not a note: ' + s)
    return NAMES[m[1]] + {'#': 1, 'b': -1, '': 0}[m[2]] + 12 * (int(m[3]) + 1) + int(m[4] or 0)          # F1 = 29


def read_score(path):                                                # (step, length, note, velocity, {what: [values]}), number of bars
    out, bars = [], 4
    for k, line in enumerate(Path(path).read_text().splitlines(), 1):
        w = line.split('#', 1)[0].split() if not re.search(r'[A-G]#', line) else re.split(r'\s#\s?', line)[0].split()
        if not w or w[0].startswith('#'): continue
        if w[0] == 'bars': bars = int(w[1]); continue
        try:
            b, s = w[0].split(':'); moves = {a: [float(v) for v in x.split('>')] for a, x in (q.split('=') for q in w[4:])}
            assert all(re.fullmatch(r'm[1-8]|bend', a) for a in moves)
            out.append(((int(b) - 1) * 48 + float(s), float(w[1]), note(w[2]), float(w[3]), moves))
        except (ValueError, IndexError, AssertionError): sys.exit('%s line %d: cannot read "%s"' % (path, k, line))
    out.sort(key=lambda n: n[0])
    for a, b in zip(out, out[1:]):
        if a[0] + a[1] > b[0] + 1e-6: print('%s: the note at step %g runs into the next one' % (Path(path).name, a[0]))
    return out, bars


def play(tool, patch, score, bars, extra='', tail=TAIL):
    with tempfile.TemporaryDirectory() as d:
        t = d + '/p.ichor'; Path(t).write_text(Path(patch).read_text() + '\n' + extra); w = d + '/a.wav'; lines = []
        for s, l, _, _, moves in score:
            for what, v in moves.items():
                what = 'bend' if what == 'bend' else 'macro' + what[1]
                lines.append((max(0, s * STEP - 0.0015), what, v[0]))
                if len(v) > 1: lines += [(s * STEP + x * l * STEP, what, float(np.interp(x, np.linspace(0, 1, len(v)), v))) for x in np.linspace(0, 1, max(3, int(l * STEP / 0.006)))[1:]]
            if 'bend' not in moves: lines.append((max(0, s * STEP - 0.0015), 'bend', 0.0))
        Path(d + '/m').write_text(''.join('%.5f %s %.5f\n' % q for q in sorted(lines, key=lambda q: q[0])))
        seq = ','.join('%d@%.5f:%.5f:%.3f' % (n, s * STEP, l * STEP, v) for s, l, n, v, _ in score); n = int((bars * BAR + tail) * SR)
        r = subprocess.run([tool, '--render', t, w, '--seq', seq, '--bpm', str(BPM), '--tail', '%.3f' % (bars * BAR + tail), '--moves', d + '/m'], capture_output=True, text=True)
        if r.returncode or 'line ' in r.stderr: sys.exit('%s: %s' % (patch, r.stderr))
        x, _ = ms.read(w)
    x = np.pad(x, ((0, max(0, n - len(x))), (0, 0)))[:n].copy(); f = int(0.03 * SR); x[-f:] *= np.linspace(1, 0, f)[:, None]
    return x


def drums(pattern, tail=TAIL):                                       # one letter per bar; returns the drums and how the bass makes room for them
    rng = np.random.default_rng(7); n = int((len(pattern) * BAR + tail) * SR); y = np.zeros((n, 2)); g = np.ones(n); kick, snare, hat = ls.kit(rng); T = np.arange(n) / SR

    def put(s, d, gain, pan=0.0):
        i = int(round(s * STEP * SR)); d = (d * np.minimum(1, (len(d) - np.arange(len(d))) / 2400))[:max(0, n - i)]; y[i:i + len(d)] += d[:, None] * gain * np.array([1 - max(0, pan), 1 + min(0, pan)])

    def dip(s, depth, hold): d = T - s * STEP; np.minimum(g, np.where(d < -0.004, 1, np.where(d < hold, 1 - depth, 1 - depth * np.exp(-np.maximum(d - hold, 0) / 0.035))), out=g)
    for b, c in enumerate(pattern):
        o = 48 * b
        if c == '-': continue
        kicks, snares, hats = [0], [24], list(range(0, 48, 6))
        if c == 'B': kicks += [42]
        if c == 'S': hats = [h for h in hats if h < 36]
        if c == 'F': kicks, snares, hats = [0, 18], [24, 30, 36, 39, 42, 45], [0, 6, 12, 18]
        for s in kicks: put(o + s, kick, 0.95); dip(o + s, 0.8, 0.035)
        for s in snares: put(o + s, snare, 0.72 if s == 24 else 0.35 + 0.02 * (s - 24)); dip(o + s, 0.3, 0.01)
        for s in hats: put(o + s, hat, 0.20 if s % 12 else 0.12, 0.25)
    k = np.hanning(385); return y, np.convolve(np.pad(g, 192, 'edge'), k / k.sum(), 'valid')[:, None]


def level(x, to): return x * 10 ** ((to - ms.lufs(x, SR)) / 20)


def finish(out, files):                                              # all equally loud, as loud as the peakiest allows
    out = Path(out); out.mkdir(parents=True, exist_ok=True); to = min([LUFS] + [ms.lufs(x, SR) + 20 * np.log10(CEIL / np.abs(x).max()) for _, x in files])
    for f, x in files: y = level(x, to); ls.save(out / f, y); print('%-40s %6.1f LUFS  peak %5.1f dBFS' % (f, ms.lufs(y, SR), 20 * np.log10(np.abs(y).max())))


def phrases(tool, patches):
    files = []
    for p in map(Path, patches):
        score, bars = read_score(p.with_suffix('.score')); x = level(play(tool, p, score, bars), BASS); d, g = drums(('ABAF' * 8)[:bars]); files += [(p.stem + '.wav', x), (p.stem + '-with-beat.wav', x * g + level(d, DRUMS))]
    return files


NOSUB, ONLYSUB = 'sub.level = 0\n', 'osc1.level = 0\nosc2.level = 0\nosc3.level = 0\nnoise.level = 0\n'


def arrange(tool, path):
    path = Path(path); parts, gains, bars, beat = {}, {}, 16, ''
    for line in path.read_text().splitlines():
        w = line.split()
        if not w or w[0].startswith('#'): continue
        if w[0] == 'bars': bars = int(w[1])
        elif w[0] == 'drums': beat += ''.join(w[1:])
        elif w[0] == 'gain': gains[w[1]] = float(w[2])
        else:
            a, _, b = w[2].partition('-'); a, b = int(a), int(b or a); lo, hi, up = 0, 48 * (b - a + 1), 0
            for q in w[3:]:
                if q[0] == '@': lo, hi = map(float, q[1:].split('-'))
                else: up = int(q)
            for s, l, n, v, m in read_score(path.with_name(w[1] + '.score'))[0]:
                r = s - 48 * (a - 1)
                if lo <= r < hi: parts.setdefault(w[1], []).append((r + 48 * (int(w[0]) - 1), min(l, hi - r), n + up, v, m))
    assert len(beat) == bars, 'drums must name every bar'
    whole = sorted((n[0], n[0] + n[1], k) for k, v in parts.items() for n in v)
    for a, b in zip(whole, whole[1:]):
        if a[1] > b[0] + 1e-6: print('step %g: %s still sounds when %s starts' % (b[0], a[2], b[2]))
    mix = {k: 0 for k in ('all', 'nosub')}
    for k, v in parts.items():                                       # every sound as loud here as in its own phrase
        p = path.with_name(k + '.ichor'); s, n = read_score(p.with_suffix('.score')); c = 10 ** ((BASS + gains.get(k, 0) - ms.lufs(play(tool, p, s, n), SR)) / 20); v.sort(key=lambda q: q[0])
        mix['all'] = mix['all'] + c * play(tool, p, v, bars); mix['nosub'] = mix['nosub'] + c * play(tool, p, v, bars, NOSUB)
    d, g = drums(beat); c = 10 ** ((BASS - ms.lufs(mix['all'], SR)) / 20); d = level(d, DRUMS)
    return [(path.stem + '.wav', c * mix['all'] * g + d), (path.stem + '-without-drums.wav', c * mix['all']), (path.stem + '-without-sub.wav', c * mix['nosub'] * g + d)]


def take(tool, out, path, intro):
    path = Path(path); patches = sorted(path.parent.glob('*.ichor')); finish(out, phrases(tool, patches) + arrange(tool, path)); lines = []
    for p in patches + [path]:
        t = p.read_text(); name = re.search(r'^name = (.+)$', t, re.M); lines.append('%s  %s\n    %s' % (p.stem[:2], name[1] if name else 'Drop', re.search(r'^# listen: (.+)$', t, re.M)[1]))
    with open(Path(out) / 'READ ME.txt', 'x') as f: f.write((intro + '\n\n' if intro else '') + '%g bpm. Every growl plays its own four bars, once alone and once with a plain beat. All files are equally loud.\nPlease use headphones or speakers with bass, not the laptop.\n\n' % BPM + '\n'.join(lines) + '\n')


def variety(x, score):                                               # how far apart the hits of a phrase are, moment by moment: median over all pairs, dB
    B, _, t = ms.bands(x.mean(1), SR); hits = []
    for s, l, *_ in score:
        i = np.searchsorted(t, s * STEP + 0.02); n = 24
        if l * STEP > 0.12 and i + n <= len(B): hits.append(B[i:i + n] - B[i:i + n].mean())
    d = [np.sqrt(((a - b) ** 2).mean()) for k, a in enumerate(hits) for b in hits[k + 1:]]
    return float(np.median(d)) if d else 0.0


def look(tool, patches):
    rows = []
    for p in map(Path, patches):
        score, bars = read_score(p.with_suffix('.score')) if p.with_suffix('.score').exists() else ([(4 * s, 4 * l, n, 0.8, {}) for n, s, l in ls.notes()], 5)
        low = 440 * 2 ** ((min(n[2] for n in score) - 69) / 12); quiet = 'global.limiter = Off\nglobal.volume = -14\n'
        for kind, extra in (('whole', ''), ('growl', NOSUB)):
            x = play(tool, p, score, bars, extra + quiet); r = ms.analyse(x, SR, BPM, low); r['file'] = p.stem + ' ' + kind; r['hits'] = variety(x, score) if kind == 'growl' else 0.0; rows.append(r)
    ms.table(rows)


if __name__ == '__main__':
    a = sys.argv[1:]; intro = ''
    if '--intro' in a: k = a.index('--intro'); intro = a[k + 1]; del a[k:k + 2]
    if len(a) < 3 or a[1] not in ('phrase', 'drop', 'set', 'look'): sys.exit(__doc__)
    if a[1] == 'phrase': finish(a[2], phrases(a[0], a[3:]))
    elif a[1] == 'drop': finish(a[2], arrange(a[0], a[3]))
    elif a[1] == 'set': take(a[0], a[2], a[3], intro)
    else: look(a[0], a[2:])
