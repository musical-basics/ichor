"""The folders for the listening page "qualities and tangents": a sound Lionel has taken, in its song, as it is (C), with less (A) and with more (B) of one quality and everything else as it was.

  page.py wish NUMBER [...]          finds the two sounds of a pair (kept in WORK as <number>.json)
  page.py both NUMBER [...]          one after the other
  page.py knob NUMBER [...]          only the plain knob of a pair again
  page.py other NUMBER [...]         the sides of a pair, measured in other bars
  page.py mean NUMBER [...]          is the difference heard in the song once chance is taken out
  page.py singles NUMBERside [...]   what each of the plain knobs does for the same wish (5b)
  page.py build NUMBER [...]         plays them in the song and writes Labs/storage/sound-tests/s25/<number>-<name>/

A pair that cannot be made cleanly is not built; why stands in WORK/<number>.json"""
import hashlib, json, math, shutil, sys
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly
import ichor, run, song, sounds
from lab import heard
from tangent import measure as M, qualities as Q, table as T
WORK, RATE = run.WORK, 48000; OUT = sounds.OUTER / "Labs/storage/sound-tests/s25"; FRESH = (5, 6, 7, 8, 9, 10); TAIL = 0.8
PAIRS = json.loads((Path(__file__).parent / "pairs.json").read_text())


def equal(passage, old, new):
    """The new sound, its volume set so that it is as loud as the old one (mean of the fresh takes). Gives (text, how far the two are still apart in dB)"""
    def level(i, to=None): return float(np.mean([Q.measure(i.render(to, t), passage.heard(), TAIL)["loudness"] for t in FRESH[:3]]))
    a, b = ichor.make(old, passage), ichor.make(new, passage); want = level(a); at = b.table["global.volume"]["at"]; tried = [(at, level(b))]
    for _ in range(6):
        p, l = tried[-1]
        if abs(l - want) < 0.03: break
        q = tried[-2] if len(tried) > 1 else None; slope = (l - q[1]) / (p - q[0]) if q and abs(p - q[0]) > 1e-6 and abs(l - q[1]) > 1e-3 else 50.0
        p = float(np.clip(p + np.clip((want - l) / slope, -0.1, 0.1), 0.01, 1)); tried.append((p, level(b, {"global.volume": p})))
    p, l = min(tried, key=lambda v: abs(v[1] - want)); text = b.with_knobs({"global.volume": p}) if p != at else new; a.close(); b.close(); return text, round(l - want, 3)


def one_knob(crew, sound, knob, quality, amount):
    """How far one plain knob has to go for the same change: (position, text)"""
    p = crew.player(sound.text); k = {x.id: x for x in p.knobs()}[knob]; row = sound.ids.index(quality); grid = np.unique(np.concatenate([np.linspace(k.low, k.high, 33), np.linspace(max(k.low, k.at - 0.1), min(k.high, k.at + 0.1), 21)])); ms = crew.measure([(sound.text, {knob: x}, t) for x in grid for t in sound.takes]); n = len(sound.takes)
    v = np.array([sound.mean(ms[i * n:(i + 1) * n])[row] for i in range(len(grid))]) - sound.base[row]; best = None
    for i in range(len(grid) - 1):
        if (v[i] - amount) * (v[i + 1] - amount) <= 0 and v[i] != v[i + 1]:
            x = grid[i] + (grid[i + 1] - grid[i]) * (amount - v[i]) / (v[i + 1] - v[i])
            if best is None or abs(x - k.at) < abs(best - k.at): best = float(x)
    if best is None: p.close(); return None, None, [float(v.min()), float(v.max())]
    text = p.with_knobs({knob: best}); p.close(); return best, text, None


def plain(j): return {k: ([round(float(x), 4) for x in v] if isinstance(v, np.ndarray) else v) for k, v in j.items()}


