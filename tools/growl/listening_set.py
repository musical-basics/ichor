#!/usr/bin/env python3
"""Renders a numbered listening set of growls. numpy only.

  listening_set.py ICHOR_RENDER OUT_FOLDER [--intro "a sentence for the top of the list"] patch1.ichor patch2.ichor ...

Every patch plays the same phrase, once alone (01-name.wav) and once over a plain drum beat (01-name-with-beat.wav), all files equally loud.
The name is the patch's `name`; the line on what to listen for is the comment right after it, "# listen: ...". The list goes to OUT_FOLDER/READ ME.txt.
Existing files are never overwritten. The phrase and the drums are made here, from nothing but numpy.
"""
import re, subprocess, sys, tempfile
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import measure as ms

SR, BPM, LUFS, CEIL = 48000, 145.0, -13.0, 10 ** (-1 / 20)
BAR = 240 / BPM; STEP = BAR / 12                                     # twelve eighth-triplets a bar
# note, step, length in steps. Two short answers, one long word, a roll of six, an ending. Space is left before every snare (step 6).
PHRASE = [[(29, 0, 2.6), (29, 3, 0.8), (29, 4, 1.4), (30, 6, 2.6), (29, 9, 2.6)],
          [(29, 0, 2.6), (29, 3, 0.8), (29, 4, 1.4), (32, 6, 1.7), (30, 8, 1.7), (29, 10, 1.4)],
          [(29, 0, 5.4), (29, 6, 0.8), (29, 7, 0.8), (30, 8, 0.8), (29, 9, 0.8), (29, 10, 0.8), (32, 11, 0.7)],
          [(29, 0, 2.6), (29, 3, 0.8), (29, 4, 1.4), (30, 6, 1.4), (29, 8, 3.4)]]
END = (29, 48, 5.0)
KICKS, SNARES = [0, 12, 24, 33, 36, 48], [6, 18, 30, 42]             # half-time: one and three
LENGTH = 4 * BAR + 5 * STEP + 0.9


def notes(): return [(n, b * 12 + s, l) for b, bar in enumerate(PHRASE) for n, s, l in bar] + [END]


def render(tool, patch):
    with tempfile.TemporaryDirectory() as d:
        w = d + '/a.wav'; seq = ','.join('%d@%.4f:%.4f' % (n, s * STEP, l * STEP) for n, s, l in notes())
        subprocess.run([tool, '--render', str(patch), w, '--seq', seq, '--bpm', str(BPM), '--tail', '1.5'], check=True, stdout=subprocess.DEVNULL)
        x, sr = ms.read(w); assert sr == SR
    n = int(LENGTH * SR); x = np.pad(x, ((0, max(0, n - len(x))), (0, 0)))[:n].copy(); f = int(0.05 * SR); x[-f:] *= np.linspace(1, 0, f)[:, None]
    return x


def kit(rng):                                                        # kick, snare, hat
    t = np.arange(int(1.2 * SR)) / SR; noise = lambda lo, hi: ms.bandpass(rng.standard_normal(len(t)), SR, lo, hi)
    kick = np.tanh(2.2 * np.sin(2 * np.pi * np.cumsum(46 + 190 * np.exp(-t / 0.018)) / SR) * np.exp(-t / 0.13)) + 0.5 * noise(2500, 9000) * np.exp(-t / 0.004)
    body = np.sin(2 * np.pi * np.cumsum(185 + 120 * np.exp(-t / 0.012)) / SR) * np.exp(-t / 0.045); snap = noise(1200, 12000) * np.exp(-t / 0.045)
    snare = np.tanh(1.6 * (body + 0.8 * snap / np.abs(snap).max() * 1.6)); hat = noise(7000, 17000) * np.exp(-t / 0.018); return kick, snare, hat / np.abs(hat).max()


