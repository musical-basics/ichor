"""What the programs of S17 share: the released renderer, loudness, peaks."""
import hashlib, json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
from scipy.signal import butter, lfilter, resample_poly, sosfilt, welch
SCRATCH = "/private/tmp/claude-501/s/303675470610/scratchpad/claude"
ICHOR = os.environ.get("ICHOR", SCRATCH + "/ichor/r131/r131.arm64")          # ichor_render of release 1.3.1
WORK = Path(os.environ.get("S17_WORK", SCRATCH + "/ichor/s17")); WORK.mkdir(parents=True, exist_ok=True); SR = 48000


def loud(x):
    """BS.1770 with its two gates, 48 kHz"""
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], x, axis=0); y = lfilter([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621], y, axis=0)
    c = np.vstack([np.zeros((1, 2)), np.cumsum(y ** 2, axis=0)]); w, h = 19200, 4800; z = ((c[w::h] - c[:-w:h][:len(c[w::h])]) / w).sum(1) + 1e-20; l = -0.691 + 10 * np.log10(z)
    return float(-0.691 + 10 * np.log10(z[(l > -70) & (l > -0.691 + 10 * np.log10(z[l > -70].mean()) - 10)].mean()))


def true_peak(x): return float(20 * np.log10(np.abs(resample_poly(x, 4, 1, axis=0)).max()))


def setting(text, **change):
    """A sound with some lines changed; osc2__unison stands for osc2.unison"""
    for k, v in change.items():
        k = k.replace("__", "."); rows = text.splitlines(); at = [i for i, r in enumerate(rows) if r.startswith(k + " =")]
        if len(at) > 1: raise SystemExit(f"{k} stands there twice")
        if at: rows[at[0]] = f"{k} = {v}"
        else: rows.append(f"{k} = {v}")
        text = "\n".join(rows) + "\n"
    return text


def differ(a, b):
    """The lines in which two sounds differ: {key: (a, b)}"""
    read = lambda t: {r.split(" = ")[0] if not r.startswith("mod") else r: r.split(" = ", 1)[1] for r in t.splitlines() if " = " in r and not r.startswith(("name", "desc", "author", "#"))}
    x, y = read(a), read(b); return {k: (x.get(k, "not set"), y.get(k, "not set")) for k in sorted({*x, *y}) if x.get(k) != y.get(k)}


def play(text, notes, bpm, beats, take=0, loop=True, seconds=None, tag="p", extra=0.0, lead_in=1.0, moves=()):
    """Notes [(key, start, length, velocity 0..1)] in quarters, `seconds` long (or `beats`). In a loop the second time round, so that it does not begin from silence.
    take: the same at another place in the song (16 quarters later each), where the free phases are others. moves: [(quarter, id, value)] in the round that is kept"""
    lead = lead_in + 16 * take; times = 3 if loop else 1; n = round((seconds or beats * 60 / bpm) * SR); work = WORK / "play"; work.mkdir(exist_ok=True); f = work / f"{tag}-{take}"
    f.with_suffix(".ichor").write_text(text); f.with_suffix(".json").write_text(json.dumps(dict(bpm=bpm, unit="beats", tail=3, notes=[dict(note=int(k), start=float(lead + a + beats * r), length=float(l) + extra, vel=float(v)) for r in range(times) for k, a, l, v in notes], **(dict(moves=[dict(at=round(float(lead + (beats if loop else 0) + q), 5), id=i, value=round(float(v), 5)) for q, i, v in moves]) if moves else {}))))
    r = subprocess.run(["nice", "-n", "5", ICHOR, "--render", f.with_suffix(".ichor"), f.with_suffix(".wav"), "--phrase", f.with_suffix(".json")], capture_output=True, text=True)
    if r.returncode or "line " in r.stderr: raise SystemExit(r.stderr + r.stdout)
    x = sf.read(f.with_suffix(".wav"))[0]; at = round((lead + (beats if loop else 0)) * 60 / bpm * SR); x = x[at:at + n]
    for s in (".wav", ".json", ".ichor"): f.with_suffix(s).unlink()
    return np.vstack([x, np.zeros((n - len(x), 2))])


def takes(text, *a, n=12, tag="t", **k):
    with ThreadPoolExecutor(6) as pool: return list(pool.map(lambda i: play(text, *a, take=i, tag=tag, **k), range(n)))