def one(crew, s, passage, d, out):
    """The same change with one plain knob: how far it has to go, and what goes along"""
    side = d["knob"]["side"]; got = out["sides"][side]["judged"]["got"]; at, text, reach = one_knob(crew, s, d["knob"]["id"], d["quality"], got); out["one"] = dict(reach=reach)
    if at is None: print(f"   the plain knob {d['knob']['id']} brings only {reach[0]:+.2f} to {reach[1]:+.2f}", flush=True); return
    text, left = equal(passage, s.text, text); j = T.judge(s, text, d["quality"], got, FRESH); out["one"] = dict(text=text, at=at, left_db=left, judged=plain(j)); print(f"   one plain knob {d['knob']['id']} to {at:.3f}: {d['quality']} {j['got']:+.2f}, and beside it {j['beside']}", flush=True)


def singles(number, side, most=8):
    """What the plain knobs do for the same wish: each of those that move the quality most, turned as far as it takes"""
    d = PAIRS[number]; f = WORK / f"{number}.json"; out = json.loads(f.read_text()); crew, s, t = run.table(d["sound"]); got = out["sides"][side]["judged"]["got"]; row = s.ids.index(d["quality"]); found = []
    for i in np.argsort(-abs(t.J[row]))[:most]:
        k = t.knobs[i]; at, text, reach = one_knob(crew, s, k.id, d["quality"], got)
        if at is None: print(f"   {k.id} ({k.name}): reaches only {reach[0]:+.2f} to {reach[1]:+.2f}", flush=True); found.append(dict(id=k.id, name=k.name, reach=reach)); continue
        j = T.judge(s, text, d["quality"], got, FRESH); found.append(dict(id=k.id, name=k.name, at=at, judged=plain(j))); print(f"   {k.id} ({k.name}) {k.at:.3f} -> {at:.3f}: {j['got']:+.2f}, beside it {len(j['beside'])}: {j['beside']}", flush=True)
    crew.close(); out.setdefault("singles", {})[side] = found; f.write_text(json.dumps(out, indent=1))


def knob(number):
    """Only the plain knob again, for sides that have been found"""
    d = PAIRS[number]; f = WORK / f"{number}.json"; out = json.loads(f.read_text()); crew, s = run.open_sound(d["sound"]); one(crew, s, sounds.passage(d["sound"]), d, out); crew.close(); f.write_text(json.dumps({**out, **d}, indent=1))


OTHER = {"kite-crowd": (1, 5), "golden-hour": (9, 15), "cold-stairwell": (1, 7), "loose-latch": (1, 6), "banked-coals": (1, 3), "rusted-hinge": (7, 9), "yard-dog": (1, 3), "hot-floor": (9, 12)}


def other(number):
    """Does it hold for notes the table has never seen? Both sides, measured in other bars of the song"""
    d = json.loads((WORK / f"{number}.json").read_text()); crew = T.Crew(ichor.make, sounds.passage(d["sound"], OTHER[d["sound"]])); s = T.Sound(crew, sounds.text(d["sound"]), sounds.SOUNDS[d["sound"]]["kind"]); out = {}
    for x in "ab":
        j = T.judge(s, d["sides"][x]["text"], d["quality"], d["sides"][x]["judged"]["got"], FRESH); out[x] = plain(j); print(f"{number} {d['sound']}, bars {OTHER[d['sound']]}: {d['quality']} {j['got']:+.2f} (where it was made: {d['sides'][x]['judged']['got']:+.2f}), beside it {j['beside']}, furthest {j['worst']}", flush=True)
    crew.close(); d["other"] = dict(bars=OTHER[d["sound"]], sides=out); (WORK / f"{number}.json").write_text(json.dumps(d, indent=1))