def drums():
    n = int(LENGTH * SR); y = np.zeros((n, 2)); kick, snare, hat = kit(np.random.default_rng(7))

    def put(s, d, gain, pan=0.0):
        i = int(s * STEP * SR); d = (d * np.minimum(1, (len(d) - np.arange(len(d))) / 2400))[:max(0, n - i)]; y[i:i + len(d)] += d[:, None] * gain * np.array([1 - max(0, pan), 1 + min(0, pan)])
    for s in KICKS: put(s, kick, 0.95)
    for s in SNARES: put(s, snare, 0.72)                              # short, or it covers the word that starts with it
    for s in range(0, 48, 3): put(s, hat, 0.20 if s % 6 else 0.12, 0.25)
    return y


def duck():                                                          # the bass makes room for kick and snare, as in any mix of this kind
    t = np.arange(int(LENGTH * SR)) / SR; g = np.ones(len(t))
    for steps, depth, hold in ((KICKS, 0.8, 0.035), (SNARES, 0.3, 0.01)):
        for s in steps: d = t - s * STEP; g = np.minimum(g, np.where(d < -0.004, 1, np.where(d < hold, 1 - depth, 1 - depth * np.exp(-np.maximum(d - hold, 0) / 0.035))))
    k = np.hanning(385); return np.convolve(np.pad(g, 192, 'edge'), k / k.sum(), 'valid')[:, None]


def save(path, x):
    v = np.round(np.clip(x, -1, 1) * 8388607).astype(np.int32); b = np.stack([v & 255, (v >> 8) & 255, (v >> 16) & 255], -1).astype(np.uint8).tobytes(); i = lambda k, n: int(k).to_bytes(n, 'little')
    with open(path, 'xb') as f: f.write(b'RIFF' + i(36 + len(b), 4) + b'WAVEfmt ' + i(16, 4) + i(1, 2) + i(2, 2) + i(SR, 4) + i(SR * 6, 4) + i(6, 2) + i(24, 2) + b'data' + i(len(b), 4) + b)


def main(tool, out, patches, intro=''):
    out = Path(out); out.mkdir(parents=True, exist_ok=True); files, lines, dr, dk = [], [], drums(), duck(); dr *= 10 ** ((-15.5 - ms.lufs(dr, SR)) / 20)
    for k, p in enumerate(patches, 1):
        text = Path(p).read_text(); name = re.search(r'^name = (.+)$', text, re.M)[1]; listen = re.search(r'^# listen: (.+)$', text, re.M); base = '%02d-%s' % (k, re.sub(r'\W+', '-', name.lower()).strip('-'))
        x = render(tool, p); x *= 10 ** ((-14.5 - ms.lufs(x, SR)) / 20); files += [(base + '.wav', x), (base + '-with-beat.wav', x * dk + dr)]
        lines.append('%02d  %s\n    %s' % (k, name, listen[1] if listen else ''))
    level = min([LUFS] + [ms.lufs(x, SR) + 20 * np.log10(CEIL / np.abs(x).max()) for _, x in files])               # as loud as the peakiest file allows, the same for all
    for f, x in files:
        y = x * 10 ** ((level - ms.lufs(x, SR)) / 20); save(out / f, y); print('%-34s %6.1f LUFS  peak %5.1f dBFS' % (f, ms.lufs(y, SR), 20 * np.log10(np.abs(y).max())))
    with open(out / 'READ ME.txt', 'x') as f:
        f.write((intro + '\n\n' if intro else '') + 'Every growl plays the same phrase, %g bpm, once alone and once over a plain beat. All files are equally loud (%.1f LUFS).\nPlease use headphones or speakers with bass, not the laptop.\n\n%s\n' % (BPM, level, '\n'.join(lines)))


if __name__ == '__main__':
    a = sys.argv[1:]; intro = ''
    if '--intro' in a: k = a.index('--intro'); intro = a[k + 1]; del a[k:k + 2]
    if len(a) < 3: sys.exit(__doc__)
    main(a[0], a[1], a[2:], intro)
