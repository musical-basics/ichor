"""Tables and wishes for the sounds in sounds.py.

  run.py table SOUND [...]                       the table of a sound (kept in WORK until the sound, the passage or the measures change)
  run.py can SOUND [...]                         which wishes the table says are possible, before anything is tried
  run.py wish SOUND QUALITY AMOUNT [...]         the wish, rendered and judged on other takes than those it was found with

WORK: TANGENT_WORK, or the scratch folder of this lab's worker. ICHOR: the ichor_render to play with"""
import hashlib, json, os, pickle, sys, time
from pathlib import Path
sys.dont_write_bytecode = True
WORK = Path(os.environ.setdefault("TANGENT_WORK", "/private/tmp/claude-501/s/303675470610/scratchpad/claude/ichor/tangent")); WORK.mkdir(parents=True, exist_ok=True)
import numpy as np
import ichor, sounds
from tangent import qualities as Q, table as T

# what is asked when nothing else is said: three to four times the smallest change an ear can tell
AMOUNT = dict(weight=4, body=3.5, middle=3.5, edge=3.5, shine=4, air=6, width=5, strike=3.5, bite=5, hold=4, tail=6, roughness=5, dirt=5, density=1.75, movement=1.4, pulse=1.75, mouth=0.35, speed=0.4, vowel=0.28)


def amount(sound, quality, sign):
    a = AMOUNT[quality]; return sign * a * (abs(sound.base[sound.ids.index(quality)]) if Q.BY_ID[quality].relative else 1)


def open_sound(name):
    s = sounds.SOUNDS[name]; crew = T.Crew(ichor.make, sounds.passage(name)); return crew, T.Sound(crew, sounds.text(name), s["kind"])


def table(name, crew=None, sound=None):
    """The table, from WORK if nothing has changed since"""
    if crew is None: crew, sound = open_sound(name)
    p = sounds.passage(name); key = hashlib.sha256(repr((sounds.text(name), p.notes, sorted(p.moves.items()), p.bpm, p.from_, p.to, Q.EDITION, T.EDITION, ichor.RENDER, ichor.EDITION, sound.ids)).encode()).hexdigest()[:16]; f = WORK / f"{name}-{key}.pickle"
    if f.exists(): t = pickle.loads(f.read_bytes()); t.sound = sound; return crew, sound, t
    at = time.time(); t = sound.table(sound.text); t.seconds = time.time() - at; t.sound = None; f.write_bytes(pickle.dumps(t)); t.sound = sound; return crew, sound, t


def predicted(sound, t, quality, amount, lam=1.5, trust=0.2):
    """What the table says the wish would bring: (how much of it, the furthest anything else moves, in steps of the ear)"""
    row = sound.ids.index(quality); want = np.zeros(len(sound.ids)); want[row] = amount; free = np.array([i in Q.NOT_A_GUARD_FOR.get(quality, ()) for i in sound.ids]); weight = np.ones(len(want)); weight[row] = sound.room[row] / (abs(amount) * 0.12)
    i = t.smooth(sound.calm); ks = [t.knobs[x] for x in i]; d = T.solve(t.J[:, i], t.N[:, i], sound.room, want, free, np.array([max(k.low - k.at, -trust) for k in ks]), np.array([min(k.high - k.at, trust) for k in ks]), weight, lam); got = t.J[:, i] @ d; side = abs(got / sound.room); side[row] = 0; side[free] = 0
    return got[row] / amount, float(side.max()), sound.ids[int(side.argmax())], int((d != 0).sum())


def say_wish(name, sound, r, j):
    print(f"{name}: {r.quality} {j['got']:+.2f} (asked {r.amount:+.2f}, chance {j['chance']:.2f}): {('CLEAN' if j['whole'] else 'CLEAN, AS FAR AS IT GOES') if j['clean'] else 'NOT CLEAN'}; furthest beside it {j['worst'][1]} at {j['worst'][0]:.2f} of what may be{', ' + str(j['beside']) if j['beside'] else ''}; {len(r.knobs)} knobs, loudness before matching {j['loudness']:+.1f} dB", flush=True)


def main(a):
    if a[0] in ("table", "can"):
        for name in a[1:] or sounds.SOUNDS:
            crew, s, t = table(name); print(f"== {name}: {len(t.knobs)} knobs do something, {len(t.smooth())} of them smoothly; {getattr(t, 'seconds', 0):.0f} s; loudness {s.base[s.ids.index('loudness')]:.1f}", flush=True)
            if a[0] == "table": print("   " + ", ".join(f"{i} {b:.2f} (chance {c:.2f})" for i, b, c in list(zip(s.ids, s.base, s.chance))[:s.shown]))
            else:
                for q in s.ids[:s.shown]: print(f"   {q:10s}" + "   ".join("{}{:5.2f}: {:3.0f} % of it, beside it {:4.2f} {:16s} {:2d} knobs".format("+" if g > 0 else "", amount(s, q, g), 100 * p[0], p[1], p[2], p[3]) for g in (-1, 1) for p in [predicted(s, t, q, amount(s, q, g))]), flush=True)
            crew.close()
    elif a[0] == "wish":
        name = a[1]; crew, s, t = table(name)
        for q, x in zip(a[2::2], a[3::2]): r = T.wish(s, q, float(x), first=t, say=None); say_wish(name, s, r, T.judge(s, r.text, q, float(x)))
        crew.close()
    else: raise SystemExit(__doc__)


if __name__ == "__main__": main(sys.argv[1:])
