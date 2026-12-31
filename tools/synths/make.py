#!/usr/bin/env python3
"""Synth sounds that are not growls, each in its place in a piece: makes demos/synths-1 (four places, sides C, A, B, and spec.json).   python make.py [OUT]

C is the present state, A and B are the sounds beside this file. In every place one track changes and nothing else; the changed track is equally loud on all sides (K-weighted, over the bars in which it plays), and so are the finished files.
  1 the pad under the robot in the break of First Sketch, bars 17 to 20 and the beginning of the drop. All three pads are 6 dB louder than in the song, as in O2.2
  2 the sub of the first drop, bars 9 to 13. C is a pure sine already, so nothing can be cleaner; A is 4 dB stronger than C at the bottom on purpose (deeper), B as loud as C. Only the finished files are equally loud here
  3 the lead over the half-time drop of C4.1 (its side A, tune t26, taken apart into its parts by rounds/r004 of the Composition Lab)
  4 a pulse in the second build, bars 49 to 52 and the beginning of the drop; without it on side C
The song is built by Songs/first-sketch/whole/build.py (commit 9e02853) out of the song worker's recordings (SONG_WORK) with --break-strings ichor, and rendered by Vessel (SONG_WORK/v030) with the installed plugins. Nothing of others is changed; everything is written to SYN_WORK.
STEMS_D is a folder with variant-bass, -brass, -run, -drums and -lead.wav of place d of that round, one loop each: stems_d.py writes it. ICHOR is an ichor_render."""
import base64, copy, glob, hashlib, json, os, re, shutil, subprocess, sys
from fractions import Fraction as F
from pathlib import Path
sys.dont_write_bytecode = True
import numpy as np
import soundfile as sf
from scipy.signal import lfilter, resample_poly

HERE = Path(__file__).resolve().parent; MUSIC = HERE.parents[3]; SCRATCH = "/private/tmp/claude-501/s/303675470610/scratchpad/claude"
SONG = Path(os.environ.get("SONG_WORK", SCRATCH + "/song")); WORK = Path(os.environ.get("SYN_WORK", SCRATCH + "/ichor/syn/make")); STEMS_D = Path(os.environ.get("STEMS_D", SCRATCH + "/ichor/syn/d")); ICHOR = os.environ.get("ICHOR", SCRATCH + "/ichor/r131/r131.arm64")
# The song as it was in L37 (v0.2), whatever its worker is doing to it at the moment: its folder at one commit, in our own scratch
COMMIT, CODE = "9e02853", WORK / "song-9e02853"
if not (CODE / "Songs").exists():
    (CODE / "Songs").mkdir(parents=True); tar = subprocess.run(["git", "-C", str(MUSIC / "Songs"), "archive", COMMIT, "first-sketch/whole"], capture_output=True, check=True).stdout; subprocess.run(["tar", "-x", "-C", str(CODE / "Songs")], input=tar, check=True)
    for f in (MUSIC / "Songs/first-sketch").iterdir():                                      # the takes with their recordings, which are not in git
        if f.name != "whole": (CODE / "Songs/first-sketch" / f.name).symlink_to(f)
    for name in ("Labs", "Plugins", "Vessel"): (CODE / name).symlink_to(MUSIC / name)
sys.path.insert(0, str(CODE / "Songs/first-sketch/whole"))
import build  # noqa: E402
SR, BEAT, BAR, LUFS = 48000, 40320, 4 * 40320, -13.5
PITCH = {c: i for i, c in enumerate("C Db D Eb E F Gb G Ab A Bb B".split())}
key = lambda s: PITCH[s[:-1]] + 12 * (int(s[-1]) + 1)
sound = lambda name: (HERE / f"{name}.ichor").read_text()


