"""Ichor for the tangent tool (Labs/Sound-Design-Lab/tangent): plays one sound with the notes of a song, as often as asked, with any knobs moved.

A knob is a parameter that turns smoothly, or the amount of a route of the matrix ("lfo1 -> osc1.var"). Positions: 0..1 of a parameter's travel, -1..1 of an amount."""
import json, os, re, struct, subprocess, sys, tempfile
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import vessel
RENDER = os.environ.get("ICHOR", "/private/tmp/claude-501/s/303675470610/scratchpad/claude/ichor/r140/new.arm64")          # ichor_render of release 1.4.0
RATE = 48000
EDITION = 2                        # one more whenever the same sound has other knobs: tables that were kept are then made anew
NEVER = re.compile(r"^(global\.|arp\.|voice\.|amt\d)|\.(octave|semi|semis|fine|coarse|cents|transpose|phase|rand|key|keytrack)$|pitch|glide|bend|poly|tune")          # what changes the tune, the loudness or the way of playing


class Passage:
    """Some bars of a song, as one track plays them: notes [(quarter, length, key, velocity)], moves {id: points}, from_ and to in quarters. The sound is heard from `from_`; what rings there began earlier."""
    def __init__(self, notes, moves, bpm, from_, to, before=8.0):
        self.bpm, self.from_, self.to, self.before = bpm, from_, to, min(before, from_)
        self.moves = moves; self.notes = [n for n in notes if from_ - self.before <= n[0] < to or n[0] < from_ - self.before < n[0] + n[1]]

    @classmethod
    def of(cls, project, track, bars, ids, beats=4):
        a, b = (beats * (x - 1) for x in bars)
        return cls(project.notes(track), project.moves(track, ids), project.bpm(a * vessel.QUARTER), a, b)

    @property
    def seconds(self): return (self.to - self.from_) * 60 / self.bpm

    def heard(self):
        """The notes inside, in seconds from the beginning: [(on, off, key, velocity)]"""
        q = 60 / self.bpm
        return [((a - self.from_) * q, (min(a + l, self.to) - self.from_) * q, k, v) for a, l, k, v in self.notes if a >= self.from_ - 0.01]

    def phrase(self, take, tail):
        """For ichor_render. Every take begins at another place of the song, where whatever runs freely stands elsewhere"""
        by = 1.0 + 3 * take - (self.from_ - self.before); q = 60 / self.bpm; end = self.to
        notes = [dict(note=int(k), start=round(max(a, self.from_ - self.before) + by, 6), length=round(min(l, end - a), 6), vel=round(v, 5)) for a, l, k, v in self.notes]
        moves = []
        for i, p in self.moves.items():
            last, t = None, self.from_ - self.before
            while t < end:
                v = round(vessel.value_at(p, t * vessel.QUARTER), 5)
                if v != last: moves.append(dict(at=round(max(t + by, 0), 5), id=i, pos=v)); last = v
                t += 1 / 32
        last = max(n["start"] + n["length"] for n in notes)
        return dict(bpm=self.bpm, unit="beats", tail=round(max(0, (end + by - last) * q) + tail, 4), notes=notes, moves=moves), round((by + self.from_) * q * RATE)


ROUTE = re.compile(r"^(mod(\d*) = .*? : )(-?[\d.eE+-]+)(.*)$")


def routes(text):
    """The lines of the matrix with an amount: [(number of the line, what stands before the amount, the amount, what stands behind it, its place in the matrix)]. "mod = " takes the next free place, "mod3 = " the third"""
    out, taken = [], set()
    for i, r in enumerate(text.splitlines()):
        m = ROUTE.match(r)
        if m: place = int(m[2]) if m[2] else next(k for k in range(1, 99) if k not in taken); taken.add(place); out.append((i, m[1], float(m[3]), m[4], place))
    return out


class Knob:
    def __init__(self, id, name, at, low, high, shown=""): self.id, self.name, self.at, self.low, self.high, self.shown = id, name, at, low, high, shown


def make(text, passage, tail=0.8): return Ichor(text, passage, tail)


