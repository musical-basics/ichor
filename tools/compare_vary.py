#!/usr/bin/env python3
"""Sounds with VARY off against on, for a blind comparison. numpy only.

  compare_vary.py ICHOR_RENDER OUT_FOLDER COMMIT

Each sound plays four bars that are looped three times, as a file A and a file B: the same sound and notes, once with VARY off (every pass draws the same random numbers) and once
with VARY on (new ones for every note). Which is which was drawn by lot and stands in KEY.txt only. All files are equally loud. Existing files are never overwritten.
"""
import random, re, subprocess, sys, tempfile
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent / 'growl')); sys.dont_write_bytecode = True
import measure as ms, listening_set as ls
SR, PASSES, CEIL, LUFS = 48000, 3, 10 ** (-1 / 20), -16.0
FACTORY = Path(__file__).parent.parent / 'Presets/Factory'

# sound: tempo, a chord for each bar, and the hits of a bar as (sixteenth, length in sixteenths, velocity)
SOUNDS = {
    'Synth/aurora-quay':        (128, [(54, 61, 66, 69, 73), (50, 57, 62, 66, 73), (57, 64, 69, 73, 76), (52, 59, 64, 68, 71)], [(0, 1.4, .9), (3, 1.4, .75), (6, 1.4, .85), (8, 1.4, .7), (11, 1.4, .85), (14, 1.4, .75)]),
    'Synth/magenta-boulevard':  (100, [(53, 57, 60, 64), (55, 59, 62, 67), (52, 55, 59, 62), (57, 60, 64, 67)], [(0, 9, .8), (10, 2, .65), (12, 3.6, .75)]),
    'Bass/cloudburst-stab':     (150, [(41, 48, 53), (44, 51, 56), (39, 46, 51), (46, 53, 58)], [(0, 2.6, .9), (3, 2.6, .8), (6, 4, .9), (12, 1.6, .75), (14, 1.6, .85)]),
    'Synth/sapphire-motorway':  (128, [(57, 60, 64, 71), (53, 57, 60, 69), (48, 60, 64, 67), (55, 59, 62, 69)], [(0, 9.6, .85), (10, 5.8, .8)]),
    'Pad/copper-sunrise':       (90,  [(48, 55, 60, 64), (45, 52, 57, 64), (41, 53, 57, 60), (43, 50, 59, 62)], [(0, 15.4, .8)]),
}


def render(tool, sound, vary, folder):
    bpm, chords, hits = SOUNDS[sound]; text = (FACTORY / (sound + '.ichor')).read_text(); assert 'global.vary' not in text
    patch = Path(folder) / 'x.ichor'; patch.write_text(text + '\nglobal.vary = %s\n' % ('On' if vary else 'Off')); step = 15 * SR / bpm
    seq = ','.join('%d@%.7f:%.7f:%.2f' % (n, (round((16 * b + s) * step) + .5) / SR, l * step / SR, v) for b, c in enumerate(chords) for s, l, v in hits for n in c)
    subprocess.run([tool, '--render', str(patch), folder + '/x.wav', '--seq', seq, '--bpm', str(bpm), '--loop', '16:%d' % PASSES, '--tail', '3'], check=True)
    x, sr = ms.read(folder + '/x.wav'); assert sr == SR
    n = round(PASSES * 64 * step + 2.5 * SR); x = np.pad(x, ((0, max(0, n - len(x))), (0, 0)))[:n].copy(); f = SR // 2; x[-f:] *= np.linspace(1, 0, f)[:, None] ** 2
    return x


def passes(x, bpm):                                                  # how far the third pass is from the second: third octaves in half-beat pieces, dB; mean and the largest 5 %
    n = round(960 / bpm * SR); step = round(30 / bpm * SR); f = np.fft.rfftfreq(step, 1 / SR); edge = 50 * 2 ** (np.arange(25) / 3)
    def table(y): return np.array([[(np.abs(np.fft.rfft(y[k:k + step].T * np.hanning(step))) ** 2)[:, (f >= a) & (f < b)].sum() + 1e-12 for a, b in zip(edge, edge[1:])] for k in range(0, n - step + 1, step)])
    a, b = table(x[n:2 * n]), table(x[2 * n:3 * n]); loud = a > a.max() * 1e-4; d = np.abs(10 * np.log10(b[loud] / a[loud])); return d.mean(), np.percentile(d, 95)


def main(tool, out, commit):
    out = Path(out); out.mkdir(parents=True, exist_ok=True); files, key, lot = {}, [], random.SystemRandom()
    with tempfile.TemporaryDirectory() as folder:
        for k, sound in enumerate(SOUNDS, 1):
            name = re.search(r'^name = (.+)$', (FACTORY / (sound + '.ichor')).read_text(), re.M)[1]; order = [False, True]; lot.shuffle(order)
            for letter, vary in zip('AB', order):
                x = render(tool, sound, vary, folder); files['%d-%s-%s.wav' % (k, sound.split('/')[1], letter)] = x
                print('%-20s VARY %-3s  third pass against second: mean %.1f dB, 95 %% below %.1f dB' % (name, 'on' if vary else 'off', *passes(x, SOUNDS[sound][0])))
            key.append('%d  %-18s A = VARY %s, B = VARY %s' % (k, name, *('on' if v else 'off' for v in order)))
    level = min([LUFS] + [ms.lufs(x, SR) + 20 * np.log10(CEIL / np.abs(x).max()) for x in files.values()])
    for f, x in files.items():
        y = x * 10 ** ((level - ms.lufs(x, SR)) / 20); ls.save(out / f, y); print('%-32s %6.1f LUFS  peak %5.1f dBFS  %.1f s' % (f, ms.lufs(y, SR), 20 * np.log10(np.abs(y).max()), len(y) / SR))
    names = '\n'.join('%d  %s' % (k, re.search(r'^name = (.+)$', (FACTORY / (s + '.ichor')).read_text(), re.M)[1]) for k, s in enumerate(SOUNDS, 1))
    with open(out / 'READ ME.txt', 'x') as f:
        f.write('Five Ichor sounds, each as A and B. Which one of the two do you like better, or do you hear no difference? Made with Ichor %s.\n\nFour bars go round three times. In one file every round repeats the last one, note for note; in the other every note comes out\na little different each time. Slow movements, such as a chorus, run on in both. All files are equally loud (%.1f LUFS).\nKEY.txt says which is which: please look afterwards.\n\n%s\n' % (commit, level, names))
    with open(out / 'KEY.txt', 'x') as f: f.write('\n'.join(key) + '\n')


if __name__ == '__main__':
    if len(sys.argv) != 4: sys.exit(__doc__)
    main(*sys.argv[1:])
