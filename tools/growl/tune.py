#!/usr/bin/env python3
"""From a sound that Lionel picked to a new Ichor growl. numpy only. The steps, why, and how far to trust it: docs/GROWL_REFERENCES.md.

  tune.py requests                                   the twelve requests, what has arrived, what the rest would cost
  tune.py ask G01 G02 ... [--send --at-most CREDITS] shows what would be sent to ElevenLabs. Nothing leaves this Mac without --send, and never more than --at-most
  tune.py take G01 SOUND ...                         files a sound that was fetched by hand under its request
  tune.py lesson                                     what each request changed against the base, compared with how far the takes of the base lie apart
  tune.py pick G02-1 "Lionel's words"                only a picked sound becomes a target
  tune.py nearest TARGET --render R [PATCH ...]      which of our growls is the best place to start
  tune.py tune TARGET --from PATCH --to NEW.ichor --name NAME --render R [--tries 6000] [--only osc,lfo,fx.dist]
  tune.py pair BEFORE.ichor AFTER.ichor FOLDER --render R      a blind pair, both as loud as each other; which is which stands in KEY.txt only

TARGET is the name of a picked sound (G02-1), or a file: then the new patch says that it was tuned against a stand-in, not against something Lionel picked.
The sounds, their figures and the texts lie in Labs/storage/references/ichor-growls. They never go into git, into a preset or into the plugin.
"""
import argparse, datetime, hashlib, json, random, re, shutil, sys, urllib.error, urllib.request
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).parent)); sys.dont_write_bytecode = True
import growl, search, target as tg, drop

HERE = Path(__file__).resolve().parent; REPO = HERE.parents[1]; LABS = REPO.parents[1] / 'Labs'
API, CREDITS = 'https://api.elevenlabs.io', 40                       # credits for a second of sound when the length is given (their documentation, 29 December 2026)
DIVS = {1: '1/4', 1.5: '1/4T', 2: '1/8', 3: '1/8T', 4: '1/16', 6: '1/16T', 8: '1/32', 12: '1/32T', 16: '1/64'}           # steps in a beat
UP = {'attack': -1}                                                  # "up" in the requests against up in our figures: a harder start is fewer milliseconds


def requests(o): r = json.loads(Path(o.requests).read_text()); assert r['format'] == 'growl-requests/1'; return r


def records(o): return {p.stem: json.loads(p.read_text()) for p in sorted(Path(o.store).glob('G??-*.json')) if '.target' not in p.name}


def body(r, q): return dict(text=q['text'], **{k: r['settings'][k] for k in ('model_id', 'duration_seconds', 'prompt_influence')})


def missing(o, r, ids, takes=None):                                  # [(name, request)] still to be asked for
    have = records(o); return [('%s-%d' % (q['id'], k), q) for q in r['requests'] if q['id'] in ids for k in range(1, (takes or q['takes']) + 1) if '%s-%d' % (q['id'], k) not in have]


def price(r, n): return int(round(n * CREDITS * r['settings']['duration_seconds']))


def store(o, r, q, name, data, ending, how):
    """The sound as it came, and beside it exactly what was asked, when, and a fingerprint."""
    folder = Path(o.store); f = folder / (name + ending)
    if not tg.private(f): sys.exit('git would take %s; references stay outside git' % f)
    folder.mkdir(parents=True, exist_ok=True)
    with open(f, 'xb') as h: h.write(data)
    d = growl.describe(*tg.sound(f)); about = {'name': name, 'file': f.name, 'sha256': hashlib.sha256(data).hexdigest(), 'request': q['id'], 'title': q['name'], 'text': q['text'], 'settings': r['settings'], 'date': datetime.datetime.now().isoformat(timespec='seconds'), 'how': how, 'picked': None}
    tg.keep(folder / (name + '.target.json'), d, {k: about[k] for k in ('name', 'sha256', 'request', 'text', 'date')})
    with open(folder / (name + '.json'), 'x') as h: json.dump(about, h, indent=1)
    x = d['facts']; print('%s  %.1f s, note %.1f, sub %.0f %%, steps %.1f a second' % (name, x['length'], x['pitch'], x['sub'], x['step_rate']) + ('' if abs(x['pitch'] - 29) < 0.7 else '   (not the note we asked for)'))


