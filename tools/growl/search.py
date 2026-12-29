"""Looks for the settings of a patch that bring it close to a target. numpy only; used by target.py and tune.py.

Every try is a real render by `ichor_render --serve`, measured by growl.py. A control is a parameter by its position 0..1, or one point of an LFO shape.
"""
import atexit, multiprocessing, os, re, struct, subprocess, sys, tempfile, time
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import growl

HERE = Path(__file__).resolve().parent
# Not touched: what belongs to the player or the host, what the measure cannot see, how a sound follows the keyboard (one note cannot tell it from a cutoff), and the macros, which are the gestures of a sound and must keep their meaning.
LEAVE = re.compile(r'.*(\.key|\.fkey|keytrack)$|macro\d|global\.(?!glide$)|arp\.|.*\.(phase|rand|on|own|table|route|octave|unisonx|unison)$|fx\.reverb|fx\.delay|fx\.util\.(pan|width|bassmono)|.*\.pan$|.*\.width$|.*stereo$|noise\.type|sub\.(shape|semi|pan)')


class Player:
    """One patch, one held note, open for as many tries as wanted."""
    def __init__(self, tool, text, hold=1.9, tail=0.25, bpm=145.0, note=29, vel=1.0):
        self.dir = tempfile.TemporaryDirectory(); f = self.dir.name + '/p.ichor'; Path(f).write_text(text)
        self.p = subprocess.Popen([str(tool), '--serve', f, '--seq', '%d@0:%.4f:%.3f' % (note, hold, vel), '--tail', '%.3f' % tail, '--bpm', '%.4f' % bpm], stdin=subprocess.PIPE, stdout=subprocess.PIPE); self.controls = {}
        while line := self.p.stdout.readline().decode().rstrip('\n'):
            i, pos, stepped, choices, name, value = line.split('\t'); self.controls[i] = dict(id=i, pos=float(pos), stepped=stepped == '1', choices=int(choices), name=name, value=value)
        if not self.controls: sys.exit('ichor_render does not take this patch')

    def play(self, changes=()):
        self.p.stdin.write(('render ' + '\t'.join(changes) + '\n').encode()); self.p.stdin.flush(); head = self.p.stdout.read(4)
        if len(head) < 4: raise RuntimeError('ichor_render stopped at: ' + ' | '.join(changes))
        n = struct.unpack('<i', head)[0]; return np.frombuffer(self.p.stdout.read(8 * n), '<f4').reshape(-1, 2).astype(float)

    def text(self, i, pos):                                          # the line of patch text for a position
        self.p.stdin.write(('text %s %.7f\n' % (i, pos)).encode()); self.p.stdin.flush(); return self.p.stdout.readline().decode().rstrip('\n')

    def close(self): self.p.stdin.close(); self.p.wait(); self.dir.cleanup()


_P = _T = None
os.environ.update(OPENBLAS_NUM_THREADS='1', VECLIB_MAXIMUM_THREADS='1')                    # for the processes started below: two jobs are two threads


def _open(tool, text, how, target):
    global _P, _T; os.nice(10); _P = Player(tool, text, **how); _T = target; atexit.register(_P.close)


def _try(job):
    changes, whole = job; x = _P.play(changes)
    if np.abs(x).max() < 1e-3: return 9.0, {}, 0.0, None
    d = growl.describe(x, growl.SR, _T['f0']); t = growl.terms(_T, d); return sum(growl.WEIGHTS[k] * t[k] / growl.TYPICAL[k] for k in t), t, float(np.abs(x[::7]).sum()), growl.vector(d, len(_T['P'])) if whole else None


def patient():                                                       # the Mac belongs to the person in front of it: no work while the load average is above ICHOR_LOAD (20)
    while os.getloadavg()[0] > float(os.environ.get('ICHOR_LOAD', 20)): time.sleep(15)