def loud(x):
    """BS.1770 with its two gates, 48 kHz"""
    y = lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], x, axis=0); y = lfilter([1.0, -2.0, 1.0], [1, -1.99004745483398, 0.99007225036621], y, axis=0)
    c = np.vstack([np.zeros((1, 2)), np.cumsum(y ** 2, axis=0)]); w, h = 19200, 4800; z = ((c[w::h] - c[:-w:h][:len(c[w::h])]) / w).sum(1) + 1e-20; l = -0.691 + 10 * np.log10(z)
    return float(-0.691 + 10 * np.log10(z[(l > -70) & (l > -0.691 + 10 * np.log10(z[l > -70].mean()) - 10)].mean()))


# ---------------------------------------------------------------- First Sketch, with one track exchanged
def song(): build.make(SONG, WORK / "base.vessel", break_strings="ichor")


def track(d, name): return next(t for t in d["tracks"] if t.get("name") == name)
def with_sound(d, state, text): d["states"].append(build.ichor(d["states"][state], text)); return len(d["states"]) - 1


def number(d):
    d["nextId"] += 1; return d["nextId"] - 1


def pulse(d, text, notes, at, length):
    like = track(d, "Strings"); ins = dict(copy.deepcopy(like["instrument"]), id=number(d)); ins["state"] = with_sound(d, ins["state"], text)
    d["contents"].append(dict(nextNoteId=len(notes) + 1, notes=[[int(q), int(n), k, max(1, round(65535 * v)), i + 1] for i, (q, n, k, v) in enumerate(notes)]))
    t = dict(id=number(d), name="Pulse", colour=like["colour"], gainDb=0.0, group=like["group"], sends=[dict(to=track(d, "Hall")["id"], gainDb=-16)], instrument=ins); t["clips"] = [dict(id=number(d), name="Pulse", start=at, midi=dict(content=len(d["contents"]) - 1, length=length))]
    d["tracks"].insert([x["name"] for x in d["tracks"]].index("New strings") + 1, t)


def render(d, tag, a, b):
    """bars a to b through Vessel: (the mix, {track: what it gives to the mix})"""
    song, stems = WORK / f"{tag}.vessel", WORK / f"{tag}_stems"; song.mkdir(exist_ok=True); (song / "project.json").write_text(json.dumps(d))
    if not (song / "Audio").exists(): (song / "Audio").symlink_to(WORK / "base.vessel/Audio")
    if stems.exists(): shutil.rmtree(stems)
    r = subprocess.run(["nice", "-n", "5", SONG / "v030/vessel_render", song, WORK / f"{tag}.wav", "--from", str(a), "--to", str(b), "--no-tail", "--bits", "32", "--stems", stems], capture_output=True, text=True)
    if r.returncode or r.stderr.strip(): raise SystemExit(f"{tag}: {r.stdout}{r.stderr}")
    return sf.read(WORK / f"{tag}.wav")[0], {Path(f).stem[3:]: sf.read(f)[0] for f in sorted(glob.glob(f"{stems}/*.wav"))}


def place(tag, name, bars, playing, seconds, sides, gain, edit, more={}):
    """sides: {side: argument for edit, None = as it is}. The part is set to the loudness of the first side that has one (or, for a new part, to `gain` LUFS) over its `playing` seconds, and `more` dB on top."""
    base, out, goal, stems = json.loads((WORK / "base.vessel/project.json").read_text()), {}, None, {}
    for side, what in sides.items():
        level = track(base, name).get("gainDb", 0.0) + gain if name != "Pulse" else 0.0
        for again in range(3):
            d = copy.deepcopy(base)
            if what is not None: edit(d, what)
            if name != "Pulse" or what is not None: track(d, name)["gainDb"] = round(level, 2)
            x, parts = render(d, f"{tag}-{side}", *bars)
            if name not in parts: break
            now = loud(parts[name][:int(playing * SR)]); goal = goal if goal is not None else (gain if name == "Pulse" else now); want = goal + more.get(side, 0)
            if abs(want - now) < 0.05: break
            level += want - now
        out[side], stems[side] = x[:int(seconds * SR)], parts
        print(f"  {tag}-{side}: fader {level:+.2f} dB" + (f", part {now:.1f} LUFS" if name in parts else ", no part"))
    same = [k for k in stems["C"] if k not in (name, "Orchestra", "Hall") and all(k in s and np.array_equal(s[k], stems["C"][k]) for s in stems.values())]; other = [k for k in stems["C"] if k not in (*same, name, "Orchestra", "Hall")]
    print(f"  {len(same)} tracks the same to the bit on all sides; others: {other or 'none'}")
    return out


