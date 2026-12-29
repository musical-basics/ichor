#!/usr/bin/env python3
"""Turns a growl into a target in Ichor's terms, and says what brings one of our growls closer to it. numpy only.

  target.py describe SOUND [SOUND ...] [--out TARGET.json]                    its figures; --out keeps them (never where git would take them)
  target.py compare TARGET OURS.ichor [--render ICHOR_RENDER] [--advice 12]   both side by side, how far apart, and which of our controls help
  target.py compare TARGET OURS.wav                                           the same without the controls
  target.py hide ICHOR_RENDER PATCH.ichor [--hidden 5] [--tries 1500] [--seed 1]      the test: settings are changed in secret, the search has to find them from the sound alone
  target.py across ICHOR_RENDER FROM.ichor TO.ichor [--tries 1500]            the harder test: how close one growl gets to a completely different one
  target.py selftest                                                          every measure on sounds whose answer is known

TARGET is a sound (WAV; anything else is converted with macOS's afconvert) or a kept .json. Options for the note our patch plays: --note 29 --vel 1 --bpm 145 --hold (as long as the target).
Distance: 1 is as far as two different growls of our own are from each other (median). It says how alike two sounds are to this measure, never how good one is: docs/GROWL_REFERENCES.md.
"""
import argparse, hashlib, json, subprocess, sys, tempfile, time
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import growl, measure as ms, search

SHOW = ('pitch', 'pitch_dive', 'length', 'sub', 'body', 'air', 'density', 'formant1', 'formant2', 'mouth', 'formant_travel', 'brightness', 'brightness_travel', 'step_rate', 'step_depth', 'speed_change', 'level_depth', 'gaps', 'attack', 'roughness', 'noise', 'inharmonic', 'width')
TERMS = {'moment': 'moment by moment', 'colour': 'range of every colour', 'rhythm': 'rhythm of the movement', 'facts': 'the figures above'}


def sound(path):
    path = Path(path)
    if path.suffix.lower() == '.wav':
        try: return ms.read(path)
        except Exception: pass                                       # a kind of WAV we do not read ourselves
    with tempfile.TemporaryDirectory() as d:
        r = subprocess.run(['afconvert', '-f', 'WAVE', '-d', 'LEF32@48000', str(path), d + '/x.wav'], capture_output=True, text=True)
        if r.returncode: sys.exit('%s cannot be read: %s' % (path, r.stderr.strip()))
        return ms.read(d + '/x.wav')


def private(path):                                                   # True if git will never take a file with this name
    path = Path(path).resolve(); d = path.parent
    while not d.exists(): d = d.parent
    if subprocess.run(['git', '-C', str(d), 'rev-parse'], capture_output=True).returncode: return True          # no repository around it
    return subprocess.run(['git', '-C', str(d), 'check-ignore', '-q', str(path)], capture_output=True).returncode == 0


def pack(d, about):
    paths = {k: [None if v is None else round(v, 3) for v in p] for k, p in d['paths'].items()}
    return {'format': 'growl-target/1', 'about': about, 'f0': d['f0'], 'facts': {k: round(float(v), 4) for k, v in d['facts'].items()}, 'rates': d['rates'], 'paths': paths, 'every': growl.HOP / growl.SR, 'P': np.round(d['P'], 1).tolist(), 'on': d['on'].astype(int).tolist(), 'M': np.round(d['M'], 4).tolist()}


def load(path):
    if Path(path).suffix != '.json': d = growl.describe(*sound(path)); d['about'] = {'file': Path(path).name}; return d
    j = json.loads(Path(path).read_text()); assert j['format'] == 'growl-target/1', path; return dict(j, P=np.array(j['P'], np.float32), on=np.array(j['on'], bool), M=np.array(j['M'], np.float32))


def keep(path, d, about):
    if not private(path): sys.exit('git would take %s. Targets made from references stay outside git: Labs/storage/references.' % path)
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    with open(path, 'x') as f: json.dump(pack(d, about), f)