class Ichor:
    """One sound in one passage, open for jobs: one program for every take, started when it is first asked for"""
    def __init__(self, text, passage, tail=0.8):
        self.text, self.passage, self.tail = text, passage, tail; self.dir = tempfile.TemporaryDirectory(prefix="tangent-", dir=os.environ.get("TANGENT_WORK")); (Path(self.dir.name) / "sound.ichor").write_text(text)
        self.open, self.starts = {}, {}; self.table = {}; self._program(0)
        self.slots = {f"route{n}": f"amt{place}" for n, *_, place in routes(text)}
        for n, _, amount, *_ in routes(text):
            if abs(self.table[self.slots[f"route{n}"]]["at"] - (amount + 1) / 2) > 1e-4: raise RuntimeError(f"line {n}: the matrix is counted in another way")

    def _program(self, take):
        if take in self.open: return self.open[take]
        d = Path(self.dir.name); said = open(d / f"{take}.txt", "w"); p = subprocess.Popen(["nice", "-n", "5", RENDER, "--serve", str(d / "sound.ichor"), "--phrase", str(self._phrase(d, take))], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=said); said.close(); table = {}
        while (row := p.stdout.readline().decode().rstrip("\n")):
            a = row.split("\t"); table[a[0]] = dict(at=float(a[1]), stepped=a[2] == "1", name=a[4], value=a[5])
        if not table: raise RuntimeError((d / f"{take}.txt").read_text())
        self.table = table; self.open[take] = p; return p

    def heard(self): return self.passage.heard()

    @property
    def samples(self): return round((self.passage.seconds + self.tail) * RATE)

    def _phrase(self, d, take):
        ph, at = self.passage.phrase(take, self.tail); self.starts[take] = at
        for m in ph["moves"]: m["value"] = self.plain(m["id"], m.pop("pos"))
        (d / f"{take}.json").write_text(json.dumps(ph)); return d / f"{take}.json"

    @staticmethod
    def plain(id, pos):
        """The value of an automated knob at a position; the macros and the few others used in the songs go from 0 to 1 as they are"""
        if id.startswith("macro") or id == "wheel": return pos
        if id == "fx.util.gain": return Ichor.value_of(id, pos)
        raise SystemExit(f"{id} is automated, and this program does not know its values")

    _values = {}
    @staticmethod
    def value_of(id, pos):
        if not Ichor._values:
            with tempfile.TemporaryDirectory() as d:
                f = Path(d) / "x.ichor"; f.write_text("ichor 1\nname = x\n")
                p = subprocess.Popen([RENDER, "--serve", str(f), "--seq", "60@0:0.1"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
                while p.stdout.readline().strip(): pass
                grid = np.linspace(0, 1, 1001); Ichor._values[id] = []
                for g in grid: p.stdin.write(f"text {id} {g:.6f}\n".encode()); p.stdin.flush(); Ichor._values[id].append(float(p.stdout.readline().decode().split(" = ")[1].split()[0]))
                p.stdin.close(); p.wait()
        if id not in Ichor._values: raise SystemExit(f"{id}: only one automated knob of this kind is known")
        return round(float(np.interp(pos, np.linspace(0, 1, 1001), Ichor._values[id])), 5)

    def knobs(self):
        """What may be turned: smooth, not automated, not part of the tune"""
        out = [Knob(i, k["name"], k["at"], 0.0, 1.0, k["value"]) for i, k in self.table.items() if not k["stepped"] and not NEVER.search(i) and i not in self.passage.moves]
        for n, head, amount, rest, _ in routes(self.text):
            if re.search(r"-> (global\.(volume|pitch|fine|pan)|\S*(pitch|fine|semi|octave))", head): continue
            out.append(Knob(f"route{n}", head.split(" = ", 1)[1][:-3] + rest.replace(" aux=", " by "), amount, -1.0 if amount < 0 else 0.0, 0.0 if amount < 0 else 1.0, f"{amount:+.3g}"))
        return out

    def line(self, id, pos):
        p = self.open[0]; p.stdin.write(f"text {id} {pos:.7f}\n".encode()); p.stdin.flush(); return p.stdout.readline().decode().strip()

    def with_knobs(self, to):
        """The text of this sound with some knobs at other positions"""
        rows = self.text.splitlines(); new = []
        for id, pos in to.items():
            if id.startswith("route"):
                n = int(id[5:]); m = ROUTE.match(rows[n]); rows[n] = f"{m[1]}{pos:.5g}{m[4]}"; continue
            row = self.line(id, pos); at = [i for i, r in enumerate(rows) if r.startswith(id + " =")]
            if at: rows[at[-1]] = row
            else: new.append(row)
        return "\n".join(rows + new) + "\n"

    def render(self, to=None, take=0):
        """The passage with knobs at other positions, samples x 2"""
        job = "render"
        for id, pos in (to or {}).items():
            if id.startswith("route"): id, pos = self.slots[id], (pos + 1) / 2
            job += f"\t@{id} {pos:.7f}"
        p = self._program(take); p.stdin.write((job + "\n").encode()); p.stdin.flush(); head = p.stdout.read(4)
        if len(head) < 4: raise RuntimeError((Path(self.dir.name) / f"{take}.txt").read_text())
        x = np.frombuffer(p.stdout.read(struct.unpack("<i", head)[0] * 8), "<f4").reshape(-1, 2); at = self.starts[take]; y = x[at:at + self.samples]
        return np.vstack([y, np.zeros((self.samples - len(y), 2), y.dtype)]) if len(y) < self.samples else y

    def close(self):
        for p in self.open.values(): p.stdin.close(); p.wait(); p.stdout.close()
        self.open = {}; self.dir.cleanup()
