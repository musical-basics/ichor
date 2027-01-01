"""Reads and changes Ichor sounds inside Vessel projects: the sound of a track, the notes and knob moves that play it, and the way back. Standard library only."""
import base64, json, re, shutil, sys
from pathlib import Path
sys.dont_write_bytecode = True
QUARTER = 40320
LETTERS = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
VALUE = {c: i for i, c in enumerate(LETTERS)}


def unpack(text):
    """JUCE's own base64: the number of bytes, a point, then six bits a letter, the lowest first"""
    size, body = text.split(".", 1)
    bits = 0
    for i, c in enumerate(body): bits |= VALUE[c] << 6 * i
    return (bits & (1 << 8 * int(size)) - 1).to_bytes(int(size), "little")


def pack(data):
    bits, letters = int.from_bytes(data, "little"), (len(data) * 8 + 5) // 6
    return f"{len(data)}." + "".join(LETTERS[bits >> 6 * i & 63] for i in range(letters))


def _inside(state):
    raw = base64.b64decode(state); size = int.from_bytes(raw[4:8], "little")
    if raw[:4] != b"VC2!": raise SystemExit("this is not the state of a VST3 plugin in a JUCE host")
    return raw[:4], raw[8:8 + size], raw[8 + size:]


def patch_of(state):
    """The sound (its text) in a track's state. Behind the text JUCE keeps a few bytes of its own"""
    return unpack(re.search(rb"<IComponent>(.*?)</IComponent>", _inside(state)[1]).group(1).decode()).split(b"\0", 1)[0].decode()


def with_patch(state, text):
    """The same state with another sound in it"""
    head, xml, rest = _inside(state)
    def other(m):
        old = unpack(m.group(1).decode()); at = old.find(b"\0")
        return b"<IComponent>" + pack(text.encode() + (old[at:] if at >= 0 else b"")).encode() + b"</IComponent>"
    xml = re.sub(rb"<IComponent>(.*?)</IComponent>", other, xml); return base64.b64encode(head + len(xml).to_bytes(4, "little") + xml + rest).decode()


def hashed(name):
    """The number under which a VST3 host knows a parameter"""
    v = 0
    for c in name: v = (v * 31 + ord(c)) & 0xffffffff
    return str(v & 0x7fffffff)


class Project:
    """One .vessel folder"""
    def __init__(self, path):
        self.path = Path(path); self.data = json.loads((self.path / "project.json").read_text())

    def track(self, name):
        found = [t for t in self.data["tracks"] if t["name"] == name]
        if len(found) != 1: raise SystemExit(f"{self.path}: {len(found)} tracks are called '{name}'")
        return found[0]

    def sound(self, name): return patch_of(self.data["states"][self.track(name)["instrument"]["state"]])

    def bpm(self, tick=0):
        return [p[1] for p in self.data["tempo"]["points"] if p[0] <= tick][-1]

    def notes(self, name):
        """[(quarter, length, key, velocity 0..1)] of the whole song, in order"""
        out = []
        for c in self.track(name)["clips"]:
            if "midi" not in c or c.get("mute"): continue
            m = c["midi"]; start, length = c.get("start", 0), m.get("length", 1 << 60); inside = m.get("offset", 0)
            odd = set(m) - {"content", "length", "offset"}
            if odd: raise SystemExit(f"{name}: a clip with {odd}, which this program does not know")
            for n in self.data["contents"][m["content"]]["notes"]:
                if inside <= n[0] < inside + length: out.append(((start + n[0] - inside) / QUARTER, min(n[1], length - n[0]) / QUARTER, n[2], n[3] / 65535))
        return sorted(out)

    def moves(self, name, ids):
        """{id: function of the quarter} for the knobs of the instrument that are automated; ids: all ids it has"""
        t = self.track(name); known = {hashed(i): i for i in ids}; out = {}
        for a in t.get("automation", []):
            to = a.get("target", {})
            if to.get("kind") == "param" and to.get("slot") == t["instrument"]["id"]:
                if to["param"] not in known: raise SystemExit(f"{name}: unknown parameter {to}")
                out[known[to["param"]]] = [list(p) + [0, False][len(p) - 2:] if len(p) < 4 else p for p in a["points"]]
        return out

    def change(self, name, text=None, gain_db=0.0):
        t = self.track(name)
        if text is not None:
            s = with_patch(self.data["states"][t["instrument"]["state"]], text)
            assert patch_of(s) == text
            self.data["states"].append(s); t["instrument"]["state"] = len(self.data["states"]) - 1
        if gain_db: t["gainDb"] = round(t.get("gainDb", 0) + gain_db, 4)

    def save(self, path):
        path = Path(path)
        if path.exists(): raise SystemExit(f"{path} is there already")
        shutil.copytree(self.path, path); (path / "project.json").write_text(json.dumps(self.data, ensure_ascii=False, separators=(",", ":")))


def value_at(points, tick):
    """The value of an automation line, as Vessel plays it"""
    import math
    if tick <= points[0][0]: return points[0][1]
    for p, q in zip(points, points[1:]):
        if p[0] <= tick < q[0]:
            if p[3]: return p[1]
            x = (tick - p[0]) / (q[0] - p[0]); c = 6 * p[2]
            return p[1] + (q[1] - p[1]) * (x if abs(c) < 1e-6 else (math.exp(c * x) - 1) / (math.exp(c) - 1))
    return points[-1][1]
