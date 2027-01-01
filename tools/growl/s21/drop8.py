"""S21: the drop of S19.3 A (Wide Steps with Rusted Hinge) in eight bars. Bars 1 to 4 stay as Lionel took them, bars 5 to 8 are a development of them and no new idea.

python3 drop8.py           -> Labs/storage/sound-tests/s21/drop-8-bars/: c.wav, a.wav, b.wav, takes.json; growls and subs alone in source/ichor/
c: the four bars twice. a: the same words climb, and what lasts gets longer. b: every long word is halved, and the second half answers an octave higher."""
import sys
from pathlib import Path
sys.dont_write_bytecode = True; sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "s19"))
import mix as M
from mix import *
OUT8 = HERE.parents[4] / "Labs/storage/sound-tests/s21/drop-8-bars"; BB, C2 = 34, 36; HALF, WHOLE = 311351, 622703; BARS4 = OUT / "source/wide-steps"; BARS8 = OUT8 / "source/wide-steps-8"
# WHEEL opens the mouth, TEAR sharpens; together above about 1.2 the band leaves the growl behind and it gets darker again (measured), so here the mouth grows and TEAR stays small
END = [(28, .64, F, dict(TEAR=.35, WHEEL=.4, CHATTER=[(0, .2), (1, 1)])), (28 + 2 * T, .64, F + 12, dict(TEAR=.35, WHEEL=1, CHATTER=1, SPEED=[(0, .2), (1, 1)]))]          # the long one of bar 4 in two steps, the second an octave higher; then nothing until the drop begins again
HIGHER = [
    (16, .95, F, {}), (17.25, .3, F, dict(SHUT=.7)), (18.75, .22, F, dict(SHUT=.5)), (19, .7, AB, dict(TEAR=.3, WHEEL=.35)),
    (20, .7, F, dict(CHATTER=1)), (21, .3, F + 12, dict(FALL=.5, METAL=.6)), (22.5, .22, F, dict(SHUT=.7)), (22.75, .22, F, dict(SHUT=.4)), (23, .82, BB, dict(TEAR=.35, WHEEL=.65)),
    (24, .95, F, dict(TEAR=.3, WHEEL=.2)), (25.25, .38, F, dict(CHATTER=1, SPEED=1, TEAR=.4)), (26.75, .22, F, dict(SHUT=.5)), (27, .94, C2, dict(TEAR=.35, WHEEL=[(0, .7), (1, 1)])), *END]
UP = dict(TEAR=.3, WHEEL=.9, CHATTER=0)          # the answer: an octave higher, the mouth wide open, no chatter
ANSWERS = [
    (16, .46, F, {}), (16.5, .45, F + 12, UP), (17.25, .3, F, dict(SHUT=.7)), (18.75, .22, F, dict(SHUT=.5)), (19, .34, GB, {}), (19 + 3 / 8, .32, GB + 12, UP),
    (20, .34, F, dict(CHATTER=1)), (20 + 3 / 8, .32, F + 12, dict(UP, CHATTER=1, SPEED=.5)), (21, .3, F + 12, dict(FALL=.5, METAL=.6)), (22.5, .22, F, dict(SHUT=.7)), (22.75, .22, F, dict(SHUT=.4)), (23, .34, AB, {}), (23 + 3 / 8, .32, AB + 12, UP),
    (24, .46, F, {}), (24.5, .45, F + 12, UP), (25.25, .38, F, dict(CHATTER=1, SPEED=1, TEAR=.4)), (26.75, .22, F, dict(SHUT=.5)), (27, .46, GB, {}), (27.5, .45, GB + 12, dict(UP, WHEEL=1)), *END]          # the answer on 27.5 comes with the kick


def even(hits):
    """An open mouth costs up to 2 dB; the same hits get them back"""
    top = lambda v: max(q for _, q in v) if isinstance(v, list) else v
    return [(s - .03, "fx.util.gain", -5 + 2 * top(g.get("WHEEL", 0))) for s, _, _, g in hits if s >= 16] + [(31.5, "fx.util.gain", -5)]


def sine8(hits):
    notes = []
    for i, (s, l, k, _) in enumerate(hits):
        nxt = hits[i + 1][0] if i + 1 < len(hits) else 32; notes.append((k - 12 if k > 36 else k, s, min(l, nxt - s - .06), .95))
    return play(setting(SUB, global__volume=-3), notes, BPM, 32, tag="sub8")


def beat8(d):
    t = json.loads((d / "times.json").read_text()); return sf.read(d / "drums.wav")[0], [(k["quarter"], k["low_F_12_dB_down_after_ms"]) for k in t["kick"]], [(q, 0) for q, _ in t["snare"]], t["growl silent"]


