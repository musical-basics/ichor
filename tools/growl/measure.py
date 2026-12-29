#!/usr/bin/env python3
"""Measures what a riddim growl is made of. numpy only.

  measure.py a.wav b.wav ...            one row per file, and how far apart the files are
  measure.py --bpm 145 --json out.json a.wav ...

Everything except LUFS and the energy shares looks at the growl alone, above 130 Hz, while it is sounding.
Render growls WITHOUT drums. See docs/GROWLS.md for what the columns should read and which targets are guesses.
"""
import json, sys
import numpy as np


def read(path):
    b = open(path, 'rb').read(); p = 12; fmt = None
    while p < len(b):
        tag, size = b[p:p + 4], int.from_bytes(b[p + 4:p + 8], 'little')
        if tag == b'fmt ': fmt = np.frombuffer(b[p + 8:p + 24], '<u2'); sr = int.from_bytes(b[p + 12:p + 16], 'little'); ch, bits, kind = int(fmt[1]), int(fmt[7]), int(fmt[0])
        if tag == b'data': d = b[p + 8:p + 8 + size]; break
        p += 8 + size + (size & 1)
    if bits == 24:
        a = np.frombuffer(d[:len(d) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32); x = ((a[:, 0] | a[:, 1] << 8 | a[:, 2] << 16) << 8 >> 8) / 8388608.0
    elif bits == 32 and kind == 3: x = np.frombuffer(d, '<f4').astype(float)
    elif bits == 32: x = np.frombuffer(d, '<i4') / 2147483648.0
    else: x = np.frombuffer(d, '<i2') / 32768.0
    x = x[:len(x) // ch * ch].reshape(-1, ch)
    return (x if ch > 1 else np.repeat(x, 2, 1))[:, :2], sr


def bandpass(x, sr, lo, hi):
    f = np.fft.rfftfreq(len(x), 1 / sr); X = np.fft.rfft(x, axis=0)
    g = 1 / (1 + (lo / np.maximum(f, 1e-9)) ** 8) / (1 + (f / hi) ** 8)
    return np.fft.irfft(X * (g[:, None] if x.ndim > 1 else g), len(x), axis=0)


def lufs(x, sr):
    f = np.fft.rfftfreq(len(x), 1 / sr); w = 2j * np.pi * f
    # K-weighting from its analogue description: a shelf of +4 dB above 1.7 kHz and a high-pass at 38 Hz
    w0 = 2 * np.pi * 1681.97; Q = 0.7072; vh, vb = 10 ** (3.99984 / 20), (10 ** (3.99984 / 20)) ** 0.49967
    shelf = (vh * w * w + vb * w * w0 / Q + w0 * w0) / (w * w + w * w0 / Q + w0 * w0); w1 = 2 * np.pi * 38.135
    y = np.fft.irfft(np.fft.rfft(x, axis=0) * (shelf * w * w / (w * w + w * w1 / 0.5003 + w1 * w1))[:, None], len(x), axis=0)
    e = (y ** 2).sum(1); n, h = int(0.4 * sr), int(0.1 * sr); c = np.concatenate([[0], np.cumsum(e)])
    z = np.array([(c[i + n] - c[i]) / n for i in range(0, max(1, len(e) - n), h)]) + 1e-20; l = -0.691 + 10 * np.log10(z)
    z = z[l > -70]
    if not len(z): return -120.0
    return float(-0.691 + 10 * np.log10(z[-0.691 + 10 * np.log10(z) > -0.691 + 10 * np.log10(z.mean()) - 10].mean()))


def measure(path, bpm):
    x, sr = read(path); r = {'file': path.split('/')[-1].replace('.wav', ''), 'lufs': lufs(x, sr)}
    peak = np.abs(x).max(); r['peak'] = 20 * np.log10(peak + 1e-9)
    P = (np.abs(np.fft.rfft(x, axis=0)) ** 2).sum(1); f = np.fft.rfftfreq(len(x), 1 / sr); tot = P[f > 20].sum()
    for name, a, b in (('sub%', 20, 100), ('low%', 100, 300), ('mid%', 300, 2000), ('pres%', 2000, 5000), ('air%', 5000, 20000)): r[name] = 100 * P[(f >= a) & (f < b)].sum() / tot
    # the growl alone
    g = bandpass(x, sr, 130, 18000); m, s = g.mean(1), (g[:, 0] - g[:, 1]) / 2
    r['side%'] = 100 * (s ** 2).sum() / ((m ** 2).sum() + (s ** 2).sum() + 1e-20)
    n, hop = 1024 * round(sr / 48000), round(sr * 0.005); win = np.hanning(n); idx = np.arange(0, len(m) - n, hop)
    S = np.abs(np.fft.rfft(np.stack([m[i:i + n] * win for i in idx]), axis=1)) ** 2; fr = np.fft.rfftfreq(n, 1 / sr)
    c = 200 * 2 ** (np.arange(0, 6.51, 1 / 6)); W = np.exp(-0.5 * (np.log2(np.maximum(fr, 1)[None] / c[:, None]) / 0.09) ** 2)      # sixth-octaves from 200 Hz to 18 kHz
    B = 10 * np.log10(S @ (W / (W.sum(1, keepdims=True) + 1e-12)).T + 1e-12); level = 10 * np.log10(S.sum(1) + 1e-12); on = level > np.percentile(level, 95) - 24
    r['on%'] = 100 * on.mean()
    cf = []
    for i in idx[on][::4]: w = m[i:i + n]; cf.append(20 * np.log10(np.abs(w).max() / (np.sqrt((w ** 2).mean()) + 1e-9)))
    r['crest'] = float(np.median(cf))
    # Movement. The strongest resonance between 250 Hz and 5 kHz, on the spectrum tilted up 3 dB an octave, as the ear hears a voice.
    T = B + 3 * np.log2(c / 1000); band = (c > 250) & (c < 5000); lift = 10 ** (T[:, band] / 10); lift = lift ** 2 / (lift ** 2).sum(1, keepdims=True); form = (lift * np.log2(c[band])).sum(1)
    k = np.convolve(form, np.ones(3) / 3, 'same'); r['reach'] = float(np.percentile(k[on], 95) - np.percentile(k[on], 5))                      # octaves
    d = 20; v = np.abs(k[d:] - k[:-d])[on[d:] & on[:-d]]; r['speed'] = float(np.percentile(v, 90)) if len(v) else 0                                                                 # octaves in 100 ms
    C = B - B.mean(1, keepdims=True); d = 4; fl = np.abs(C[d:] - C[:-d]).mean(1)[on[d:] & on[:-d]]; r['flux'] = float(np.mean(fl)) if len(fl) else 0                                 # dB in 20 ms
    # How many different spectral shapes: energy of the movement outside its strongest direction
    A = C[on] - C[on].mean(0); sv = np.linalg.svd(A, compute_uv=False) ** 2; q = sv / (sv.sum() + 1e-12); r['shapes'] = float(np.exp(-(q * np.log(q + 1e-12)).sum()))
    # Holes: sixth-octave bands at least 10 dB below both neighbourhoods, 300 Hz to 8 kHz
    h = []
    for t in T[on][::3]:
        for i in range(4, len(c) - 5):
            if 300 < c[i] < 8000 and t[i] == t[i - 2:i + 3].min() and t[max(0, i - 6):i].max() - t[i] > 10 and t[i + 1:i + 7].max() - t[i] > 10: h.append(1)
    r['holes'] = len(h) / max(1, len(T[on][::3]))
    # Rhythm: the strongest rate at which the shape moves
    y = k - np.convolve(np.pad(k, 100, 'edge'), np.ones(201) / 201, 'valid')[:len(k)]; y = np.where(on, y, 0); M = np.abs(np.fft.rfft(y * np.hanning(len(y)), 1 << 15)); mf = np.fft.rfftfreq(1 << 15, 0.005); z = (mf > 1.5) & (mf < 40)
    rate = mf[z][M[z].argmax()]; names = {'1/4': 1, '1/4T': 1.5, '1/8': 2, '1/8.': 4 / 3, '1/8T': 3, '1/16': 4, '1/16T': 6, '1/32': 8, '1/32T': 12}; beat = rate * 60 / bpm
    r['rate'] = min(names, key=lambda a: abs(np.log2(beat / names[a]))) + ' %.1fHz' % rate
    r['_print'] = np.concatenate([np.percentile(C[on], p, axis=0) for p in (10, 50, 90)]).tolist()
    return r


if __name__ == '__main__':
    a = sys.argv[1:]; bpm = 145.0; out = None
    while a and a[0].startswith('--'):
        if a[0] == '--bpm': bpm = float(a[1])
        elif a[0] == '--json': out = a[1]
        a = a[2:]
    rows = [measure(p, bpm) for p in a]; cols = [k for k in rows[0] if k not in ('file', '_print')]
    w = max(len(r['file']) for r in rows); print(' ' * w, *('%7s' % k for k in cols))
    for r in rows: print(r['file'].ljust(w), *('%7s' % (r[k] if isinstance(r[k], str) else '%.1f' % r[k]) for k in cols))
    if len(rows) > 1:
        print('\ndistance (dB rms between dark, middle and bright spectra)'); V = np.array([r['_print'] for r in rows]); D = np.sqrt(((V[:, None] - V[None]) ** 2).mean(2))
        for r, d in zip(rows, D): print(r['file'].ljust(w), *('%5.1f' % q for q in d))
    if out: json.dump(rows, open(out, 'w'), indent=1)
