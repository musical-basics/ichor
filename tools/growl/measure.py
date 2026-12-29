#!/usr/bin/env python3
"""Measures what a riddim growl is made of. numpy only.

  measure.py a.wav b.wav ...            one row per file, and how far apart the files are
  measure.py --bpm 145 --low 43.65 --json out.json a.wav ...

--low is the lowest note in Hz (F1 if not given): every window is two of its cycles long, otherwise the wave itself counts as movement.
Everything except LUFS and the energy shares looks at the growl alone, above 100 Hz, while it is sounding. Render growls WITHOUT drums and, for
density, WITHOUT the sub (sub.level = 0): taking a sub out of a finished mix bends the waveform and makes it look less dense than it is.
It hears neither the order of events (a growl played backwards reads the same) nor phase. `measure.py --selftest` checks it on known sounds.
See docs/GROWLS.md for what the columns should read and which targets are guesses.
"""
import json, sys
import numpy as np


def read(path):
    b = open(path, 'rb').read(); p = 12; fmt = None
    while p < len(b):
        tag, size = b[p:p + 4], int.from_bytes(b[p + 4:p + 8], 'little')
        if tag == b'fmt ': fmt = np.frombuffer(b[p + 8:p + 24], '<u2'); sr = int.from_bytes(b[p + 12:p + 16], 'little'); ch, bits, kind = int(fmt[1]), int(fmt[7]), int(fmt[0]); kind = int.from_bytes(b[p + 32:p + 34], 'little') if kind == 0xfffe else kind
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


def measure(path, bpm, low=43.65):
    x, sr = read(path); r = analyse(x, sr, bpm, low); r['file'] = path.split('/')[-1].replace('.wav', ''); return r


CENTRES = 200 * 2 ** (np.arange(0, 6.51, 1 / 6))                     # sixth-octaves from 200 Hz to 18 kHz


def bands(m, sr, low=43.65):
    """Levels in sixth-octaves every 5 ms, dB; which of these moments sound; and when they are, s (the middle of the window)."""
    n, hop = round(2 * sr / low), round(sr * 0.005); idx = np.arange(0, len(m) - n, hop); size = 1 << (int(np.ceil(np.log2(n))))
    S = np.abs(np.fft.rfft(np.stack([m[i:i + n] for i in idx]) * np.hanning(n), size, axis=1)) ** 2; fr = np.fft.rfftfreq(size, 1 / sr)
    W = np.exp(-0.5 * (np.log2(np.maximum(fr, 1)[None] / CENTRES[:, None]) / 0.12) ** 2)
    level = 10 * np.log10(S.sum(1) + 1e-12); return 10 * np.log10(S @ (W / (W.sum(1, keepdims=True) + 1e-12)).T + 1e-12), level > np.percentile(level, 95) - 20, (idx + n / 2) / sr


def chest(x, sr, low):
    """60 to 200 Hz: its share of the energy in %, how much its level comes and goes while there is sound (dB), and how much of it is one single tone (%)."""
    f = np.fft.rfftfreq(len(x), 1 / sr); P = (np.abs(np.fft.rfft(x, axis=0)) ** 2).sum(1); share = 100 * P[(f >= 60) & (f < 200)].sum() / (P[f > 20].sum() + 1e-20)
    y = bandpass(x, sr, max(60, 1.5 * low), 200).mean(1); n, hop = round(2 * sr / low), round(sr * 0.01); idx = np.arange(0, len(y) - n, hop); w = np.stack([y[i:i + n] for i in idx]) * np.hanning(n)
    whole = np.array([(x[i:i + n] ** 2).sum() for i in idx]); on = whole > np.percentile(whole, 95) * 0.03; e = 10 * np.log10((w ** 2).sum(1) + 1e-12)[on]
    S = (np.abs(np.fft.rfft(w[on], 1 << 15, axis=1)) ** 2).sum(0); fr = np.fft.rfftfreq(1 << 15, 1 / sr); k = S.argmax(); return share, float(np.percentile(e, 90) - np.percentile(e, 10)), 100 * S[np.abs(fr - fr[k]) < 0.5 * low].sum() / (S.sum() + 1e-20)