EDGES = [60, 120, 250, 500, 1000, 2000, 4000, 8000, 16000]
def bands(x):
    f, p = welch(x, SR, nperseg=8192, axis=0); p = p.sum(1); return np.array([10 * np.log10(p[(f >= a) & (f < b)].sum() * f[1] + 1e-15) for a, b in zip(EDGES, EDGES[1:])])
def mono_loss(x): m = x.mean(1); return float(10 * np.log10((m ** 2).mean() * 2 / (x ** 2).sum(1).mean()))
def gain(x, db): return x * 10 ** (db / 20)


def finish(x, lufs=-18.0, fade=0.5, up=None):
    """Both ends faded, equally loud, true peak below -1 dB. up: a gain in dB that is given, so that what the sides share stays equally loud to the sample"""
    y = x.copy(); f, g = int(0.006 * SR), int(fade * SR); y[:f] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; y[-g:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(1, g + 1) / g))[:, None]
    up = lufs - loud(y) if up is None else up; y = gain(y, up)
    if true_peak(y) > -1: raise SystemExit(f"true peak {true_peak(y):.2f} dB")
    return y, up


def first_difference(a, b):
    """Seconds until two files differ by more than -40 dB of their peak"""
    at = np.flatnonzero(np.abs(a - b).max(1) > 0.01 * np.abs(a).max()); return round(float(at[0]) / SR, 3) if len(at) else None


def below(x, y):
    """How far what differs lies below the whole, dB"""
    return round(float(10 * np.log10(((x - y) ** 2).mean() / ((x ** 2).mean() + (y ** 2).mean()) * 2)), 1)


def chance(name, rows, digits=1):
    """{side: [value of every take]} -> mean, lowest, highest, and how far two takes of one side lie apart"""
    r = lambda v: round(float(v), digits)
    return {"measure": name, "given": {s: r(v[0]) for s, v in rows.items()}, f"{len(next(iter(rows.values())))} takes: mean, lowest, highest": {s: [r(np.mean(v)), r(min(v)), r(max(v))] for s, v in rows.items()},
            "by chance between two takes of one side": {s: r(np.mean([abs(p - q) for i, p in enumerate(v) for q in v[i + 1:]])) for s, v in rows.items()}}


def deliver(out, files, pair, title, about, made_by="Plugins/Ichor, tools/synths/s17, Ichor 1.3.1 (release)", to="sound-design-lab, S17", made_of=None):
    """c.wav, a.wav, b.wav and takes.json with this one pair"""
    out.mkdir(parents=True, exist_ok=True); n = {len(x) for x in files.values()}
    if len(n) != 1: raise SystemExit(f"not equally long: {n}")
    if len(pair["settings_that_differ"]) != 1: raise SystemExit(f"more than one thing differs: {list(pair['settings_that_differ'])}")
    for s, x in files.items(): sf.write(out / f"{s}.wav", x, SR, subtype="PCM_24")
    y = {s: sf.read(out / f"{s}.wav")[0] for s in files}; sides = [s for s in "cab" if s in files]
    pair = {("from" if k == "from_" else k): v for k, v in pair.items()}; pair["sentences"] = {k.lower(): v for k, v in pair["sentences"].items()}
    pair["files"] = {s: dict(seconds=round(len(x) / SR, 2), lufs=round(loud(x), 2), true_peak_db=round(true_peak(x), 2), in_mono_lufs=round(loud(np.repeat(x.mean(1, keepdims=True), 2, 1)), 2), sha256=hashlib.sha256((out / f"{s}.wav").read_bytes()).hexdigest()) for s, x in ((s, y[s]) for s in sides)}
    pair["differs"] = {p + q: dict(from_s=first_difference(y[p], y[q]), below_the_whole_db=below(y[p], y[q])) for p, q in ("ca", "cb", "ab") if p in files and q in files}
    doc = dict(format="takes/1", made_by=made_by, **{"for": to}, title=title, about=about, **({"made_of": made_of} if made_of else {}), pairs=[pair]); (out / "takes.json").write_text(json.dumps(doc, indent=1, ensure_ascii=False) + "\n")
    for s in sides: print(s, pair["files"][s])
    print(pair["differs"])