def show(k, v): return growl.FACTS[k][1] % v if k in growl.FACTS else '%.2f' % v


def table(named):                                                    # figures side by side; two of them: also how far apart, * where the difference is worth 1 or more
    print('%-58s' % '' + ''.join('%14s' % n[:13] for n, _ in named) + ('   apart' if len(named) == 2 else ''))
    for k in SHOW:
        v = [d['facts'].get(k) for _, d in named]; row = '%-58s' % (k + ' (%s)' % growl.FACTS[k][0] if k in growl.FACTS else k + ' (s)') + ''.join('%14s' % ('' if q is None else show(k, q)) for q in v)
        if len(named) == 2 and k in growl.FACTS and None not in v: a = growl.apart(k, v[1], v[0]); row += '%8.1f%s' % (a, ' *' if abs(a) >= 1 else '')
        print(row)
    for n, d in named: print('%-14s moves mostly at %s a second' % (n[:13], ', '.join('%.1f (%.0f dB)' % tuple(r) for r in d['rates'])))


def name_of(s, i):                                                   # what a control is, for people: amt6 is the amount of the line mod6
    if i.startswith('amt'):
        q = [l for l in s.base.splitlines() if l.replace(' ', '').startswith('mod%s=' % i[3:])]; return '%s (%s)' % (i, q[-1].split('=', 1)[1].rsplit(':', 1)[0].strip()) if q else i
    return i.replace('.shape/', '.shape, point ') if '/' in i else i