def analyse(x, sr, bpm, low=43.65):
    r = {'lufs': lufs(x, sr)}
    peak = np.abs(x).max(); r['peak'] = 20 * np.log10(peak + 1e-9)
    P = (np.abs(np.fft.rfft(x, axis=0)) ** 2).sum(1); f = np.fft.rfftfreq(len(x), 1 / sr); tot = P[f > 20].sum() + 1e-20
    for name, a, b in (('sub%', 20, 100), ('low%', 100, 300), ('mid%', 300, 2000), ('pres%', 2000, 5000), ('air%', 5000, 20000)): r[name] = 100 * P[(f >= a) & (f < b)].sum() / tot
    r['body'] = lufs(bandpass(x, sr, 100, 300), sr) - r['lufs']                               # loudness of 100 to 300 Hz against the whole, LU
    r['chest%'], r['heave'], r['one%'] = chest(x, sr, low)
    # The growl alone. A file without a sub is taken as it is: a filter would bend its flat tops.
    g = x if r['sub%'] < 8 else bandpass(x, sr, 100, 18000); r['dens'] = lufs(g / (np.abs(g).max() + 1e-9) * 10 ** (-1 / 20), sr)      # its loudness when its peak sits at -1 dBFS
    g = bandpass(x, sr, 100, 18000); m, s = g.mean(1), (g[:, 0] - g[:, 1]) / 2
    r['side%'] = 100 * (s ** 2).sum() / ((m ** 2).sum() + (s ** 2).sum() + 1e-20)
    hop = round(sr * 0.005); B, on, _ = bands(m, sr, low); c = CENTRES
    T = B + 3 * np.log2(c / 1000); band = (c >= 250) & (c < 5100)                # tilted up 3 dB an octave, as the ear hears a voice
    r['on%'] = 100 * on.mean()
    r['mouth'] = float(np.mean(T[on][:, band].max(1) - np.median(T[on][:, band], 1)))            # how far the strongest colour stands out of the rest, dB
    # Movement. The strongest resonance between 250 Hz and 5 kHz.
    lift = 10 ** (T[:, band] / 10); lift = lift ** 2 / ((lift ** 2).sum(1, keepdims=True) + 1e-30); k = (lift * np.log2(c[band])).sum(1)
    r['reach'] = float(np.percentile(k[on], 95) - np.percentile(k[on], 5))                      # octaves
    w = np.lib.stride_tricks.sliding_window_view(k, 21); v = (w.max(1) - w.min(1))[np.lib.stride_tricks.sliding_window_view(on, 21).all(1)]; r['speed'] = float(np.median(v)) if len(v) else 0.0      # octaves within 100 ms
    C = T[:, band] - T[:, band].mean(1, keepdims=True); d = 4; fl = np.abs(C[d:] - C[:-d]).mean(1)[on[d:] & on[:-d]]; r['flux'] = float(np.mean(fl)) if len(fl) else 0.0             # dB in 20 ms
    r['swing'] = float(np.mean(np.percentile(C[on], 95, axis=0) - np.percentile(C[on], 5, axis=0)))                                                                             # how much each colour comes and goes, dB
    # Holes: sixth-octave bands at least 10 dB below both neighbourhoods, 300 Hz to 8 kHz
    h = 0; look = T[on][::3]
    for t in look:
        for i in range(4, len(c) - 5):
            if 300 < c[i] < 8000 and t[i] == t[i - 2:i + 3].min() and t[max(0, i - 6):i].max() - t[i] > 10 and t[i + 1:i + 7].max() - t[i] > 10: h += 1
    r['holes'] = h / max(1, len(look))
    # Spits: the loudest 10 ms above 5 kHz against what the highs reach otherwise (95 % of the time), dB, and when, s
    e = np.concatenate([[0], np.cumsum((bandpass(x, sr, 5000, 18000) ** 2).sum(1))]); w = round(0.01 * sr); i = np.arange(0, len(x) - w, w // 4); e = 10 * np.log10((e[i + w] - e[i]) / w + 1e-12)
    r['spit'] = float(e.max() - np.percentile(e, 95)); r['at'] = '%.2f' % (i[e.argmax()] / sr)
    # Rhythm: the strongest rate of the strongest change of colour, if anything changes at all
    A = np.where(on[:, None], C - C[on].mean(0), 0); y = A @ np.linalg.svd(A[on], full_matrices=False)[2][0]
    M = np.abs(np.fft.rfft(y * np.hanning(len(y)), 1 << 15)); mf = np.fft.rfftfreq(1 << 15, hop / sr); z = (mf > 1.5) & (mf < 25); rate = mf[z][M[z].argmax()]
    names = {'1/4': 1, '1/4T': 1.5, '1/8': 2, '1/8.': 4 / 3, '1/8T': 3, '1/16': 4, '1/16T': 6, '1/32': 8}; beat = rate * 60 / bpm
    r['rate'] = '-' if r['swing'] < 6 else min(names, key=lambda a: abs(np.log2(beat / names[a]))) + ' %.1fHz' % rate
    F = B - B.mean(1, keepdims=True); r['_print'] = np.concatenate([np.percentile(F[on], p, axis=0) for p in (10, 50, 90)]).tolist()
    return r


def table(rows):
    cols = [k for k in rows[0] if k not in ('file', '_print')]; w = max(len(r['file']) for r in rows); print(' ' * w, *('%7s' % k for k in cols))
    for r in rows: print(r['file'].ljust(w), *('%7s' % (r[k] if isinstance(r[k], str) else '%.1f' % r[k]) for k in cols))


def selftest():
    """Sounds whose answer is known. The old version of this tool failed the first four."""
    sr, bpm, f0 = 48000, 145.0, 43.65; t = np.arange(4 * sr) / sr; rng = np.random.default_rng(1); saw = 2 * ((t * f0) % 1) - 1; rows, bad = [], []

    def swept(hz, depth=1.0):           # a saw through a resonance that travels up and down `depth` octaves around 900 Hz, made of partials
        y = np.zeros_like(t); fc = 900 * 2 ** (depth / 2 * np.sin(2 * np.pi * hz * t))
        for h in range(3, 200): y += np.sin(2 * np.pi * h * f0 * t + h * h) / h * (0.05 + np.exp(-0.5 * (np.log2(h * f0 / fc) / 0.2) ** 2))
        return y

    def add(name, y, ok):
        r = analyse(np.repeat(y[:, None], 2, 1) / np.abs(y).max() * 0.9, sr, bpm, f0); r['file'] = name; rows.append(r)
        if not ok(r): bad.append(name)
    add('square, steady', np.sign(saw), lambda r: r['flux'] < 0.5 and r['swing'] < 2 and r['rate'] == '-')
    add('saw, steady', saw, lambda r: r['flux'] < 0.5 and r['swing'] < 2 and r['rate'] == '-' and r['heave'] < 3)
    add('saw, level 1/8', saw * (0.55 + 0.45 * np.sin(2 * np.pi * bpm / 30 * t)), lambda r: r['heave'] > 9 and r['flux'] < 1.5 and r['swing'] < 5 and r['rate'] == '-')
    add('square 300 Hz', np.sign(np.sin(2 * np.pi * 300 * t)), lambda r: r['dens'] > 0)
    add('white noise', rng.standard_normal(len(t)), lambda r: r['dens'] < -6 and r['mouth'] < 12)
    burst = saw * 0.5; k = 2 * sr; burst[k:k + 480] += 0.3 * rng.standard_normal(480)
    add('saw, spit at 2 s', burst, lambda r: r['spit'] > 6 and abs(float(r['at']) - 2) < 0.02)
    for name, mult in (('1/4', 1), ('1/8', 2), ('1/8T', 3), ('1/16', 4), ('1/16T', 6), ('1/32', 8)): add('mouth ' + name, swept(bpm / 60 * mult, 2.0), lambda r, name=name: r['rate'].split()[0] == name and r['mouth'] > 10)
    table(rows); print('all as expected' if not bad else 'WRONG: ' + ', '.join(bad)); return 1 if bad else 0


if __name__ == '__main__':
    a = sys.argv[1:]; bpm = 145.0; low = 43.65; out = None
    if a == ['--selftest']: sys.exit(selftest())
    while a and a[0].startswith('--'):
        if a[0] == '--bpm': bpm = float(a[1])
        elif a[0] == '--low': low = float(a[1])
        elif a[0] == '--json': out = a[1]
        a = a[2:]
    rows = [measure(p, bpm, low) for p in a]; table(rows); w = max(len(r['file']) for r in rows)
    if len(rows) > 1:
        print('\ndistance (dB rms between dark, middle and bright spectra)'); V = np.array([r['_print'] for r in rows]); D = np.sqrt(((V[:, None] - V[None]) ** 2).mean(2))
        for r, d in zip(rows, D): print(r['file'].ljust(w), *('%5.1f' % q for q in d))
    if out: json.dump(rows, open(out, 'w'), indent=1)