def ask(o):
    r = requests(o); known = {q['id'] for q in r['requests']}; ids = o.ids or sorted(known)
    if set(ids) - known: sys.exit('unknown: ' + ' '.join(sorted(set(ids) - known)))
    todo = missing(o, r, ids, o.takes); cost = price(r, len(todo)); where = '%s/v1/sound-generation?output_format=%s' % (o.api, o.format or r['settings']['output_format'])
    for name, q in todo if not o.send else []: print(name, json.dumps(body(r, q)))
    print('\n%d sounds, %d credits by their price list, to %s' % (len(todo), cost, where))
    if not o.send: print('Nothing was sent.'); return
    if not (o.api == API or re.fullmatch(r'http://127\.0\.0\.1:\d+', o.api)): sys.exit('the key goes to ElevenLabs only')
    if o.at_most is None or cost > o.at_most: sys.exit('Nothing was sent: --at-most must allow %d credits.' % cost)
    key = next((l.split('=', 1)[1].strip() for l in Path(o.keys).read_text().splitlines() if l.startswith('ELEVENLABS_API_KEY=')), '')
    if not key: sys.exit('Nothing was sent: there is no ELEVENLABS_API_KEY in %s yet.' % o.keys)
    for name, q in todo:                                             # one after the other; the first refusal ends it, so that a mistake is not paid for 39 times
        a = urllib.request.Request(where, json.dumps(body(r, q)).encode(), {'xi-api-key': key, 'Content-Type': 'application/json'})
        try:
            with urllib.request.urlopen(a, timeout=120) as h: data = h.read()
        except urllib.error.HTTPError as e: sys.exit('%s: refused with %d: %s\nStopped. What had arrived is kept.' % (name, e.code, e.read()[:400].decode(errors='replace').replace(key, '...')))
        except OSError as e: sys.exit('%s: %s\nStopped. What had arrived is kept.' % (name, e))
        store(o, r, q, name, data, '.wav' if data[:4] == b'RIFF' else '.mp3', 'asked for by tune.py')


def take(o):
    r = requests(o); q = next((q for q in r['requests'] if q['id'] == o.id), None) or sys.exit('unknown: ' + o.id); have = records(o)
    for f in map(Path, o.sounds):
        data = f.read_bytes(); same = [n for n, x in have.items() if x['sha256'] == hashlib.sha256(data).hexdigest()]
        if same: print('%s is already here as %s' % (f.name, same[0])); continue
        k = 1
        while '%s-%d' % (q['id'], k) in have: k += 1
        store(o, r, q, '%s-%d' % (q['id'], k), data, f.suffix.lower(), 'fetched by hand: ' + f.name); have = records(o)


def lesson(o):
    r = requests(o); by = {}
    for n, x in records(o).items(): by.setdefault(x['request'], []).append(tg.load(Path(o.store) / (n + '.target.json')))
    base = by.get('G01', [])
    if len(base) < 3: sys.exit('This needs at least three takes of G01: without them nobody knows how far two answers to the same words lie apart.')
    names = [k for k in growl.FACTS if k in base[0]['facts']]; mid = {k: float(np.median([b['facts'][k] for b in base])) for k in names}; wide = {k: max(0.25, float(np.sqrt(np.mean([growl.apart(k, b['facts'][k], mid[k]) ** 2 for b in base])))) for k in names}
    spread = [growl.distance(a, b) for i, a in enumerate(base) for b in base[i + 1:]]; print('%d answers to the same words lie %.2f apart (%.2f to %.2f). Only what goes beyond that was the request.\n' % (len(base), np.median(spread), min(spread), max(spread)))
    for q in r['requests']:
        d = by.get(q['id'])
        if not d or q['id'] == 'G01': continue
        got = {k: growl.apart(k, float(np.median([x['facts'][k] for x in d])), mid[k]) for k in names}; z = {k: got[k] / wide[k] for k in names}; print('%s %s (%d takes, %.2f from the base): %s' % (q['id'], q['name'], len(d), np.median([growl.distance(a, b) for a in d for b in base]), q['teaches']))
        for k, w in q['expect'].items():
            if k in z: s = z[k] * UP.get(k, 1) * (1 if w == 'up' else -1); print('   expected %-18s %-4s  %s -> %s   %s' % (k, w, tg.show(k, mid[k]), tg.show(k, float(np.median([x['facts'][k] for x in d]))), 'yes' if s > 1.5 else 'the other way' if s < -1.5 else 'not beyond the spread'))
        more = [k for k in sorted(z, key=lambda k: -abs(z[k])) if abs(z[k]) > 2 and k not in q['expect']][:5]
        if more: print('   not expected: ' + ', '.join('%s %s -> %s' % (k, tg.show(k, mid[k]), tg.show(k, float(np.median([x['facts'][k] for x in d])))) for k in more))