def wish(number):
    """Both sides of a pair, or only one ("14b"), if the other has been found already"""
    only = number[-1] if number[-1] in "ab" else None; number = number.rstrip("ab"); d = PAIRS[number]; crew, s, t = run.table(d["sound"]); passage = sounds.passage(d["sound"]); out = dict(number=number, **d, ids=s.ids, shown=s.shown, sides={})
    if only: out = {**json.loads((WORK / f"{number}.json").read_text()), **out, "sides": json.loads((WORK / f"{number}.json").read_text())["sides"]}
    for side, a in (("a", d["less"]), ("b", d["more"])):
        if only and side != only: continue
        r = T.wish(s, d["quality"], a, first=t, say=lambda x: print(x, flush=True), never=tuple(d.get("never", ())), **({"calm": d["calm"]} if "calm" in d else {})); text, left = equal(passage, s.text, r.text); j = T.judge(s, text, d["quality"], a, FRESH); run.say_wish(f"{number} {d['sound']}", s, r, j); out["sides"][side] = dict(text=text, knobs=r.knobs, way=r.way, left_db=left, judged=plain(j))
    out["clean"] = all(v["judged"]["clean"] for v in out["sides"].values())
    if "knob" in d and only in (None, d["knob"]["side"]): one(crew, s, passage, d, out)
    crew.close(); (WORK / f"{number}.json").write_text(json.dumps(out, indent=1))


def loud(x):
    return Q.loudness(Q.energy_line(Q.lfilter(*Q.K[1], Q.sosfilt(Q.K[0], x, axis=0), axis=0)))


def peak(x): return float(20 * np.log10(np.abs(resample_poly(x, 4, 1, axis=0)).max()))


def ends(x):
    """6 ms in, and out while the last notes ring on"""
    y = x.copy(); f, g = round(0.006 * RATE), round(TAIL * RATE); y[:f] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; y[-g:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(1, g + 1) / g))[:, None]; return y


def needs(name):
    """The versions of the plugins the song asks for; Ichor in the one these sounds were made with"""
    o = json.loads((sounds.ITEMS / sounds.SOUNDS[name]["item"] / "open.json").read_text()); return {**o["needs"], "Ichor": "1.4.0"}


def typical(texts, passage, kind):
    """The one of the fresh takes in which the change from C to A and B is nearest to the mean of all of them: that is the one in alone/"""
    rows = Q.of_kind(kind); got = {}
    for side, text in texts.items(): i = ichor.make(text, passage); got[side] = np.array([[m[q.id] for q in rows] for m in (Q.measure(i.render(None, t), passage.heard(), TAIL) for t in FRESH)]); i.close()
    limit = np.array([q.step(x) for q, x in zip(rows, got["c"].mean(0))]); off = np.nanmax([abs((got[x] - got["c"]) - (got[x] - got["c"]).mean(0)) / limit for x in "ab"], axis=(0, 2)); return FRESH[int(off.argmin())]