# 1 and 2: exchange the sound of a track.  4: a new track
def swap(name): return lambda d, text: track(d, name)["instrument"].update(state=with_sound(d, track(d, name)["instrument"]["state"], text))
RUN = ["C4 F4 Ab4 C5 Ab4 F4 C4 F4 Ab4 C5 Ab4 F4 Ab4 C5 F5 C5", "Db4 F4 Ab4 Db5 Ab4 F4 Db4 F4 Ab4 Db5 Ab4 F4 Ab4 Db5 F5 Db5", "F4 Bb4 Db5 F5 Db5 Bb4 F4 Bb4 Db5 F5 Db5 Bb4 Bb4 Db5 F5 Bb5", "G4 C5 E5 G5 C5 E5 G5 Bb5"]           # accents 3 + 3 + 2 eighths, as in the low strings; the last bar stops with everybody
CHORDS = ["C4 F4 Ab4 C5", "Db4 F4 Ab4 Db5", "F4 Bb4 Db5 F5", "G4 C5 E5 Bb5"]
run = [(s * BEAT / 4, BEAT / 5, key(k), min(1, 0.42 + 0.5 * s / 55 + (0.08 if s % 16 in (0, 6, 12) else -0.04 * (s % 2)))) for s, k in enumerate(" ".join(RUN).split())]
held = [(b * BAR, (BAR if b < 3 else 2 * BEAT) * 0.995, key(k), (0.45, 0.6, 0.78, 1)[b]) for b, row in enumerate(CHORDS) for k in row.split()]

# 3: the lead of C4.1 A
TUNE, BPM = [(62, "0", "3/2"), (69, "3/2", "5/2"), (74, "4", "3/2"), (73, "11/2", "5/2"), (69, "8", "3/2"), (77, "19/2", "5/2"), (74, "12", "3/2"), (79, "27/2", "5/2")], 148


def lead():
    loop, n = {k: sf.read(STEMS_D / f"variant-{k}.wav")[0] for k in ("bass", "brass", "run", "drums", "lead")}, round(20 * 60 / BPM * SR)
    tile = lambda x: np.vstack([x, x])[:n]
    under, trumpet = sum(tile(loop[k]) for k in ("bass", "brass", "run", "drums")), tile(loop["lead"]); out = {"C": under + trumpet}
    for side, name in (("A", "lead-soaring"), ("B", "lead-hollow")):
        (WORK / "lead.ichor").write_text(sound(name))
        (WORK / "lead.json").write_text(json.dumps(dict(bpm=BPM, unit="beats", tail=2, notes=[dict(note=k, start=float(F(a)) + 16 * r, length=float(F(l)) + 0.06, vel=0.85) for r in range(3) for k, a, l in TUNE])))
        subprocess.run([ICHOR, "--render", WORK / "lead.ichor", WORK / "lead.wav", "--phrase", WORK / "lead.json"], check=True, capture_output=True)
        x = sf.read(WORK / "lead.wav")[0]; at = round(16 * 60 / BPM * SR); x = x[at:at + n]                     # the second time round, so that it does not begin from silence
        out[side] = under + x * 10 ** ((loud(trumpet) - loud(x)) / 20)
    return out


