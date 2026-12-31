#!/usr/bin/env python3
"""Two growls that share a phrase: plays them, and says who has which part of the sound. numpy only.

  pair.py ICHOR_RENDER play OUT_FOLDER bolt-hammer.pair ...    both together, every part alone, and the notes as MIDI, one track for each part. Nothing is overwritten
  pair.py ICHOR_RENDER look bolt-hammer.pair ...               levels and bands of every part where it plays alone and where both play, and what lies between 80 and 200 Hz

A pair is text. Parts first, then notes as in a score of drop.py (a bar has 48 steps, a beat 12), each with the part that plays it in front:

  bpm 145
  bars 4
  part hammer trip-hammer.ichor -0.5     name, patch, dB
  hammer      1:0  17 F1 1    m6=0       bar:step, length in steps, note, velocity, macros (m1 to m8) and bend; a>b moves over the note
  hammer+bolt 1:24 10 F1 1    m6=1       both strike. m6 is SHARE in these patches: each of them leaves the other one its part of the sound
"""
import sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import drop as dr, listening_set as ls, measure as ms

BANDS = ((20, 80), (80, 200), (200, 500), (500, 1200), (1200, 3000), (3000, 8000))


def read(path):                                                      # bpm, bars, {part: (patch, dB)}, {part: score}
    path = Path(path); bpm, bars, parts, scores = 145.0, 4, {}, {}
    for k, line in enumerate(path.read_text().splitlines(), 1):
        w = line.split()
        if not w or w[0].startswith('#'): continue
        if w[0] == 'bpm': bpm = float(w[1])
        elif w[0] == 'bars': bars = int(w[1])
        elif w[0] == 'part': parts[w[1]] = (path.parent / w[2], float(w[3])); scores[w[1]] = []
        else:
            for who in w[0].split('+'):
                if who not in parts: sys.exit('%s line %d: who is %s?' % (path, k, who))
                b, s = w[1].split(':'); moves = {a: [float(v) for v in x.split('>')] for a, x in (q.split('=') for q in w[5:])}
                scores[who].append(((int(b) - 1) * 48 + float(s), float(w[2]), dr.note(w[3]), float(w[4]), moves))
    for who, v in scores.items():
        v.sort(key=lambda n: n[0])
        for a, b in zip(v, v[1:]):
            if a[0] + a[1] > b[0] + 1e-6: sys.exit('%s: %s still plays at step %g' % (path.name, who, b[0]))
    return bpm, bars, parts, scores


def tempo(bpm): dr.BPM = bpm; dr.BAR = 240 / bpm; dr.STEP = dr.BAR / 48


def stems(tool, path):                                               # {part: sound}, and what read() gives
    bpm, bars, parts, scores = read(path); tempo(bpm)
    return {who: dr.play(tool, patch, scores[who], bars) * 10 ** (db / 20) for who, (patch, db) in parts.items() if scores[who]}, (bpm, bars, parts, scores)


def powers(x, spans):                                                # of the stretches named in seconds: energy (K-weighted, dB) and power in each band
    cut = np.concatenate([x[int(a * dr.SR):int(b * dr.SR)] for a, b in spans]); m = cut.mean(1); f = np.fft.rfftfreq(len(m), 1 / dr.SR); X = np.abs(np.fft.rfft(m)) ** 2 / len(m) ** 2
    return ms.lufs(np.concatenate([cut] * (1 + int(0.5 * dr.SR / len(cut)))), dr.SR), [10 * np.log10(X[(f >= a) & (f < b)].sum() + 1e-20) for a, b in BANDS]


def look(tool, path):
    x, (bpm, bars, parts, scores) = stems(tool, path); growls = [w for w in x if w != 'sub']; at = {w: {(n[0], n[1]) for n in scores[w]} for w in growls}
    both = set.intersection(*at.values()); print('%s, %g bpm: %s' % (Path(path).stem, bpm, ', '.join('%s %d hits alone' % (w, len(at[w] - both)) for w in growls) + ', %d together' % len(both)))
    print('%-22s %6s  %s   %s' % ('', 'LUFS', ' '.join('%9s' % ('%d-%d' % b) for b in BANDS), '80-200 against 200-2000'))
    def row(name, s, hits):
        if not hits: return
        spans = [(a * dr.STEP, (a + l) * dr.STEP) for a, l in sorted(hits)]; e, p = powers(s, spans); body = powers(s, spans)[1]
        mid = 10 * np.log10(sum(10 ** (v / 10) for v in body[2:4]) + 10 ** (body[4] / 10) * 0.6); print('%-22s %6.1f  %s   %6.1f dB' % (name, e, ' '.join('%9.1f' % v for v in p), body[1] - mid))
    for w in growls: row(w + ' alone', x[w], at[w] - both)
    for w in growls: row(w + ' in the shared hits', x[w], both)
    row('the shared hits', sum(x[w] for w in growls), both); row('the whole phrase', sum(x[w] for w in growls), set.union(*at.values()))
    if 'sub' in x: row('with the sub', sum(x.values()), set.union(*at.values()))


def midi(bpm, scores):                                               # format 1, 480 ticks a quarter
    def num(v):
        out = [v & 127]
        while v > 127: v >>= 7; out.append(v & 127 | 128)
        return bytes(reversed(out))
    def chunk(ev, name):
        b, now = b'\0\xff\x03' + num(len(name)) + name.encode(), 0
        for t, e in sorted(ev, key=lambda q: (q[0], q[1][0] == 0x90)): b += num(t - now) + e; now = t
        b += b'\0\xff\x2f\0'; return b'MTrk' + len(b).to_bytes(4, 'big') + b
    tracks = [chunk([(0, b'\xff\x51\x03' + round(6e7 / bpm).to_bytes(3, 'big'))], 'tempo')]
    for who, v in scores.items(): tracks.append(chunk([q for s, l, n, vel, _ in v for q in ((round(s * 40), bytes([0x90, n, round(vel * 127)])), (round((s + l) * 40), bytes([0x80, n, 0])))], who))
    return b'MThd' + (6).to_bytes(4, 'big') + (1).to_bytes(2, 'big') + len(tracks).to_bytes(2, 'big') + (480).to_bytes(2, 'big') + b''.join(tracks)


def play(tool, out, path):
    x, (bpm, bars, parts, scores) = stems(tool, path); out = Path(out); out.mkdir(parents=True, exist_ok=True); name = Path(path).stem
    whole = sum(x.values()); g = 10 ** (-1 / 20) / max(np.abs(v).max() for v in [whole, *x.values()])
    for who, v in [('', whole), *x.items()]: ls.save(out / (name + ('-' + who if who else '') + '.wav'), v * g)
    with open(out / (name + '.mid'), 'xb') as f: f.write(midi(bpm, scores))
    print('%s: %s' % (name, ', '.join(['both', *x])))


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) < 3 or a[1] not in ('play', 'look'): sys.exit(__doc__)
    if a[1] == 'play':
        for p in a[3:]: play(a[0], a[2], p)
    else:
        for p in a[2:]: look(a[0], p)