def advise(s, now, most):
    """The single steps that help most, small and large, and other choices (filter types, kinds of distortion, tempo divisions)."""
    a = {}
    for step in (0.07, 0.2):
        r, _ = s.active(step)
        for i, v in r.items():
            for q, sign, t in ((v[0], 1, v[2]), (v[1], -1, v[3])):
                if i not in a or q < a[i][0]: a[i] = (q, sign * step)
    out = []; at = s.start(a)
    for i in sorted(a, key=lambda i: a[i][0])[:most]:
        if a[i][0] > -0.005: break
        to = min(1, max(0, at[i] + a[i][1])); t = s.costs([{i: to}])[0][1]; main = max(t, key=lambda k: growl.WEIGHTS[k] * (now[1][k] - t[k]) / growl.TYPICAL[k])
        line = lambda p: s.player.text(i, p).split('=', 1)[-1].strip() if '/' not in i else '%.2f' % p
        out.append((a[i][0], '%-46s %12s -> %-12s %s' % (name_of(s, i), line(at[i])[-12:], line(to)[-12:], TERMS[main])))
    for d, i, line in s.choices()[:most // 2]:
        if d < now[0] - 0.01: out.append((d - now[0], '%-46s %12s -> %-12s' % (i, s.player.controls[i]['value'][-12:], line.split('=', 1)[1].strip()[:20])))
    return sorted(out)


def how(o, target): return dict(note=o.note, vel=o.vel, bpm=o.bpm, hold=o.hold or max(0.2, target['facts']['length'] - 0.05))


def compare(o):
    target = load(o.target); ours = Path(o.ours); s = None
    if ours.suffix == '.ichor':
        if not o.render: sys.exit('--render: which ichor_render plays the patch?')
        s = search.Search(o.render, ours.read_text(), target, o.jobs, **how(o, target)); d = growl.describe(s.player.play(), growl.SR)
    else: d = growl.describe(*sound(ours))
    table([('target', target), ('ours', d)]); t = growl.terms(target, d); print('\ndistance %.2f' % growl.distance(target, d)); [print('   %-26s %.2f' % (TERMS[k], t[k] / growl.TYPICAL[k])) for k in t]
    if s and o.advice:
        now = s.costs([{}])[0]; print('\nWhat brings ours closer, one step at a time (the change of the distance %.2f, the control, and where it helps):' % now[0])
        for v, line in advise(s, now, o.advice): print('  %+.2f  %s' % (v, line))
        print('%d tries' % s.tries)
    if s: s.close()


def hide(o):
    text = Path(o.patch).read_text(); p = search.Player(o.tool, text, note=o.note, vel=o.vel, bpm=o.bpm, hold=o.hold or 1.9); target = growl.describe(p.play(), growl.SR); p.close(); rng = np.random.default_rng(o.seed)
    s = search.Search(o.tool, text, target, o.jobs, note=o.note, vel=o.vel, bpm=o.bpm, hold=o.hold or 1.9); a, _ = s.active(); able = [i for i in sorted(a, key=lambda i: -max(a[i][:2])) if '/' not in i][:25]
    hidden = [str(i) for i in rng.choice(able, o.hidden, replace=False)]; true = s.start(hidden); wrong = {i: float(rng.choice([v for v in np.linspace(0, 1, 41) if 0.2 <= abs(v - true[i]) <= 0.5])) for i in hidden}
    s.open('\n' + s.text(wrong)); s.tries = 0; t = time.time(); before = s.start(a); r = s.approach(o.tries); after = s.start(a); moved = [i for i in a if i not in hidden and abs(after[i] - before[i]) > 0.1]
    print('%s: %d settings changed in secret, %d controls to choose from. Distance %.2f -> %.2f, %d tries, %.0f s' % (Path(o.patch).stem, o.hidden, len(a), *r, s.tries, time.time() - t)); near = 0
    for i in hidden: near += abs(after[i] - true[i]) < 0.1; print('   %-46s was %.2f, hidden behind %.2f, found %.2f' % (name_of(s, i), true[i], wrong[i], after[i]))
    print('   %d of %d within 0.1; %d others moved by more than 0.1' % (near, o.hidden, len(moved))); s.close(); return r


def across(o):
    p = search.Player(o.tool, Path(o.to).read_text(), note=o.note, vel=o.vel, bpm=o.bpm, hold=o.hold or 1.9); target = growl.describe(p.play(), growl.SR); p.close()
    s = search.Search(o.tool, Path(o.start).read_text(), target, o.jobs, note=o.note, vel=o.vel, bpm=o.bpm, hold=o.hold or 1.9); r = s.approach(o.tries); print('%s towards %s: %.2f -> %.2f in %d tries' % (Path(o.start).stem, Path(o.to).stem, *r, s.tries)); s.close(); return r


def options(a, note=True):
    a.add_argument('--jobs', type=int, default=1)
    if note: a.add_argument('--note', type=int, default=29); a.add_argument('--vel', type=float, default=1.0); a.add_argument('--bpm', type=float, default=145.0); a.add_argument('--hold', type=float)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); q = a.add_subparsers(dest='what', required=True)
    b = q.add_parser('describe'); b.add_argument('sounds', nargs='+'); b.add_argument('--out')
    b = q.add_parser('compare'); b.add_argument('target'); b.add_argument('ours'); b.add_argument('--render'); b.add_argument('--advice', type=int, default=12); options(b)
    b = q.add_parser('hide'); b.add_argument('tool'); b.add_argument('patch'); b.add_argument('--hidden', type=int, default=5); b.add_argument('--tries', type=int, default=1500); b.add_argument('--seed', type=int, default=1); options(b)
    b = q.add_parser('across'); b.add_argument('tool'); b.add_argument('start'); b.add_argument('to'); b.add_argument('--tries', type=int, default=1500); options(b); q.add_parser('selftest'); o = a.parse_args()
    if o.what == 'selftest': sys.exit(growl.selftest())
    if o.what == 'describe':
        d = [(Path(p).stem, load(p)) for p in o.sounds]; table(d)
        if o.out: keep(o.out, d[0][1], {'file': Path(o.sounds[0]).name, 'sha256': hashlib.sha256(Path(o.sounds[0]).read_bytes()).hexdigest()})
    elif o.what == 'compare': compare(o)
    elif o.what == 'hide': hide(o)
    else: across(o)


if __name__ == '__main__': main()