TEXT = {
    1: ("Break: the pad under the robot", "Listen to the long chords under the robot voice; on all three sides they are a little louder than in the song. Which one works better in this break?",
        ("the synth strings of the song", "C: the synth strings of the song, as in O2.2. Each chord starts closed and swells open like soft brass."),
        ("warm and slow", "A: a warm, dark pad. Each chord fades in slowly and lies under the voice like a blanket, with a deeper note below."),
        ("choir and glass", "B: a clear, airy pad. A soft choir with a shine of glass above it, no low notes; it floats over the voice.")),
    2: ("First drop: the sub", "Listen to the lowest notes under the growl. Which one works better in this drop?",
        ("as it is", "C: the sub of the song. One pure low tone that stops between the notes, so the drop has short holes at the bottom."),
        ("deeper, one long floor", "A: the same pure tone and the same notes, but heavier at the very bottom, and each one rings on and slides into the next. The low end never lets go."),
        ("with overtones", "B: short holes as in C, but a rougher tone with overtones and a little less weight at the very bottom. You hear the bass line on small speakers, too.")),
    3: ("Drop: who plays the melody", "Listen to the melody over the half-time drop; notes and drop are those of C4.1 A. Which one works better here?",
        ("trumpet", "C: the trumpet, as you know it from C4.1 A."),
        ("soaring saw", "A: a wide synth lead. It slides from note to note, begins to sing on the long notes and leaves an echo behind."),
        ("hollow voice", "B: a narrow, hollow synth lead that sounds a little like a mouth opening on every note. Closer and drier.")),
    4: ("Second build: something that runs", "Listen to what moves behind the robot voice in the four bars before the drop. Which one works better in this build?",
        ("without", "C: as in the song now, no synth in the build."),
        ("plucked", "A: short plucked notes run up and down in sixteenths, climb from bar to bar and get brighter towards the drop."),
        ("gated chords", "B: wide held chords, chopped into sixteenths. The same harmony as A, and they open towards the drop as well.")),
}


def main(out):
    WORK.mkdir(parents=True, exist_ok=True); out.mkdir(parents=True, exist_ok=True)
    song()
    beat = 60 / 145; groups, figures = [], {}
    made = {1: (place("1", "Strings", (17, 23), 16 * beat, 8.0, {"C": None, "A": sound("pad-warm"), "B": sound("pad-glass")}, 6.0, swap("Strings")), 0.5),
            2: (place("2", "Sub", (9, 14), 20 * beat, 20 * beat, {"C": None, "A": sound("sub-deep"), "B": sound("sub-rich")}, 0.0, swap("Sub"), {"A": 4.0}), 0.25),
            3: (lead(), 1.0),
            4: (place("4", "Pulse", (49, 54), 14 * beat, 8.0, {"C": None, "A": (sound("pulse-pluck"), run), "B": (sound("pulse-gate"), held)}, -17.5, lambda d, w: pulse(d, *w, 48 * BAR, 4 * BAR)), 0.5)}
    for n, (sides, fade) in made.items():
        files = {}
        for side in "CAB":
            y = sides[side].copy(); f, g = int(0.006 * SR), int(fade * SR)
            y[:f] *= (0.5 - 0.5 * np.cos(np.pi * np.arange(f) / f))[:, None]; y[-g:] *= (0.5 + 0.5 * np.cos(np.pi * np.arange(1, g + 1) / g))[:, None]
            y *= 10 ** ((LUFS - loud(y)) / 20); peak = 20 * np.log10(np.abs(resample_poly(y, 4, 1, axis=0)).max())
            if peak > -1: raise SystemExit(f"{n}-{side}: true peak {peak:.2f} dB")
            name = f"{n}-{side}.wav"; sf.write(out / name, y, SR, subtype="PCM_24"); label, sentence = TEXT[n][2 + "CAB".index(side)]; files[side] = [name, label, sentence]
            figures[name] = dict(seconds=round(len(y) / SR, 2), lufs=round(loud(y), 2), true_peak_db=round(float(peak), 2), sha256=hashlib.sha256((out / name).read_bytes()).hexdigest()[:16]); print(name, figures[name])
        groups.append(dict(title=TEXT[n][0], question=TEXT[n][1], files=files))
    (out / "spec.json").write_text(json.dumps(dict(title="Synths that are not growls", groups=groups), indent=1, ensure_ascii=False) + "\n"); (out / "measured.json").write_text(json.dumps(figures, indent=1) + "\n")


if __name__ == "__main__":
    main(Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parents[1] / "demos/synths-1")