def pick(o):
    p = Path(o.store) / (o.name + '.json')
    if not p.exists(): sys.exit('there is no ' + o.name)
    a = json.loads(p.read_text()); a['picked'] = {'words': o.words, 'date': datetime.date.today().isoformat()}; p.write_text(json.dumps(a, indent=1)); print('%s is a target now: "%s"' % (o.name, o.words))


def at_pitch(path):                                                  # described as if it stood exactly on a note: a sound a quarter tone off would otherwise look wrong in every partial. At most 3 % faster or slower
    if Path(path).suffix == '.json': return tg.load(path)
    x, sr = tg.sound(path); d = growl.describe(x, sr); off = d['facts']['pitch'] - round(d['facts']['pitch'])
    if abs(off) > 0.08: k = 2 ** (off / 12); n = int(len(x) * k); x = stretch(x, n); d = growl.describe(x, sr)
    return d


def stretch(x, n): X = np.fft.rfft(x, axis=0); Y = np.zeros((n // 2 + 1, x.shape[1]), complex); k = min(len(X), len(Y)); Y[:k] = X[:k]; return np.fft.irfft(Y, n, axis=0) * n / len(x)


def goal(o):                                                         # (description, what the preset says about it)
    p = Path(o.store) / (o.target + '.json')
    if p.exists():
        a = json.loads(p.read_text())
        if not a['picked']: sys.exit('%s was not picked by Lionel. Only a picked sound becomes a target: tune.py pick %s "words"' % (o.target, o.target))
        return at_pitch(p.with_name(a['file'])), 'reference %s (made by ElevenLabs on %s from our request "%s", sha256 %s), picked by Lionel on %s: "%s"' % (o.target, a['date'][:10], a['title'], a['sha256'][:12], a['picked']['date'], a['picked']['words'])
    if not Path(o.target).exists(): sys.exit('no such target: ' + o.target)
    return at_pitch(o.target), 'a stand-in (%s), not a sound that Lionel picked' % Path(o.target).stem


def key(d): return int(round(d['facts']['pitch']))


def tempo(d):
    """The tempo next to 145 at which the strongest movement of the target is one of our divisions, and the division."""
    r = d['facts']['step_rate']; best = min(((abs(np.log2(r * 60 / k / 145)), r * 60 / k, v) for k, v in DIVS.items()), key=lambda q: q[0]); return (best[1], best[2]) if best[0] < 0.21 else (145.0, None)


def nearest(o):
    t, _ = goal(o); bpm, div = tempo(t); hold = max(0.2, t['facts']['length'] - 0.05); out = []
    for f in map(Path, o.patches or sorted(HERE.glob('set1/*.ichor')) + sorted(HERE.glob('next/*.ichor')) + sorted(HERE.glob('tuned/*.ichor'))):
        p = search.Player(o.render, f.read_text(), hold=hold, bpm=bpm, note=key(t)); d = growl.describe(p.play(), growl.SR, t['f0']); p.close(); out.append((growl.distance(t, d), f))
    print('%.1f bpm; the strongest movement is %s' % (bpm, div or '%.1f a second, none of our divisions' % t['facts']['step_rate'])); [print('%.2f  %s' % (v, f)) for v, f in sorted(out)]; return sorted(out)


def written(text, lines):                                            # puts changed lines where the old ones stand, so that the file stays one that a person can read
    out = text.rstrip('\n').split('\n'); key = lambda l: l.split('=', 1)[0].strip() if '=' in l and not l.lstrip().startswith('#') else None
    for new in lines:
        k = key(new); m = re.fullmatch(r'amt(\d+)', k); at = [i for i, l in enumerate(out) if key(l) == ('mod' + m[1] if m else k)]
        if m and at:
            l = out[at[-1]]; head, tail = l.rsplit(' : ', 1); out[at[-1]] = '%s : %s%s' % (head, new.split('=', 1)[1].strip(), ' ' + tail.split(None, 1)[1] if len(tail.split(None, 1)) > 1 else '')
        elif at: out[at[-1]] = new
        else: out.append(new)
    return '\n'.join(out) + '\n'


def fold(path, hz, every, points=12):                                # one cycle out of a path: its mean course over all cycles, as LFO points 0..1
    p = np.asarray(path, float); ph = (np.arange(len(p)) * every * hz) % 1; g = (np.arange(points) + 0.5) / points; v = np.array([np.mean(p[np.abs((ph - c + 0.5) % 1 - 0.5) < 0.75 / points]) if (np.abs((ph - c + 0.5) % 1 - 0.5) < 0.75 / points).any() else np.nan for c in g])
    v = np.where(np.isnan(v), np.nanmean(v), v); v = (v - v.min()) / (np.ptp(v) + 1e-9); ends = (v[0] + v[-1]) / 2; return [(0.0, ends)] + list(zip(g, v)) + [(1.0, ends)]


def shapes(s, t, say):
    """Gives each LFO in use, at its own speed, the course that the target's colour, brightness or level really takes, and keeps what helps."""
    now = s.costs([{}])[0][0]; used = sorted(set(re.findall(r'^mod\d+\s*=\s*(lfo\d)', s.base, re.M)))
    for l in used:
        div = s.player.controls[l + '.div']['value']; m = re.fullmatch(r'(\d+)/(\d+)([TD.]?)', div.strip())
        if not m or s.player.controls.get(l + '.sync', {}).get('value', 'On') == 'Off': continue
        beats = 4 * int(m[1]) / int(m[2]) * {'': 1, 'T': 2 / 3, 'D': 1.5, '.': 1.5}[m[3]]; hz = s.how['bpm'] / 60 / beats; old = s.base; best = (now, None)
        for path in ('main', 'brightness', 'level', 'formant1', 'formant2'):
            c = fold([v for v in t['paths'][path]], hz, t.get('every', 0.01))
            for up in (1, -1):
                line = '%s.shape = %s' % (l, '; '.join('%.5f,%.4f,0' % (x, v if up > 0 else 1 - v) for x, v in c)); x = s.player.play([line]); d = growl.distance(t, growl.describe(x, growl.SR, t['f0'])); s.tries += 1
                if d < best[0] - 0.01: best = (d, line, path)
        if best[1]: say('%s (%s) takes the course of the target\'s %s: %.3f -> %.3f' % (l, div, best[2], now, best[0])); now = best[0]; s.open('\n' + best[1])
    return now


def tune(o):
    t, against = goal(o); source = Path(o.start); before = source.read_text(); to = Path(o.to); say = lambda q: print(q, flush=True)
    if to.exists(): sys.exit('%s exists already' % to)
    bpm, div = tempo(t); hold = max(0.2, t['facts']['length'] - 0.05); some = '(' + o.only.replace('.', r'\.').replace(',', '|') + ')' if o.only else None; only = (lambda i: re.match(some, i)) if some else None; say('%.1f bpm, %.2f s, note %d%s' % (bpm, hold, key(t), '' if key(t) == 29 else ' (not F1: listen whether that is what Lionel picked)')); how = dict(bpm=bpm, hold=hold, note=key(t))
    s = search.Search(o.render, before, t, o.jobs, **how); first = now = s.costs([{}])[0][0]; say('start: %.3f' % now)
    for part in range(2):                                            # twice: choices, courses, then the fine work, each with half of the tries
        among = None
        for _ in range(3):                                           # filter types, kinds of distortion, divisions: the best one, then again with it in place
            c = s.choices(some, among); among = {q[2] for q in c[:30]}          # after the first time only the thirty best
            if not c or c[0][0] > now - 0.02: break
            say('%s: %.3f -> %.3f' % (c[0][2], now, c[0][0])); now = c[0][0]; s.open('\n' + c[0][2])
        now = min(now, shapes(s, t, say) if not only or only('lfo') else now); now = s.approach(o.tries // 2, only=only, say=say)[1]
    last = {}                                                        # everything that was decided, the last word on each control
    for l in s.base[len(before):].split('\n'):
        if '=' in l: last[l.split('=', 1)[0].strip()] = l.strip()
    old = search.Player(o.render, before, **how); lines = [l for k, l in last.items() if '.shape' in k or l.split('=', 1)[1].strip() != old.text(k, old.controls[k]['pos']).split('=', 1)[1].strip()]; new = written(before, lines)
    name = re.search(r'^name = (.+)$', before, re.M)[1]; story = 'Tuned against %s. Started from %s; distance %.2f before, %.2f after (1 = two different growls of ours).' % (against, name, first, now)
    new = re.sub(r'^name = .+$', lambda _: 'name = ' + o.name, new, count=1, flags=re.M); new = re.sub(r'^desc = (.*)$', lambda m: 'desc = ' + story + ' Before the tuning it was: ' + m[1], new, count=1, flags=re.M); new = re.sub(r'^# listen: .*\n', '', new, flags=re.M)
    head, rest = new.split('\n', 1); new = head + '\n# %s\n# Made by tools/growl/tune.py on %s from %s, %d tries, %d settings changed. No sound of the reference is in here, only its figures were used.\n' % (story, datetime.date.today().isoformat(), source.name, s.tries, len(lines)) + rest; s.close(); old.close()
    check = search.Player(o.render, new, **how); d = growl.distance(t, growl.describe(check.play(), growl.SR, t['f0'])); check.close()
    if abs(d - now) > 0.03: sys.exit('the written patch does not measure like the one that was found: %.3f against %.3f' % (d, now))
    to.parent.mkdir(parents=True, exist_ok=True); open(to, 'x').write(new); score = source.with_suffix('.score')
    if score.exists(): shutil.copyfile(score, to.with_suffix('.score'))
    say('%s: %.3f -> %.3f, %d settings changed, %d tries' % (to, first, d, len(lines), s.tries)); guard(o.render, before, new)


def guard(tool, before, after):
    """What the target does not say: is it still an instrument? Other notes, soft and hard, every macro at both ends. Prints both, marks what broke."""
    print('\n%-34s%28s%28s' % ('', 'before: LUFS  sub%  density', 'after: LUFS  sub%  density')); worst = 0
    names = dict(re.findall(r'^macro(\d)\.name = (.+)$', after, re.M)); cases = [('F1', {}, [])] + [(n, dict(note=k), []) for n, k in (('C1', 24), ('C2', 36), ('F2', 41))] + [('soft', dict(vel=0.4), [])] + [('%s at %d' % (names[m], v), {}, ['@macro%s %d' % (m, v)]) for m in sorted(names) for v in (0, 1)]; ref = [None, None]
    for name, kw, c in cases:
        row = '%-34s' % name; mark = ''
        for k, text in enumerate((before, after)):
            p = search.Player(tool, text, hold=0.9, **kw); x = p.play(c); p.close(); quiet = np.abs(x).max() < 1e-3; l = -99.0 if quiet else growl.ms.lufs(x, growl.SR); d = None if quiet else growl.describe(x, growl.SR, 440 * 2 ** ((kw.get('note', 29) - 69) / 12))['facts']; ref[k] = l if ref[k] is None else ref[k]
            row += '%14.1f%6.0f%8.1f' % (l, d['sub'] if d else 0, d['density'] if d else 0)
            if k and l < ref[1] - 9: mark = '  <- much quieter than its own F1'; worst += 1
        print(row + mark)
    print('%d warnings' % worst)


def pair(o):
    out = Path(o.folder); out.mkdir(parents=True, exist_ok=True); lot = random.SystemRandom(); two = {}; files = []; key = []
    for what, p in (('before', o.before), ('after', o.after)):
        score = Path(o.before).with_suffix('.score'); s, bars = drop.read_score(score) if score.exists() else ([(4 * a, 4 * l, n, 0.9, {}) for n, a, l in drop.ls.notes()], 5); two[what] = drop.level(drop.play(o.render, p, s, bars), drop.BASS)
    d, g = drop.drums(('ABAF' * 8)[:bars])
    for n, (title, f) in enumerate((('alone', lambda x: x), ('over a beat', lambda x: x * g + drop.level(d, drop.DRUMS))), 1):
        order = ['before', 'after']; lot.shuffle(order); key.append('%d  %-12s A = %s, B = %s' % (n, title, *order)); files += [('%d-%s.wav' % (n, c), f(two[w])) for c, w in zip('AB', order)]
    drop.finish(out, files)
    with open(out / 'READ ME.txt', 'x') as h: h.write('One growl in two versions, the same phrase, each as A and B: 1 alone, 2 over a beat. Which one do you like better, or are they equally good (or bad)?\nThe letters were drawn anew for each pair. All files are equally loud. Please use headphones or speakers with bass.\n')
    with open(out / 'KEY.txt', 'x') as h: h.write('\n'.join(key) + '\nbefore = %s\nafter = %s\n' % (Path(o.before).name, Path(o.after).name))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter); a.add_argument('--store', default=LABS / 'storage/references/ichor-growls'); a.add_argument('--requests', default=HERE / 'requests.json'); q = a.add_subparsers(dest='what', required=True); q.add_parser('requests'); q.add_parser('lesson')
    b = q.add_parser('ask'); b.add_argument('ids', nargs='*'); b.add_argument('--takes', type=int); b.add_argument('--send', action='store_true'); b.add_argument('--at-most', type=int); b.add_argument('--format'); b.add_argument('--api', default=API); b.add_argument('--keys', default=LABS / 'keys.env')
    b = q.add_parser('take'); b.add_argument('id'); b.add_argument('sounds', nargs='+'); b = q.add_parser('pick'); b.add_argument('name'); b.add_argument('words')
    b = q.add_parser('nearest'); b.add_argument('target'); b.add_argument('patches', nargs='*'); b.add_argument('--render', required=True)
    b = q.add_parser('tune'); b.add_argument('target'); b.add_argument('--from', dest='start', required=True); b.add_argument('--to', required=True); b.add_argument('--name', required=True); b.add_argument('--render', required=True); b.add_argument('--tries', type=int, default=6000); b.add_argument('--jobs', type=int, default=1); b.add_argument('--only')
    b = q.add_parser('pair'); b.add_argument('before'); b.add_argument('after'); b.add_argument('folder'); b.add_argument('--render', required=True); o = a.parse_args()
    if o.what == 'requests':
        r = requests(o); have = records(o)
        for x in r['requests']: n = [k for k, v in have.items() if v['request'] == x['id']]; print('%s %-16s %d of %d here%s  %s' % (x['id'], x['name'], len(n), x['takes'], ', picked: ' + ' '.join(k for k in n if have[k]['picked']) if any(have[k]['picked'] for k in n) else '', x['changes']))
        m = missing(o, r, [x['id'] for x in r['requests']]); print('%d still to ask for: %d credits' % (len(m), price(r, len(m))))
    else: {'ask': ask, 'take': take, 'lesson': lesson, 'pick': pick, 'nearest': nearest, 'tune': tune, 'pair': pair}[o.what](o)


if __name__ == '__main__': main()
