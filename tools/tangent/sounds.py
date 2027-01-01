"""The sounds Lionel has taken, each where it was taken: the item and side in Labs/storage/open-in-vessel, the track, the bars, and whether it is a growl"""
import json, subprocess, sys
from pathlib import Path
sys.dont_write_bytecode = True
import ichor, vessel
OUTER = Path(__file__).resolve().parents[4]; ITEMS = OUTER / "Labs/storage/open-in-vessel"
sys.path.insert(0, str(OUTER / "Labs/Sound-Design-Lab"))

SOUNDS = {
    "kite-crowd": dict(item="S19.1", side="B", track="Lead", bars=(5, 10), kind="tone", what="the soaring string lead"),
    "golden-hour": dict(item="L61.1", side="A", track="Golden Hour", bars=(1, 7), kind="tone", what="Lionel's chords, alone at the beginning of the song"),
    "struck-flint": dict(item="L61.6", side="C", track="Plucks", bars=(17, 21), kind="tone", what="the plucks"),
    "cold-stairwell": dict(item="L55.1", side="C", track="Figure", bars=(17, 23), kind="tone", what="the figure of the small piece"),
    "loose-latch": dict(item="L54.1", side="A", track="Figure", bars=(6, 12), kind="tone", what="the figure of the trap beat"),
    "rusted-hinge": dict(item="L53.1", side="A", track="Growl, Rusted Hinge", bars=(1, 7), kind="growl", what="the growl of the eight-bar drop"),
    "robot": dict(item="L56.1", side="A", track="Growl 2", bars=(61, 67), kind="growl", what="the robot that has the hook of the second drop"),
    "yard-dog": dict(item="S17.7", side="C", track="Growl", bars=(3, 9), kind="growl", what="the growl under the horn and the voice"),
    "banked-coals": dict(item="S17.2", side="C", track="Chords", bars=(3, 8), kind="tone", what="the chords under the trumpet"),
    "bed-of-air": dict(item="S19.2", side="C", track="Wind", bars=(1, 4), kind="tone", what="the wind under the slow tune"),
    "hot-floor": dict(item="L54.1", side="A", track="Sub", bars=(3, 9), kind="tone", what="the sub of the trap beat"),
}
_ids = None


def ids():
    global _ids
    if _ids is None: _ids = [r.split()[0] for r in subprocess.run([ichor.RENDER, "--params"], capture_output=True, text=True, check=True).stdout.splitlines() if r.strip()]
    return _ids


def project(name):
    s = SOUNDS[name]; o = json.loads((ITEMS / s["item"] / "open.json").read_text()); return vessel.Project(ITEMS / s["item"] / o["sides"][s["side"]]["project"])


def passage(name, bars=None):
    s = SOUNDS[name]; return ichor.Passage.of(project(name), s["track"], bars or s["bars"], ids())


def text(name): return project(name).sound(SOUNDS[name]["track"])