def main(n=6):
    sound = (HERE / "rusted-hinge.ichor").read_text(); d4, k4, s4, _ = beat8(BARS4); d8, k8, s8, silent = beat8(BARS8); print("the first four bars of the drums against those of S19.3, dB", round(10 * np.log10(((d8[24000:HALF] - d4[24000:HALF]) ** 2).mean() / (d4[24000:HALF] ** 2).mean() + 1e-15), 1))
    M.N = HALF; _, _, up, down = lay(d4, k4, s4, growl(sound, HINGE, tag="was"), sine(HINGE)); whole = sf.read(OUT / "a.wav")[0]                                     # the faders of S19.3 A
    M.N = WHOLE; files, alone, tries = {}, {}, {}
    for s, second in dict(a=HIGHER, b=ANSWERS).items():
        hits = HINGE + second
        for h in hits:
            if any(h[0] < q - 1e-6 and h[0] + h[1] > p + 1e-3 for p, q in silent): raise SystemExit(f"{s}: the hit on {h[0]} stands in a silent window")
        with ThreadPoolExecutor(6) as pool: tries[s] = list(pool.map(lambda i: play(sound, [(k, q, l, .95) for q, l, k, _ in hits], BPM, 32, take=i, tag="d8" + s, moves=sorted(moves(sound, hits) + even(hits), key=lambda m: m[0])), range(n)))
        g, y = tries[s][0][:WHOLE].copy(), sine8(hits)[:WHOLE]; g[:HALF] = tries["a"][0][:HALF]; # bars 1 to 4 are one and the same take; the growl is silent where the halves meet
        alone[s] = (gain(g, up), gain(y, down)); files[s] = d8 + alone[s][0] * duck(k8, -6, .03, .07) * duck(s8, -4.5, .03, .09) + alone[s][1] * duck(k8, -18, None, .07)
    if np.abs(files["a"][:HALF - 200] - files["b"][:HALF - 200]).max() > 1e-9: raise SystemExit("the first halves differ")
    files["c"] = files["a"].copy(); M.N = HALF; g, y = alone["a"][0][:HALF], alone["a"][1][:HALF]; files["c"][HALF:HALF * 2] = d4 + g * duck(k4, -6, .03, .07) * duck(s4, -4.5, .03, .09) + y * duck(k4, -18, None, .07); files["c"][HALF * 2:] = 0
    level = -18 - loud(files["c"]); end = np.ones((WHOLE, 1)); end[-144:, 0] = .5 + .5 * np.cos(np.pi * np.arange(1, 145) / 144); files = {s: gain(x, level) * end for s, x in files.items()}
    (OUT8 / "source/ichor").mkdir(parents=True, exist_ok=True); [sf.write(OUT8 / f"source/ichor/{w}-{s}.wav", z, SR, subtype="PCM_24") for s, v in alone.items() for w, z in zip(("growl", "sub"), v)]
    bar = lambda x, i: x[round(4 * i * Q * SR):round(4 * (i + 1) * Q * SR)]; high = lambda x: 10 * np.log10(sum(10 ** (b / 10) for b in bands(x)[5:]) / sum(10 ** (b / 10) for b in bands(x)))
    rows = {"c": [[high(bar(x, i % 4)) for i in range(8)] for x in tries["a"]], **{s: [[high(bar(x, i)) for i in range(8)] for x in v] for s, v in tries.items()}}
    found = chance("share of the growl above 2 kHz in bars 5 to 8, dB, the growl alone", {s: [np.mean(r[4:]) for r in v] for s, v in rows.items()}); found["bar by bar, mean of the takes"] = {s: [round(float(q), 1) for q in np.mean(v, 0)] for s, v in rows.items()}
    found["hits in bars 5 to 8"] = dict(c=len(HINGE), a=len(HIGHER), b=len(ANSWERS)); found["loudness of bars 5 to 8 against bars 1 to 4, whole file, dB"] = {s: round(loud(x[HALF:]) - loud(x[:HALF]), 1) for s, x in files.items()}; found["the taken file against bars 1 to 4 here, loudness, dB"] = round(loud(files["c"][:HALF]) - loud(whole), 2)
    where = lambda hits: [[round(s * Q, 2), round((s + l) * Q, 2)] for s, l, *_ in hits]
    deliver(OUT8, {s: files[s] for s in "cab"}, dict(
        pair=1, show="A growl leads a half-time drop of eight bars, 148 BPM, F minor.", asks="how a growl phrase goes on", slot="growl", role="lead", section="train", context="half-time drop with a growl, eight bars, 148", c="c.wav", a="a.wav", b="b.wav",
        sentences=dict(C="C: the four bars you took in S19, twice.", A="A: the second time the long words climb, step by step, the mouth opens wider each time, and each lasts a little longer. The last bar jumps up, rolls and stops.", B="B: the second time every long word is cut in two, and the second half answers an octave higher. The last bar is that of A."),
        question="Which second half works best?", listen="The first four bars are the same on all sides. Listen from 6.5 s on.", ways=dict(c="growl phrase, the same four bars again", a="growl phrase, the repeat climbs and its long notes grow", b="growl phrase, the repeat answers itself an octave higher"),
        one_part="bars 5 to 8", settings_that_differ={"bars 5 to 8": dict(c="bars 1 to 4 once more, growl, sub and drums", a="HIGHER in drop8.py, and bars 5 to 8 of the beat in eight bars", b="ANSWERS in drop8.py, and bars 5 to 8 of the beat in eight bars")},
        matched={"growl and sub": "the faders of S19.3 A", "gain of the whole, one for all, C at -18 LUFS, dB": round(level, 2)}, same="bars 1 to 4, the sound of the growl, the balance; A and B have the same drums", places=[[6.49, 9.73], [9.73, 12.0]], first_moment="6.49 s, bar 5",
        hits={s: where(HINGE + v) for s, v in dict(c=[(q + 16, l, k, m) for q, l, k, m in HINGE], a=HIGHER, b=ANSWERS).items()}, measured=found, slider=False, together=False, seed="fixed beforehand: the first take", from_="S19.3, A"),
        "The growl drop in eight bars", "Wide Steps with Rusted Hinge, as taken in S19.3, and two ways on. 13.0 s, a loop, 48 kHz, 24 bit, one gain for all files. source/ichor/ has the growls and subs alone at the level of the mix, before the ducking.",
        "Plugins/Ichor, tools/growl/s21, Ichor 1.3.1 (release); the beat by Plugins/Talos", "sound-design-lab, S21", made_of=dict(beats=["wide-steps"], growls=["rusted-hinge"], tunes=[]))
    print(json.dumps(found, indent=1, ensure_ascii=False))


if __name__ == "__main__": main()