def folder(d, name, texts, asked, compares=None, knob=None, positions=None):
    """One pair: texts {"c", "a", "b"}. asked: {"a": what was wished, "b": ...}"""
    s = sounds.SOUNDS[d["sound"]]; passage = sounds.passage(d["sound"]); out = OUT / name; seconds = passage.seconds + TAIL; q = Q.BY_ID[d["quality"]]
    if d.get("given"): raise SystemExit(f"{name}: is in {d['given']} and stays as it is")
    if out.exists(): shutil.rmtree(OUT / name)
    for f in ("alone", "sounds", "vessel"): (out / f).mkdir(parents=True)
    # alone, and its qualities
    notes = dict(notes=[[round(float(x), 4) for x in n] for n in passage.heard()], tail=TAIL, kind=s["kind"]); (out / "alone/notes.json").write_text(json.dumps(notes)); values = {}
    alone = {}
    heard_take = typical(texts, passage, s["kind"])
    for side, text in texts.items(): i = ichor.make(text, passage); alone[side] = i.render(None, heard_take).astype(float); i.close()
    i = ichor.make(texts["c"], passage); again = Q.picture(i.render(None, heard_take + 1)); i.close(); pic = {x: Q.picture(y) for x, y in alone.items()}; stir = {"c and a": Q.stirred(pic["c"], pic["a"]), "c and b": Q.stirred(pic["c"], pic["b"]), "c and another take of c": Q.stirred(pic["c"], again)}
    down = min(0.0, -1.5 - max(peak(x) for x in alone.values()))
    for side, x in alone.items(): sf.write(out / f"alone/{side}.wav", x * 10 ** (down / 20), RATE, subtype="PCM_24"); values[side] = M.of_file(out / f"alone/{side}.wav", notes); (out / f"sounds/{side}.ichor").write_text(texts[side])
    # in the song: the same song three times, one sound exchanged
    p0 = sounds.project(d["sound"]); mixed = {}
    for side, text in texts.items():
        p = sounds.project(d["sound"])
        if side != "c": p.change(s["track"], text)
        p.save(out / f"vessel/{side.upper()}.vessel"); mixed[side] = ends(song.render(p, f"{name}-{side}", s["bars"][0], seconds))
    mixed["c2"] = ends(song.render(sounds.project(d["sound"]), f"{name}-c2", s["bars"][0], seconds, before=min(s["bars"][0] - 1, 2) + 1, bars_later=1))          # the same once more, with other chance in it
    up = -18.0 - loud(mixed["c"]); up -= max(0.0, max(peak(x) for x in mixed.values()) + up + 1.05); files = {}
    for side, x in mixed.items(): sf.write(out / f"{side}.wav", x * 10 ** (up / 20), RATE, subtype="PCM_24"); y = sf.read(out / f"{side}.wav")[0]; files[side] = dict(seconds=round(len(y) / RATE, 3), lufs=round(loud(y), 2), true_peak_db=round(peak(y), 2), sha256=hashlib.sha256((out / f"{side}.wav").read_bytes()).hexdigest())
    # the numbers of the take that is heard, the chance between takes, the smallest step of the ear
    j = d["sides"]["a"]["judged"]; rows = []
    for x in Q.of_kind(s["kind"]):
        if x.id not in d["ids"][:d["shown"]] or any(x.id not in v for v in values.values()): continue
        at = d["ids"].index(x.id); rows.append(dict(id=x.id, name=x.name, about=x.about, unit=x.unit, c=round(values["c"][x.id], 3), a=round(values["a"][x.id], 3), b=round(values["b"][x.id], 3), chance=round(j["apart"][at], 3), limit=round(x.step(values["c"][x.id]), 3)))
    moved = {}
    for side in "ab":
        for id, k in positions[side].items(): moved.setdefault(id, {"name": k[0], "c": k[3]})[side] = k[4]
    for id, k in moved.items():
        for side in "ab": k.setdefault(side, k["c"])
    words = {"c": "as you took it", "a": f"less {q.name.lower()}", "b": f"more {q.name.lower()}"} if not compares else {"c": "as you took it", "a": "several knobs a little", "b": f"one knob: {knob['name']}"}
    pair = dict(pair=1, a="a.wav", b="b.wav", c="c.wav", more_c=["c2.wav"], ways=words, settings_that_differ={"how it is turned": {x: words[x] for x in "ab"}} if compares else {q.name.lower(): {x: f"{asked[x]:+g} {q.unit} wished" for x in "ab"}}, slider=True, files=files, sound=dict(plugin="Ichor", version="1.4.0", name=d["called"], took=d["took"]), quality=q.id, knobs={k["name"] if sum(x["name"] == k["name"] for x in moved.values()) == 1 else f"{k['name']} ({id})": {x: k[x] for x in "cab"} for id, k in moved.items()},
        qualities=rows, patches={x: f"sounds/{x}.ichor" for x in "cab"}, judged_on_other_takes={x: {k: v for k, v in d["sides"][x]["judged"].items() if k in ("asked", "got", "chance", "beside", "worst")} for x in "ab"} if not compares else d["one"]["judged"] and {"b": {k: v for k, v in d["one"]["judged"].items() if k in ("asked", "got", "chance", "beside", "worst")}},
        matched={"volume inside the sound, so that it is as loud as before": {x: f"{d['left_db'].get(x, 0):+.2f} dB left" for x in "ab"}, "gain of the whole, one for all, dB": round(up, 2)}, take_in_alone=heard_take, free_voices_db={k: round(v, 2) for k, v in stir.items()}, context=d["context"], bars=list(s["bars"]), bpm=passage.bpm, made_of=d.get("made_of", dict(beats=[], growls=[], tunes=[])))
    if compares: pair.update(compares=compares, knob=knob)
    pair["vessel"] = dict(kind="song", projects={x: f"vessel/{x.upper()}.vessel" for x in "cab"}, from_bar=s["bars"][0], to_bar=s["bars"][1], needs=needs(d["sound"]))
    (out / "takes.json").write_text(json.dumps(dict(format="takes/1", made_by="Plugins/Ichor, tools/tangent, Ichor 1.4.0 (release)", **{"for": "sound-design-lab, S25"}, title=f"{d['called']}: {q.name.lower()}", about=q.about, pairs=[pair]), indent=1, ensure_ascii=False) + "\n")
    row = next(r for r in rows if r["id"] == q.id); band = lambda r: max(r["chance"], r["limit"]); far = [(r["id"], x, round((r[x] - r["c"]) / band(r), 2)) for r in rows for x in "ab" if r["id"] != q.id and abs(r[x] - r["c"]) > band(r)]
    heard_ = {p + o: heard.apart(*(sf.read(out / f"{z}.wav")[0].T for z in (p, o)))["seconds"] for p, o in ("ab", "ca", "cb")}; print(f"   heard apart in the song by the 3 dB rule, seconds: {heard_}")
    print("   free voices moved against each other, dB from moment to moment: " + ", ".join(f"{k} {v:.2f}" for k, v in stir.items()))
    print(f"{name}: {q.id} c {row['c']} a {row['a']} b {row['b']} (band {band(row)}); outside their band in the take that is heard: {far}; {files['c']['seconds']} s, LUFS {[files[x]['lufs'] for x in 'cab']}, {len(moved)} knobs", flush=True)


