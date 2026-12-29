"""What a growl is made of, as figures and in Ichor's terms. numpy only. Used by target.py; measure.py stays the quick look at whole phrases.

  describe(x, sr)    one held note -> the figures ('facts'), the paths over time and the picture that the distance is made of
  distance(a, b)     how far apart two descriptions are; 1 is as far as two different growls of our own are from each other (median)

It hears neither whether a growl is good nor the phase of the wave. All limits below were chosen by us and checked with sounds whose answer is known (target.py selftest).
"""
import sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import measure as ms

SR, HOP = 48000, 480                                                 # everything is looked at every 10 ms
CENTRES = 40 * 2 ** (np.arange(0, 35) / 4)                           # quarter octaves, 40 Hz to 14.5 kHz
REGIONS = ((40, 100), (100, 300), (300, 1200), (1200, 4500), (4500, 16000))          # sub, body, low mouth, high mouth, air
RATES = 1.5 * 2 ** (np.arange(0, 14) / 3)                            # 1.5 to 30 Hz, a third of an octave each
SMOOTH = sorted(2 ** i * 3 ** j * 5 ** k for i in range(13) for j in range(8) for k in range(5) if 2 ** i * 3 ** j * 5 ** k < 12000)
COLOUR = (CENTRES >= 250) & (CENTRES < 6000)