class Search:
    def __init__(self, tool, text, target, jobs=1, **how):            # one job: no other process than this one and one ichor_render
        self.tool, self.base, self.how, self.target, self.jobs, self.tries = tool, text, how, target, jobs, 0; self.open()

    def open(self, more=''):                                         # more: lines of patch text that are decided from now on
        if hasattr(self, 'pool'): self.close()
        self.base += more; self.player = Player(self.tool, self.base, **self.how); self.pool = multiprocessing.get_context('spawn').Pool(self.jobs, _open, (self.tool, self.base, self.how, self.target)) if self.jobs > 1 else None; self.shapes()
        if not self.pool: globals().update(_P=self.player, _T=self.target)

    def close(self):
        if self.pool: self.pool.close(); self.pool.join()
        self.player.close()

    def leave(self, i):                                              # also: amounts of lines that start at a macro or at the key. One held note cannot tell them from the setting they add to
        if LEAVE.match(i): return True
        if not i.startswith('amt'): return False
        q = re.findall(r'^mod%s\s*=\s*(\w+)' % i[3:], self.base, re.M); return bool(q) and not re.match(r'lfo|env', q[-1])

    def shapes(self):                                                # points of LFO shapes that are written out as points, as controls 'lfo2.shape/3'
        self.points = {}
        for l, s in re.findall(r'^(lfo\d)\.shape = (.*;.*)$', self.base, re.M): self.points[l] = [([float(v) for v in q.split(',')] + [0.0])[:3] for q in s.split(';')]

    def changes(self, pos):                                          # {control: position} as lines for ichor_render
        out, shape = [], {}
        for i, v in pos.items():
            if '/' in i: l, k = i.split('.shape/'); shape.setdefault(l, [list(q) for q in self.points[l]])[int(k)][1] = v
            else: out.append('@%s %.6f' % (i, v))
        return out + ['%s.shape = %s' % (l, '; '.join('%.5f,%.4f,%g' % tuple(q) for q in p)) for l, p in shape.items()]

    def text(self, pos): return '\n'.join(self.player.text(*c[1:].split()[:1], float(c.split()[1])) if c[0] == '@' else c for c in self.changes(pos))

    def costs(self, many, whole=False):
        out = []; self.tries += len(many)
        for k in range(0, len(many), 50): patient(); jobs = [(self.changes(p), whole) for p in many[k:k + 50]]; out += self.pool.map(_try, jobs, chunksize=1) if self.pool else map(_try, jobs)
        return out

    def start(self, controls): return {i: self.player.controls[i]['pos'] if '/' not in i else self.points[i[:4]][int(i.split('/')[1])][1] for i in controls}

    def active(self, step=0.08):
        """Every continuous control that changes something here, with what a step up and down does to the distance: {id: (up, down)}; and the distance now."""
        c = self.player.controls; ids = [i for i in c if not c[i]['stepped'] and not self.leave(i)] + ['%s.shape/%d' % (l, k) for l, p in self.points.items() for k in range(len(p))]
        now = self.costs([{}])[0]; at = self.start(ids); up = self.costs([{i: min(1, at[i] + step)} for i in ids]); down = self.costs([{i: max(0, at[i] - step)} for i in ids])
        return {i: (u[0] - now[0], d[0] - now[0], u[1], d[1]) for i, u, d in zip(ids, up, down) if abs(u[2] - now[2]) + abs(d[2] - now[2]) > 1e-6 * now[2]}, now

    def choices(self, only=None, among=None):
        """Tries every other choice of the stepped controls that matter (or only the lines in 'among'): list of (distance, control, line of text), best first."""
        c = self.player.controls; tries = []
        for i, d in c.items():
            if re.fullmatch(r'fx\.(?!reverb|delay)\w+\.on', i) and d['pos'] < 0.5 and not (only and not re.match(only, i)): tries.append((i, 1.0, self.player.text(i, 1))); continue          # an effect that is not in use yet
            unit = i.rsplit('.', 1)[0] + '.on'
            if not d['stepped'] or LEAVE.match(i) or (only and not re.match(only, i)) or (unit != i and unit in c and c[unit]['pos'] < 0.5): continue
            n = d['choices'] or 0; seen = {self.player.text(i, d['pos'])}
            for k in range(n):
                line = self.player.text(i, k / max(1, n - 1))
                if line not in seen: seen.add(line); tries.append((i, k / max(1, n - 1), line))
        tries = [q for q in tries if not among or q[2] in among]; r = self.costs([{i: p} for i, p, _ in tries]); return sorted((q[0], i, line) for q, (i, _, line) in zip(r, tries))

    def tune(self, controls, budget, start=None, sigma=0.12, stay=0.0, seed=1, say=None):
        """CMA-ES (Hansen's tutorial, plain version) over the controls. stay: what a control costs for leaving its place, so that nothing moves without need. Returns positions, distance."""
        ids = list(controls); n = len(ids); a = np.array([(start or self.start(ids))[i] for i in ids]); rng = np.random.default_rng(seed); lam = 2 * ((4 + int(3 * np.log(n))) // 2 + 1); mu = lam // 2; w = np.log(mu + 0.5) - np.log(np.arange(1, mu + 1)); w /= w.sum(); me = 1 / (w ** 2).sum()
        cs, cc = (me + 2) / (n + me + 5), (4 + me / n) / (n + 4 + 2 * me / n); c1 = 2 / ((n + 1.3) ** 2 + me); cm = min(1 - c1, 2 * (me - 2 + 1 / me) / ((n + 2) ** 2 + me)); ds = 1 + cs; chi = np.sqrt(n) * (1 - 1 / (4 * n) + 1 / (21 * n * n))
        fold = lambda x: 1 - np.abs(1 - np.mod(x, 2)); value = lambda x, c: c + stay * np.abs(x - a).sum(); m, C, ps, pc, s = a.copy(), np.eye(n), np.zeros(n), np.zeros(n), sigma; first = self.costs([dict(zip(ids, a))])[0][0]; best = (first, a, first); used = 1; g = 0
        while used < budget:
            D, B = np.linalg.eigh(C); D = np.sqrt(np.maximum(D, 1e-12)); y = rng.standard_normal((lam, n)) @ (B * D).T; x = fold(m + s * y); y = (x - m) / s; r = self.costs([dict(zip(ids, v)) for v in x]); used += lam; g += 1; f = np.array([value(v, q[0]) for v, q in zip(x, r)]); o = np.argsort(f)
            if f[o[0]] < best[0]: best = (float(f[o[0]]), x[o[0]].copy(), r[o[0]][0])
            z = w @ y[o[:mu]]; m = np.clip(m + s * z, 0, 1); ps = (1 - cs) * ps + np.sqrt(cs * (2 - cs) * me) * (B @ ((B.T @ z) / D)); h = np.linalg.norm(ps) / np.sqrt(1 - (1 - cs) ** (2 * g)) < (1.4 + 2 / (n + 1)) * chi
            pc = (1 - cc) * pc + h * np.sqrt(cc * (2 - cc) * me) * z; C = (1 - c1 - cm) * C + c1 * (np.outer(pc, pc) + (1 - h) * cc * (2 - cc) * C) + cm * (y[o[:mu]].T * w) @ y[o[:mu]]; s *= np.exp(cs / ds * (np.linalg.norm(ps) / chi - 1)); s = min(s, 0.3)
            if say and g % 10 == 0: say('   %d tries, distance %.3f' % (used, best[2]))
            if s < 0.002: break
        return dict(zip(ids, map(float, best[1]))), best[2]

    def explain(self, ids, places, deep=6, wide=150):
        """Every control on its own at every place; then, by arithmetic only, the combinations whose effects add up best to what is missing. Best guesses first."""
        jobs = [(i, float(p)) for i in ids for p in places[i]]; r = self.costs([{}] + [{i: p} for i, p in jobs], True); base = r[0][3]; ok = [k for k, q in enumerate(r[1:]) if q[3] is not None]; jobs = [jobs[k] for k in ok]
        E = np.array([r[k + 1][3] - base for k in ok]); miss = growl.vector(self.target, len(self.target['P'])) - base; G = E @ E.T; g = E @ miss; own = np.diag(G); of = np.array([ids.index(i) for i, _ in jobs]); all_ = float(miss @ miss)
        ways = [(all_, (), g.copy())]; out = []; single = sorted(((r[k + 1][0], {jobs[n][0]: jobs[n][1]}) for n, k in enumerate(ok)), key=lambda q: q[0])
        for _ in range(deep):                                        # ways: what would still be missing, the atoms, and how each other atom fits what is missing
            next_ = {}
            for left, used, fit in ways:
                gain = 2 * fit - own; gain[np.isin(of, of[list(used)])] = -1 if used else gain[np.isin(of, of[list(used)])]
                for n in np.argsort(-gain)[:12]:
                    if gain[n] > 0.003 * all_: key = tuple(sorted((*used, int(n)))); next_.setdefault(key, (left - gain[n], key, fit - G[n]))
            ways = sorted(next_.values(), key=lambda q: q[0])[:wide]; out += [(q[0], q[1]) for q in ways]
            if not ways: break
        out = sorted(out, key=lambda q: q[0] + 0.01 * all_ * len(q[1])); return [{jobs[n][0]: jobs[n][1] for n in key} for _, key in out[:wide]], single, {i: float(np.ptp([r[k + 1][0] for n, k in enumerate(ok) if jobs[n][0] == i] + [r[0][0]])) for i in ids}

    def approach(self, budget, most=12, only=None, say=print):
        """Rounds: explain what is missing, hear the best guesses, take the best three to the end (finely, all that moved together). Stops when a round gains little.
        A control that is moved costs a little, and its first place is always among the guesses: what was moved in place of the right one can go back.
        Returns the distance before and after; the found patch is self.base."""
        first = now = self.costs([{}])[0][0]; end = self.tries + budget; k = 0; ids = [i for i in self.active(0.2)[0] if not only or only(i)]; home = self.start(ids); toll = 0.01; gone = lambda at, w: toll * sum(abs(w.get(i, at[i]) - home[i]) > 0.02 for i in ids)
        while self.tries < end:
            k += 1; was = now; at = self.start(ids); guesses, single, reach = self.explain(ids, {i: sorted({*np.linspace(0, 1, 25 if re.search(r'cutoff|freq|delay|pitch', i) else 9)} | ({min(1.0, max(0.0, at[i] + q)) for q in (-0.05, 0.05)} | {home[i]} if k > 1 else set())) for i in ids})
            r = self.costs(guesses); pool = guesses + [q for _, q in single[:5]]; heard = sorted((d + gone(at, w), n) for n, (d, w) in enumerate(zip([q[0] for q in r] + [d for d, _ in single[:5]], pool))); score = now + gone(at, {}); best = (score, now, {}); taken = []
            for d, n in heard:
                w = pool[n]
                if d > score or len(taken) == 3: break
                if any(len(set(w) & set(o)) > 0.6 * len(set(w) | set(o)) for o in taken): continue          # nearly the same way again
                taken.append(w); extra = [i for i in sorted(ids, key=lambda i: next((q[0] for q in single if i in q[1]), 9)) if i not in w][:max(0, 4)]; fine = list(w) + extra; place = self.start(fine); place.update(w)
                pos, d = self.tune(fine[:most + 4], max(150, budget // 25), place, sigma=0.05, stay=0.01, seed=k)
                pos = {i: p for i, p in pos.items() if i in w or abs(p - place[i]) > 0.004}
                if d + gone(at, pos) < best[0]: best = (d + gone(at, pos), d, pos)
            now, best = best[1], best[1:]
            if best[1]: self.open('\n' + self.text(best[1]))
            if say: say('round %d: %.3f -> %.3f (best guess %.3f) with %s (%d tries)' % (k, was, now, heard[0][0], ', '.join(list(best[1])[:8]) + (' ...' if len(best[1]) > 8 else ''), self.tries))
            if now > 0.93 * was: break
        if end - self.tries > 500:                                   # at last everything that has a say, together
            fine = sorted(ids, key=lambda i: -reach[i])[:20]; pos, d = self.tune(fine, min(1500, end - self.tries), sigma=0.07, stay=0.004, seed=99)
            if d < 0.97 * now:
                if say: say('all together: %.3f -> %.3f (%d tries)' % (now, d, self.tries))
                now = d; self.open('\n' + self.text(pos))
        return first, now