def mean(number, takes=5):
    """Is the difference heard in the song once chance is taken out? Voices that run freely make two takes of the very same sound differ nearly everywhere, from one twentieth of a second to the next. So every side is played
    `takes` times, each time some bars later, and their energy is averaged, band by band; C twice as often, in two halves that show what chance is left"""
    from concurrent.futures import ThreadPoolExecutor
    for out in sorted(OUT.glob(f"{number}-*")) + sorted(OUT.glob(f"{number}k-*")):
        doc = json.loads((out / "takes.json").read_text()); d = PAIRS[number]
        if d.get("given"): raise SystemExit(f"{number}: is in {d['given']} and stays as it is")
        s = sounds.SOUNDS[d["sound"]]; seconds = sounds.passage(d["sound"]).seconds + TAIL
        def play(job):
            side, k = job; p = sounds.project(d["sound"])
            if side != "c": p.change(s["track"], (out / f"sounds/{side}.ichor").read_text())
            return heard.bands(song.render(p, f"{out.name}-{side}-{k}", s["bars"][0], seconds, before=min(s["bars"][0] - 1, 2) + k, bars_later=k).T)[1]
        jobs = [(x, k) for x, n in (("c", 2 * takes), ("a", takes), ("b", takes)) for k in range(n)]
        with ThreadPoolExecutor(2) as pool: got = dict(zip(jobs, pool.map(play, jobs)))
        m = {x: np.mean([got[x, k] for k in range(takes)], axis=0) for x in "cab"}; m["c2"] = np.mean([got["c", k] for k in range(takes, 2 * takes)], axis=0); c = (m["c"] + m["c2"]) / 2
        def apart(p, q, by):
            top = np.maximum(p, q); loud = (top > top.max(0) * 10 ** (-heard.SOFT / 10)) & (top > heard.LEAST * 0.05); much = top ** 0.23 * loud; on = (much * (abs(db(p) - db(q)) > by)).sum(0) > heard.SHARE * np.maximum(much.sum(0), 1e-12); return dict(seconds=round(float(on.sum() * heard.HOP / heard.RATE), 1), spans=[[float(z) for z in v] for v in heard.spans(on)])
        db = lambda v: 10 * np.log10(np.maximum(v, 1e-14)); said = {"takes of a side": takes, **{f"{p}-{q} by {by:g} dB": apart(m[p] if p != "c" else c, m[q], by) for p, q, by in (("a", "b", heard.APART), ("c", "a", heard.APART / 2), ("c", "b", heard.APART / 2))}, "c against itself by 1.5 dB": apart(m["c"], m["c2"], heard.APART / 2), "c against itself by 3 dB": apart(m["c"], m["c2"], heard.APART)}
        doc["pairs"][0]["heard_without_chance"] = said; (out / "takes.json").write_text(json.dumps(doc, indent=1, ensure_ascii=False) + "\n"); print(f"{out.name}: without chance: " + ", ".join(f"{k} {v['seconds']} s" for k, v in said.items() if isinstance(v, dict)), flush=True)