def ready(x, sr):
    """48 kHz stereo from the first sound to the last, at -14 LUFS."""
    x = np.asarray(x, float); x = np.repeat(x[:, None], 2, 1) if x.ndim == 1 else x[:, :2]
    if sr != SR:
        n = round(len(x) * SR / sr); X = np.fft.rfft(x, axis=0); Y = np.zeros((n // 2 + 1, 2), complex); k = min(len(X), len(Y)); Y[:k] = X[:k]; x = np.fft.irfft(Y, n, axis=0) * n / len(x)
    x = np.pad(x, ((240, 0), (0, 0))); e = np.sqrt(np.convolve((x ** 2).sum(1), np.ones(240) / 240, 'same')); on = np.flatnonzero(e > e.max() * 10 ** (-42 / 20)); a, b = max(0, on[0] - 96), min(len(x), on[-1] + 480)
    x = x[a:b]; k = min(q for q in SMOOTH if q >= max(50, len(x) / HOP)); x = np.pad(x, ((0, k * HOP - len(x)), (0, 0)))                    # a length that a quick FFT likes
    return x * 10 ** ((-14 - ms.lufs(x, SR)) / 20), (b - a) / SR


def pitch(m):
    """Hz every 10 ms, 0 where nothing repeats. Four window lengths, each looks for notes of which it holds two to four cycles (a fast fall is only visible in a short one); then the smoothest way through all that was found."""
    found = [[] for _ in range(0, len(m), HOP)]
    for size in (0.0085, 0.017, 0.034, 0.068):
        lo, hi = 2 / size, 4.2 / size; d = max(1, int(SR / (hi * 14))); y = ms.bandpass(m, SR, 22, hi * 1.6)[::d]; sr = SR / d; n = int(size * sr); T = int(sr / lo) + 2; y = np.concatenate([np.zeros(n), y, np.zeros(n + T)]); k = 1 << int(np.ceil(np.log2(2 * n + T)))
        at = np.arange(0, len(m), HOP) // d + n - (n + T // 2) // 2; w = np.lib.stride_tricks.sliding_window_view(y, n + T)[np.clip(at, 0, len(y) - n - T)]; W = np.fft.rfft(w, k, axis=1); r = np.fft.irfft(np.conj(np.fft.rfft(w[:, :n], k, axis=1)) * W, k, axis=1)[:, :T]
        c = np.concatenate([np.zeros((len(w), 1)), np.cumsum(w ** 2, 1)], 1); e = c[:, np.arange(T) + n] - c[:, :T]; z = 2 * r / (e[:, :1] + e + 1e-9); a = int(sr / hi)
        for f in range(len(w)):
            if e[f, 0] / n < 1e-7: continue
            v = z[f]; q = np.flatnonzero((v[a:-1] > v[a - 1:-2]) & (v[a:-1] >= v[a + 1:]) & (v[a:-1] > 0.5)) + a
            for i in q[np.argsort(-v[q])[:3]]: s = 0.5 * (v[i - 1] - v[i + 1]) / (v[i - 1] - 2 * v[i] + v[i + 1] - 1e-12); found[f].append((12 * np.log2(sr / (i + s) / 440), v[i]))
    cost, back = [], []                                              # every step: (semitone, cost so far); a wrong reading costs more than a jump, a lower octave a little more than the note
    for f, c in enumerate(found):
        here = [(s, 2 * (1 - v) - 0.004 * s) for s, v in c] + [(None, 1.3)]
        if not cost: cost.append([(s, x) for s, x in here]); back.append([0] * len(here)); continue
        row, b = [], []
        for s, x in here:
            q = [y + (0.15 if s is None or o is None else min(1.5, 0.05 * max(0, abs(s - o) - 0.3))) for o, y in cost[-1]]; i = int(np.argmin(q)); row.append((s, x + q[i])); b.append(i)
        cost.append(row); back.append(b)
    i = int(np.argmin([y for _, y in cost[-1]])); out = []
    for row, b in zip(reversed(cost), reversed(back)): s = row[i][0]; out.append(0.0 if s is None else 440 * 2 ** (s / 12)); i = b[i]
    return np.array(out[::-1])


def picture(m, f0):
    """Level of every quarter octave every 10 ms, dB. The window is two cycles long, so that the wave itself is no movement."""
    n = round(2 * SR / min(max(f0, 32), 70)); y = np.concatenate([np.zeros(n // 2), m, np.zeros(n)]); size = 1 << int(np.ceil(np.log2(n)))
    S = np.abs(np.fft.rfft(np.lib.stride_tricks.sliding_window_view(y, n)[:len(m):HOP] * np.hanning(n), size, axis=1)) ** 2 / n; f = np.fft.rfftfreq(size, 1 / SR)
    W = np.exp(-0.5 * (np.log2(np.maximum(f, 1)[None] / CENTRES[:, None]) / 0.14) ** 2); return 10 * np.log10(S @ W.T + 1e-9)          # the sum over a band: equal for equal energy per octave


def holes(low):                                                      # % of the time in stretches of at least 4 ms (steps of 2 ms); the 6 ms window makes each 5 ms shorter than it is
    e = np.flatnonzero(np.diff(np.concatenate([[0], low.astype(int), [0]]))); n = e[1::2] - e[::2]; return float(100 * min(1, (n[n >= 2] + 2.5).sum() / max(1, len(low))))


def note_of(track):
    """The pitch a sound stays on: the fullest half semitone of its last two thirds, not the middle of a fall."""
    late = track[len(track) // 3:]; late = late[late > 0]; late = late if len(late) else track[track > 0]
    if not len(late): return 43.65
    s = 12 * np.log2(late / 440); h = np.array([(np.abs(s - v) < 0.5).sum() for v in s]); return float(440 * 2 ** (np.median(s[np.abs(s - s[h.argmax()]) < 0.5]) / 12))


def fall(track, f0):
    """Semitones above the note at the start, as long as the pitch comes down from there without a jump. A jump is a wrong reading or another note, no fall."""
    s = np.where(track > 0, 12 * np.log2(np.maximum(track, 1) / f0), np.nan); near = np.flatnonzero(np.abs(s) < 1)
    if not len(near) or near[0] < 3: return 0.0
    k = near[0]; last, high, missed = 0.0, 0.0, 0
    for i in range(k - 1, -1, -1):                                   # backwards from where it lands
        if np.isnan(s[i]) or not -1.5 < s[i] - last < 7 + 4 * missed: missed += 1; continue
        if missed > 7: break
        last, missed = s[i], 0; high = max(high, last)
    return float(high)


CHANCE = (0.52,0.44,0.38,0.33,0.30,0.26,0.23,0.20,0.17,0.15,0.13)                                                         # what q reads for white noise, by half octave: see below


def repeats(m, f0, on, raw=False):
    """What does not come back with the next cycle, in half octaves from 300 Hz up, energy-weighted, %: noise, and inharmonic (what comes back at another distance: partials beside the note).
    Every half octave is brought to an even level first, otherwise a moving colour would count as noise."""
    T = round(SR / f0); n = 3 * T; k = 1 << int(np.ceil(np.log2(3 * n))); starts = np.arange(0, len(m) - 2 * n - T, n // 2); noise = inh = weight = 0.0; seen = []; box = np.ones(T) / T
    for j, c in enumerate(360 * 2 ** (np.arange(0, 11) / 2)):
        b = ms.bandpass(m, SR, c / 2 ** 0.25, c * 2 ** 0.25); p = np.cumsum(np.concatenate([np.zeros(T // 2 + 1), b ** 2, np.zeros(T - T // 2)])); p = (p[T:] - p[:-T])[:len(b)] / T; b = b / np.sqrt(p + 1e-4 * p.max() + 1e-12); near = max(1, min(round(0.004 * T), int(0.25 * SR / c)))
        for s in starts:
            if not on[min(len(on) - 1, (s + n // 2) // HOP)]: continue
            w = b[s:s + n]; e = (w ** 2).sum(); u = w.reshape(3, T); eu = (u ** 2).sum(1); r = [((u * x).sum(1) / np.sqrt(eu * (x ** 2).sum(1) + 1e-9) * eu).sum() / (e + 1e-9) for x in (b[s + T + i:s + T + i + n].reshape(3, T) for i in range(-near, near + 1))]; i = int(np.argmax(r)); rest = 1 - max(0, r[i]); g = p[s:s + n].sum()
            d = b[s:s + 2 * n - T] - b[s + T + i - near:s + 2 * n + i - near]; v = d[:n]; h = np.fft.irfft(np.conj(np.fft.rfft(v, k)) * np.fft.rfft(d, k), k)[:n - T]; q = np.concatenate([[0], np.cumsum(d ** 2)]); q = q[np.arange(n - T) + n] - q[:n - T]; h = h / np.sqrt((v ** 2).sum() * q + 1e-9)
            h[:int(0.4 * T)] = 0; h[int(0.95 * T):int(1.05 * T)] = 0; q = float(h.max()); seen.append((j, q)); q0 = 0.0 if raw else CHANCE[j]; q = min(1, max(0, (q - q0) / (1 - q0) * 1.3)); noise += g * rest * (1 - q); inh += g * rest * q; weight += g
    if raw: return [float(np.mean([q for i, q in seen if i == j])) for j in range(11)]
    return (100 * noise / weight, 100 * inh / weight) if weight else (0.0, 0.0)


def flutter(m, f0, on):
    """Envelopes of the regions above 300 Hz: how much they beat between 25 and 250 Hz without the note's own cycle (roughness), %."""
    X = np.fft.rfft(m * np.repeat(on, HOP)[:len(m)] if len(on) * HOP >= len(m) else m); f = np.fft.rfftfreq(len(m), 1 / SR); total = w = 0.0
    for lo, hi in REGIONS[2:]:
        g = 1 / (1 + (lo / np.maximum(f, 1e-9)) ** 8) / (1 + (f / hi) ** 8); a = np.zeros(len(m), complex); a[:len(X)] = X * g * 2; e = np.abs(np.fft.ifft(a))
        E = np.abs(np.fft.rfft(e * np.hanning(len(e)))[:int(260 * len(e) / SR)]) ** 2; q = np.arange(len(E)) * SR / len(e); own = np.abs(q / f0 - np.round(q / f0)) * f0 < 5; k = (q > 25) & (q < 250) & ~own; dc = E[q < 2].sum(); p = (e ** 2).sum(); total += p * np.sqrt(2 * E[k].sum() / (dc + 1e-20)); w += p
    return 100 * total / (w + 1e-20)


def describe(x, sr, f0=None):
    """f0: the note is known, only the distance is wanted. Leaves out pitch, noise and inharmonic, which take most of the time."""
    quick = f0 is not None; x, length = ready(x, sr); m, s = x.mean(1), (x[:, 0] - x[:, 1]) / 2; track = np.zeros(1) if quick else pitch(m); good = track > 0; f0 = f0 or note_of(track)
    P = picture(m, f0); level = 10 * np.log10((10 ** (P / 10)).sum(1)); top = np.percentile(level, 95); on = level > top - 25; r = {'f0': f0, 'P': P.astype(np.float32), 'on': on}
    e = 10 ** (P / 10); Z = np.abs(np.fft.rfft(m)) ** 2; Z = np.concatenate([[0], np.cumsum(Z)]) / Z.sum(); share = lambda lo, hi: float(100 * (Z[min(len(Z) - 1, int(hi * len(m) / SR))] - Z[int(lo * len(m) / SR)]))
    T = P + 3 * np.log2(CENTRES / 1000); c = np.log2(CENTRES); g = T[:, COLOUR]; lift = 10 ** (g / 10); lift = lift ** 2; main = (lift * c[COLOUR]).sum(1) / (lift.sum(1) + 1e-30)
    G = g - np.where(np.abs(c[COLOUR][None] - main[:, None]) < 0.7, 60, 0); other = c[COLOUR][G.argmax(1)]; F = np.sort(np.stack([main, other]), 0); pct = lambda v, p: float(np.percentile(v[on], p))
    bright = (e[:, 6:] * 10 ** (0.3 * (c[6:] - 10)) * c[6:]).sum(1) / (e[:, 6:] * 10 ** (0.3 * (c[6:] - 10))).sum(1)                     # the centre of everything above 110 Hz, tilted as the ear does
    semis = 12 * np.log2(np.maximum(track, 1) / f0); hiss = ms.bandpass(m, SR, 200, 12000) ** 2; hiss = np.sqrt(np.convolve(hiss, np.ones(288) / 288, 'same')[::96]); loud = np.percentile(hiss, 95) + 1e-12; sounds = np.flatnonzero(hiss > loud * 0.35)
    C = np.where(on[:, None], P - level[:, None], 0); C = C - np.where(on[:, None], C[on].mean(0), 0); L = np.maximum(level - top, -40); L = L - L.mean(); M = []                       # how the colours move, and the level
    size = 1024; q = np.fft.rfftfreq(size, HOP / SR); win = np.hanning(len(C)); scale = 2 / win.sum()
    for lo, hi in REGIONS[1:]: M.append((np.abs(np.fft.rfft(C[:, (CENTRES >= lo) & (CENTRES < hi)] * win[:, None], size, axis=0) * scale) ** 2).mean(1))
    M.append(np.abs(np.fft.rfft(L * win, size) * scale) ** 2); M = np.array(M); r['M'] = np.array([[M[k][(q >= a / 2 ** (1 / 6)) & (q < a * 2 ** (1 / 6))].sum() for a in RATES] for k in range(len(M))]).astype(np.float32)
    z = (q >= 1.5) & (q <= 30); total = M[1:].sum(0); peak = lambda v: float(q[z][(v[z]).argmax()])
    v = total; r['rates'] = []; u = v.copy()
    for _ in range(3):
        k = np.flatnonzero(z)[u[z].argmax()]; r['rates'].append((float(q[k]), float(np.sqrt(2 * v[max(0, k - 12):k + 13].sum())))); u[np.abs(q - q[k]) < 1.5] = 0
    half = [np.abs(np.fft.rfft(C[a:b][:, 11:] * np.hanning(b - a)[:, None], size, axis=0)) ** 2 for a, b in ((0, len(C) // 2), (len(C) // 2, len(C)))]; h = [(v.sum(1)[z] * q[z]).sum() / (v.sum(1)[z].sum() + 1e-20) for v in half]
    swing = np.percentile(C[on][:, 11:], 95, axis=0) - np.percentile(C[on][:, 11:], 5, axis=0); inside = hiss[sounds[0]:sounds[-1] + 1]; body = np.sqrt(np.convolve(m ** 2, np.ones(480) / 480, 'same')[::96]); up = np.flatnonzero(body > 0.7 * np.percentile(body[:125], 90))[0]; low = np.flatnonzero(body > 0.02 * body.max())[0]
    a = r['facts'] = {
        'length': length, 'sub': share(0, 1.5 * f0 if f0 < 90 else 100), 'body': share(100, 300), 'air': share(4500, 20000),
        'formant1': 2 ** pct(F[0], 50), 'formant2': 2 ** pct(F[1], 50), 'mouth': float(np.mean(g[on].max(1) - np.median(g[on], 1))), 'formant_travel': pct(main, 95) - pct(main, 5),
        'step_rate': r['rates'][0][0], 'step_depth': float(swing.mean()), 'speed_change': float(np.log2((h[1] + 1e-9) / (h[0] + 1e-9))), 'level_depth': float(np.percentile(level[on], 95) - np.percentile(level[on], 5)),
        'gaps': holes(inside < loud * 0.1), 'attack': float((up - low) * 2),
        'brightness': 2 ** pct(bright, 50), 'brightness_travel': pct(bright, 95) - pct(bright, 5), 'width': 100 * (s ** 2).sum() / ((s ** 2).sum() + (m ** 2).sum() + 1e-20)}
    up = ms.bandpass(x, SR, 100, 18000); a['density'] = ms.lufs(up / (np.abs(up).max() + 1e-9) * 10 ** (-1 / 20), SR)
    a['roughness'] = flutter(m, f0, on)
    if not quick: a['pitch'], a['pitch_dive'] = 69 + 12 * np.log2(f0 / 440), fall(track, f0); a['noise'], a['inharmonic'] = repeats(m, f0, on)
    r['paths'] = {} if quick else {'pitch': [round(float(v), 2) if ok else None for v, ok in zip(semis, good)], 'formant1': F[0].tolist(), 'formant2': F[1].tolist(), 'main': main.tolist(), 'brightness': bright.tolist(), 'level': (level - top).tolist()}
    return r


# What the figures are, how they are written, how large a difference is worth 1 (guesses, except where the selftest says how exact a figure is), and whether the scale is by ratio.
FACTS = {
    'pitch': ('note', '%.1f', 2.0), 'pitch_dive': ('how far it falls onto its note, semitones', '%.1f', 7.0), 'sub': ('energy of the lowest tone, %', '%.0f', 15.0), 'body': ('energy 100 to 300 Hz, %', '%.0f', 10.0), 'air': ('energy above 4.5 kHz, %', '%.1f', 3.0),
    'formant1': ('lower of the two strongest colours, Hz', '%.0f', 'x'), 'formant2': ('upper one, Hz', '%.0f', 'x'), 'mouth': ('how far the strongest colour stands out, dB', '%.1f', 5.0), 'formant_travel': ('how far the strongest colour travels, octaves', '%.1f', 0.8),
    'step_rate': ('strongest rate of movement, per second', '%.1f', 'x'), 'step_depth': ('how much each colour comes and goes, dB', '%.0f', 6.0), 'speed_change': ('does the movement get faster (+) or slower (-), octaves', '%+.1f', 0.6), 'level_depth': ('how much the level comes and goes, dB', '%.0f', 6.0),
    'gaps': ('share of the note that is silent, %', '%.0f', 12.0), 'attack': ('time until it stands, ms', '%.0f', 25.0), 'brightness': ('centre of all above 110 Hz, Hz', '%.0f', 'x'), 'brightness_travel': ('how far that travels, octaves', '%.1f', 0.7),
    'roughness': ('beating between 25 and 250 Hz that is not the note, %', '%.0f', 12.0), 'noise': ('share that never repeats, %', '%.0f', 12.0), 'inharmonic': ('share that repeats, but not with the note, %', '%.0f', 12.0), 'density': ('loudness when its peak is at -1 dBFS', '%.1f', 3.0), 'width': ('share of the sides, %', '%.1f', 6.0)}


def apart(name, a, b):                                               # signed, in units of "worth 1"
    s = FACTS[name][2]; return float(np.log2(max(a, 1e-3) / max(b, 1e-3)) / 0.7) if s == 'x' else (a - b) / s


TYPICAL = {'moment': 10.5, 'colour': 9.0, 'rhythm': 7.4, 'facts': 1.15}         # medians between two different growls of our own: the 11 in set1 and next, and Sump Growler
WEIGHTS = {'moment': 0.35, 'colour': 0.25, 'rhythm': 0.2, 'facts': 0.2}


EAR = np.where(CENTRES < 110, 3.0, 1.0); EAR = np.sqrt(EAR / EAR.mean())                       # the seven lowest bands hold the note and the sub: a growl two octaves too high is no small mistake, although few bands show it


def flat(d, floor=50):                                               # the picture without its loudness, everything that is not heard at one low level
    P = d['P'] + 3 * np.log2(CENTRES / 1000)[None] * (CENTRES > 100); return np.maximum(P - np.percentile(P.max(1), 95), -floor) * EAR


def terms(a, b):
    """The four parts of the distance: moment by moment, the range of every colour, the rhythm of the movement, and the facts."""
    A, B = flat(a), flat(b); n = min(len(A), len(B)); longest = max(len(A), len(B)); best = 1e9
    for k in range(-3, 4):                                           # they need not start in the same 10 ms
        p, q = (A[k:], B) if k >= 0 else (A, B[-k:]); n = min(len(p), len(q)); best = min(best, ((p[:n] - q[:n]) ** 2).mean())
    late = (longest - min(len(A), len(B))) / longest; best = np.sqrt(best * (1 - late) + 400 * late)
    p = lambda F, d: np.stack([np.percentile(F[d['on']], v, axis=0) for v in (10, 50, 90)]); colour = np.sqrt(((p(A, a) - p(B, b)) ** 2).mean())
    rhythm = np.sqrt(((10 * np.log10(a['M'] + 0.3) - 10 * np.log10(b['M'] + 0.3)) ** 2).mean()); names = [k for k in FACTS if k in a['facts'] and k in b['facts'] and k != 'step_rate']          # the rate is in the rhythm
    facts = np.sqrt(np.mean([min(3.0, abs(apart(k, a['facts'][k], b['facts'][k]))) ** 2 for k in names])); return {'moment': float(best), 'colour': float(colour), 'rhythm': float(rhythm), 'facts': float(facts)}


def vector(d, frames):
    """All that the distance looks at as one row of figures, so that the effect of a control can be compared with what is missing. Squared differences stand for the parts of the distance."""
    F = flat(d); F = np.pad(F, ((0, max(0, frames - len(F))), (0, 0)), constant_values=0)[:frames]; F[len(flat(d)):] = -50 * EAR; k = frames // 2; F = F[:2 * k].reshape(k, 2, -1).mean(1); C = np.stack([np.percentile(flat(d)[d['on']], v, axis=0) for v in (10, 50, 90)]); R = 10 * np.log10(d['M'] + 0.3)
    q = [max(-9, min(9, np.log2(max(d['facts'][k], 1e-3)) / 0.7 if FACTS[k][2] == 'x' else d['facts'][k] / FACTS[k][2])) for k in FACTS if k not in ('pitch', 'pitch_dive', 'noise', 'inharmonic', 'step_rate')]
    return np.concatenate([np.ravel(v) * WEIGHTS[k] / TYPICAL[k] / np.sqrt(np.size(v)) for k, v in (('moment', F), ('colour', C), ('rhythm', R), ('facts', np.array(q)))]).astype(np.float32)


def distance(a, b):
    t = terms(a, b); return float(sum(WEIGHTS[k] * t[k] / TYPICAL[k] for k in t))


# ---- sounds whose answer is known ----

def tone(gain, seconds=2.0, f=43.65, seed=3):
    """Harmonics of a note (a number, or Hz over time); gain(Hz, t) says how loud each one is. Falls by 3 dB per octave where gain is 1."""
    rng = np.random.default_rng(seed); n = int(seconds * SR); t = np.arange(n) / SR; f = np.broadcast_to(np.asarray(f, float), n); ph = 2 * np.pi * np.cumsum(f) / SR; y = np.zeros(n)
    for k in range(1, int(12000 / f.min())): h = k * f; y += np.where(h < 15000, np.sin(k * ph + rng.uniform(0, 6.28)) * k ** -0.5 * gain(h, t), 0)
    return y / np.abs(y).max() * 0.5


def bump(h, c, wide=0.35): return np.exp(-0.5 * (np.log2(h / c) / wide) ** 2)


def selftest():
    rng = np.random.default_rng(1); t = np.arange(2 * SR) / SR; bad = []; plain = lambda h, t: 1.0; N = rng.standard_normal(2 * SR)

    def check(what, got, want, tol):
        ok = abs(got - want) <= tol; print('%-4s %-62s %8.2f   should be %8.2f +- %g' % ('ok' if ok else 'BAD', what, got, want, tol)); bad.extend([] if ok else [what])
    F = lambda x, k, sr=SR: describe(x, sr)['facts'][k]; steady = tone(plain)
    for n in (24, 29, 36): check('pitch of a note', F(tone(plain, f=440 * 2 ** ((n - 69) / 12)), 'pitch'), n, 0.1)
    for h, s in ((12, 0.1), (24, 0.13), (24, 0.5), (36, 0.7)): got = [F(tone(plain, f=43.65 * 2 ** (h * np.clip(1 - t / s, 0, 1) ** 2 / 12), seed=k), 'pitch_dive') for k in range(6)]; check('fall of %d semitones in %g s, middle of six waves' % (h, s), np.median(got), h, 0.3 * h); print('       reads', *('%.0f' % g for g in got))
    check('no fall', F(steady, 'pitch_dive'), 0, 0.3)
    two = describe(tone(lambda h, t: 0.03 + bump(h, 500, 0.2) + 1.4 * bump(h, 2000, 0.2)), SR)['facts']; check('two colours, lower one, octaves off', np.log2(two['formant1'] / 500), 0, 0.2); check('two colours, upper one, octaves off', np.log2(two['formant2'] / 2000), 0, 0.2)
    for r in (3.6, 7.3, 9.7, 14.5, 19.3):
        path = 1000 * 2 ** np.sin(2 * np.pi * r * t); d = describe(tone(lambda h, t: 0.03 + bump(h, path)), SR); check('rate of a colour that moves %.1f times a second' % r, d['facts']['step_rate'], r, 0.05 * r)
        if r < 10: got = np.array(d['paths']['main']); want = np.log2(path[::HOP]); n = min(len(got), len(want)); check('   its path, octaves off (rms)', np.sqrt(((got[:n] - want[:n])[5:-5] ** 2).mean()), 0, 0.12 * r / 3.6)
        if r in (3.6, 14.5): check('   counted as noise, %' + (' (known: fast movement reads as noise)' if r > 10 else ''), d['facts']['noise'], 0, 12 if r < 10 else 30); check('   counted as inharmonic, %', d['facts']['inharmonic'], 0, 12)
    for a, b in ((5, 10), (12, 6)): ph = 2 * np.pi * np.cumsum(np.where(t < 1, a, b)) / SR; check('speed change %g to %g a second' % (a, b), F(tone(lambda h, t: 0.03 + bump(h, 1000 * 2 ** np.sin(ph))), 'speed_change'), np.log2(b / a), 0.35)
    for share in (0.15, 0.3, 0.5): on = (t * 14.5) % 1 < 1 - share; g = np.convolve(on, np.ones(48) / 48, 'same'); check('silence, % of the time, 14.5 a second', F(steady * g, 'gaps'), 100 * share, 8)
    for ms_ in (3, 40, 100): check('attack over %d ms (time to -3 dB)' % ms_, F(steady * np.minimum(1, t / ms_ * 1000), 'attack'), 0.7 * ms_, 12)
    high = ms.bandpass(steady, SR, 300, 12000); hiss = ms.bandpass(N, SR, 300, 12000); hiss *= np.sqrt((high ** 2).mean() / (hiss ** 2).mean()); got = [F(steady - high + np.sqrt(1 - q) * high + np.sqrt(q) * hiss, 'noise') for q in (0, 0.3, 0.6, 1)]
    for q, g in zip((0, 0.3, 0.6, 1), got): check('noise share %d %%' % (100 * q), g, 100 * q, 15)
    other = ms.bandpass(tone(plain, f=43.65 * 1.4142), SR, 300, 12000); other *= np.sqrt((high ** 2).mean() / (other ** 2).mean()); got = [F(steady - high + np.sqrt(1 - q) * high + np.sqrt(q) * other, 'inharmonic') for q in (0, 0.5, 1)]
    check('partials off the note: rises with their share (0, 50, 100 %)', float(got[0] < 5 and got[0] < got[1] < got[2] and got[2] > 35), 1, 0); print('       reads', *('%.0f' % g for g in got))
    r = [F(steady * (1 + q * np.sin(2 * np.pi * 70 * t)), 'roughness') for q in (0, 0.3, 0.8)]; check('beating at 70 Hz: rises with its depth (0, 30, 80 %)', float(r[0] < r[1] < r[2]), 1, 0); print('       reads', *('%.0f' % g for g in r))
    for q in (0, 0.1, 0.4): s = np.roll(steady, 7000) * np.sqrt(q / (1 - q)); check('share of the sides, %', F(np.stack([steady + s, steady - s], 1), 'width'), 100 * q, 2)
    sine = np.sin(2 * np.pi * 43.65 * t); high = ms.bandpass(steady, SR, 200, 12000)
    for q in (0.2, 0.6): check('share of the sub, %', F(np.sqrt(q) * sine / np.sqrt((sine ** 2).mean()) + np.sqrt(1 - q) * high / np.sqrt((high ** 2).mean()), 'sub'), 100 * q, 4)
    g = tone(lambda h, t: 0.03 + bump(h, 1000 * 2 ** np.sin(2 * np.pi * 7.3 * t))); d = describe(g, SR); check('distance to itself', distance(d, d), 0, 1e-6); check('   40 dB quieter', distance(d, describe(g * 0.01, SR)), 0, 0.02); check('   with 0.3 s of silence before it', distance(d, describe(np.concatenate([np.zeros(14400), g]), SR)), 0, 0.15)
    n = len(g) * 147 // 160; h = np.fft.irfft(np.fft.rfft(g)[:n // 2 + 1], n) * n / len(g); check('   at 44.1 kHz', distance(d, describe(h, 44100)), 0, 0.05)
    far = [distance(d, describe(tone(lambda h, t: 0.03 + bump(h, 1000 * 2 ** (up + np.sin(2 * np.pi * 7.3 * t)))), SR)) for up in (0.1, 0.3, 0.6, 1.0)]; check('distance grows with the shift of a colour', float(all(a < b for a, b in zip(far, far[1:]))), 1, 0); print('       0.1, 0.3, 0.6, 1 octave reads', *('%.2f' % v for v in far))
    print('%d wrong' % len(bad)); return len(bad)


if __name__ == '__main__': sys.exit(selftest() if sys.argv[1:] == ['selftest'] else __doc__)
