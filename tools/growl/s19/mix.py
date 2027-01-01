"""S19, pair 3: two whole drops. A new beat by Talos, a new growl with a phrase of its own, and a sine that follows it.

python3 mix.py             -> Labs/storage/sound-tests/s19/3-new-drop/: a.wav, b.wav (every growl over the beat it suits), a2.wav, b2.wav (the other two ways round), takes.json; the growls and subs alone in source/ichor/"""
import os, warnings
from phrases import *
OUT = HERE.parents[4] / "Labs/storage/sound-tests/s19/3-new-drop"; SUB = (HERE.parent / "pairs/sub.ichor").read_text(); TONGUE = (HERE.parents[2] / "Presets/Factory/Bass/steel-tongue.ichor").read_text()
GROWL_LU, SUB_LU = -0.6, -1.6                  # against the drums, after the ducking: the balance of the three drops of S8 (growl -0.3 to -0.8, sub -0.9 to -2.8)
N = 311351


def sine(hits):
    """The same hits an octave down where the growl jumps up, ending 24 ms before the next one"""
    notes = []
    for i, (s, l, k, _) in enumerate(hits):
        nxt = hits[i + 1][0] if i + 1 < len(hits) else LOOP; notes.append((k - 12 if k > 36 else k, s, min(l, nxt - s - .06), .95))
    return play(setting(SUB, global__volume=-3), notes, BPM, LOOP, tag="sub")


def duck(strokes, depth, hold, release):
    """A gain for every sample of the loop: down by depth dB within 2 ms of a stroke, held, and back. The loop goes round."""
    t = np.arange(N) / SR; g = np.zeros(N)
    for q, ms in strokes:
        d = (t - q * Q) % (N / SR); h = ms / 1000 if hold is None else hold; g = np.minimum(g, depth * np.where(d < .002, d / .002, np.where(d < h, 1, np.clip(1 - (d - h) / release, 0, 1))))
    return 10 ** (g / 20)[:, None]


def beat(name):
    d = OUT / "source" / name; t = json.loads((d / "times.json").read_text()); return sf.read(d / "drums.wav")[0], [(k["quarter"], k["low_F_12_dB_down_after_ms"]) for k in t["kick"]], [(q, 0) for q, _ in t["snare"]]


def lay(drums, kick, snare, g, s):
    """growl and sub ducked, and their gains against the drums. Loudness over three rounds, because it is a loop"""
    l = lambda x: loud(np.tile(x, (3, 1))); g = g[:N] * duck(kick, -6, .03, .07) * duck(snare, -4.5, .03, .09); s = s[:N] * duck(kick, -18, None, .07)
    return g, s, l(drums) + GROWL_LU - l(g), l(drums) + SUB_LU - l(s)


def features(x, hits):
    """The lab's measures of a growl, the growl alone"""
    os.environ.setdefault("LAB_WORK", str(WORK / "lab")); os.environ.setdefault("LAB_SCRATCH", str(WORK / "lab")); sys.path.insert(0, str(HERE.parents[4] / "Labs/Sound-Design-Lab"))
    from lab import growls
    with warnings.catch_warnings(), np.errstate(all="ignore"):
        warnings.simplefilter("ignore"); return growls.features(x.T.copy(), dict(bpm=BPM, notes=[dict(start=s, length=l) for s, l, *_ in hits]), [0, 2, 4, 6, 8, 10, 12, 14])