def build(number):
    number = number.rstrip("ab")
    d = json.loads((WORK / f"{number}.json").read_text()); old = sounds.text(d["sound"]); d.update(PAIRS[number]); base = f"{number}-{d['sound']}-{d['quality']}"
    for x in d["sides"].values():
        j = x["judged"]; at = d["ids"].index(d["quality"]); step = Q.BY_ID[d["quality"]].step(j["before"][at])
        if j["beside"] or j["got"] * j["asked"] < 0 or abs(j["got"]) < max(1.5 * step, 2 * j["chance"]): print(f"{number}: not clean, not built"); return
    d["left_db"] = {x: d["sides"][x]["left_db"] for x in "ab"}
    folder(d, base, dict(c=old, a=d["sides"]["a"]["text"], b=d["sides"]["b"]["text"]), dict(a=d["less"], b=d["more"]), positions={x: d["sides"][x]["knobs"] for x in "ab"})
    if "one" in d and "text" in d["one"]:
        side, id = d["knob"]["side"], d["knob"]["id"]; i = ichor.make(old, sounds.passage(d["sound"])); k = next(x for x in i.knobs() if x.id == id); to = i.line(id, d["one"]["at"]).split(" = ")[1]; j = ichor.make(d["one"]["text"], sounds.passage(d["sound"])); to = next(x for x in j.knobs() if x.id == id).shown; i.close(); j.close()
        d["left_db"] = dict(a=d["sides"][side]["left_db"], b=d["one"]["left_db"]); wished = d["less"] if side == "a" else d["more"]
        folder(d, f"{number}k-{d['sound']}-{d['quality']}-one-knob", dict(c=old, a=d["sides"][side]["text"], b=d["one"]["text"]), dict(a=wished, b=wished), "table and knob", dict(id=id, name=d["knob"]["name"], settings=dict(c=k.shown, b=to)), {"a": d["sides"][side]["knobs"], "b": {id: (k.name, k.at, d["one"]["at"], k.shown, to)}})


if __name__ == "__main__":
    what, *numbers = sys.argv[1:]
    for n in numbers or PAIRS:
        if what in ("wish", "both"): wish(n)
        if what == "knob": knob(n)
        if what == "singles": singles(n.rstrip("ab"), n[-1])
        if what == "other": other(n)
        if what == "mean": mean(n)
        if what in ("build", "both", "knob"): build(n)