def main(n=6):
    sound = {"rusted-hinge": ((HERE / "rusted-hinge.ichor").read_text(), HINGE), "ratchet-wheel": ((HERE / "ratchet-wheel.ichor").read_text(), RATCHET)}; (OUT / "source/ichor").mkdir(exist_ok=True)
    with ThreadPoolExecutor(6) as pool: tries = {g: list(pool.map(lambda i: growl(text, hits, i, g), range(n))) for g, (text, hits) in sound.items()}; tongue = {g: play(TONGUE, [(k, s, l, .95) for s, l, k, _ in hits], BPM, LOOP, tag="tongue") for g, (_, hits) in sound.items()}
    end = np.ones((N, 1)); end[-144:, 0] = .5 + .5 * np.cos(np.pi * np.arange(1, 145) / 144); files, gains, quiet = {}, {}, {}                    # 3 ms at the end, so that the loop can also be played once
    for name, (b, g) in dict(a=("wide-steps", "rusted-hinge"), b=("turning-wheel", "ratchet-wheel"), a2=("turning-wheel", "rusted-hinge"), b2=("wide-steps", "ratchet-wheel")).items():
        d, kick, snare = beat(b); s = sine(sound[g][1]); x, y, up, down = lay(d, kick, snare, tries[g][0], s); music = gain(x, up) + gain(y, down); m = d + music; gains[name] = -18 - loud(m); files[name] = gain(m, gains[name]) * end
        windows = json.loads((OUT / "source" / b / "times.json").read_text())["growl silent"]; full = np.sqrt((music ** 2).mean()); quiet[name] = round(20 * np.log10(max(np.sqrt((music[int((p * Q + .03) * SR):int(q * Q * SR)] ** 2).mean()) for p, q in windows) / full + 1e-9), 1)
        if name in "ab": [sf.write(OUT / f"source/ichor/{f}.wav", gain(z[:N], v), SR, subtype="PCM_24") for f, z, v in ((g, tries[g][0], up), (f"sub-{g}", s, down))]
        if true_peak(files[name]) > -1: raise SystemExit(name + ": peak")
    for s in ("a2", "b2"): sf.write(OUT / f"{s}.wav", files[s], SR, subtype="PCM_24"); print(s, "lufs %.2f" % loud(files[s]), "peak %.1f" % true_peak(files[s]))
    f = {s: [features(x, sound[g][1]) for x in tries[g]] for s, g in dict(a="rusted-hinge", b="ratchet-wheel").items()}; ref = {s: features(tongue[g], sound[g][1]) for s, g in dict(a="rusted-hinge", b="ratchet-wheel").items()}
    found = chance("how far the average spectrum of one hit lies from that of the next, dB, the growl alone", {s: [q["note_to_note_db"] for q in v] for s, v in f.items()}, 2)
    found["more of the growl alone, mean of the takes; in brackets Steel Tongue with the same notes"] = {w: {s: f"{np.mean([q[k] for q in v]):.{r}f} ({ref[s][k]:.{r}f})" for s, v in f.items()} for k, w, r in (("note_to_note_db", "one hit against the next, dB", 1), ("opening_ms", "the mouth is open after, ms", 0), ("opening_oct", "how far it opens, octaves", 1), ("moves_per_beat", "turns of the brightness for each quarter of sound", 1), ("rough_db", "between the overtones against the overtones, dB", 1), ("bright_hz", "spectral centre, Hz", 0))}
    found["growl and sub in the loudest of the silent windows against the whole of them, dB"] = quiet; where = lambda hits: [[round(s * Q, 2), round((s + l) * Q, 2)] for s, l, *_ in hits]
    deliver(OUT, {s: files[s] for s in "ab"}, dict(
        pair=3, show="Two drops for a growl, 148 BPM, F minor, half-time.", asks="which drop carries a growl", slot="growl", role="lead", section="train", context="half-time drop with a growl, 148", a="a.wav", b="b.wav",
        sentences=dict(A="A: the drums go in straight sixteenths, and the growl says one word on every hit. Short hits stay half shut, two roll, and the last long one tears open.", B="B: the drums go in triplets, and the growl gallops with them. It falls shut after every blow and runs down once like a ratchet."),
        question="Which drop works better?", listen="Everything but the snare and its hall differs: kick, hats and answers, the sound of the growl, its notes and its rhythm.", ways=dict(a="growl drop in sixteenths, a growl that talks", b="growl drop in triplets, a growl that gallops"),
        one_part="the whole drop", settings_that_differ={"the whole drop": dict(a="Wide Steps with rusted-hinge.ichor and its phrase", b="Turning Wheel with ratchet-wheel.ichor and its phrase")},
        matched={"growl against the drums, LU": GROWL_LU, "sub against the drums, LU": SUB_LU, "gain of the whole to -18 LUFS, dB": {s: round(v, 2) for s, v in gains.items()}}, same="tempo, key, bars, the snare on three with its hall, the sounds of the drums that play on both, the silent windows, the balance of drums, growl and sub",
        places=[[0, 2.16], [4.86, 6.08]], first_moment="0.0 s", hits={s: where(sound[g][1]) for s, g in dict(a="rusted-hinge", b="ratchet-wheel").items()}, beside=dict(a2="a2.wav: the growl of A over the beat of B", b2="b2.wav: the growl of B over the beat of A"), measured=found, slider=False, together=False, seed="fixed beforehand: the first take"),
        "Two new growl drops", "New beats by the Talos worker, new riddim growls by the Ichor worker. 6.5 s, loops, 48 kHz, 24 bit, both at -18 LUFS with the sub. a2.wav and b2.wav are the other two ways round and not for the page. source/ichor/ has the growls and subs alone at the level of the mix, before the ducking.",
        "Plugins/Ichor, tools/growl/s19, Ichor 1.3.1 (release); the beats by Plugins/Talos, tools/listen/new_drop", "sound-design-lab, S19", made_of=dict(beats=["wide-steps", "turning-wheel"], growls=["rusted-hinge", "ratchet-wheel"], tunes=[]))
    print(json.dumps(found, indent=1, ensure_ascii=False))


if __name__ == "__main__": main()
