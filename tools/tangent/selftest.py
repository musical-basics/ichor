"""Tests of tools/tangent that need no song: the state of a track, the automation, the knobs, the notes"""
import json, os, sys, tempfile, unittest
from pathlib import Path
sys.dont_write_bytecode = True
os.environ.setdefault("TANGENT_WORK", tempfile.gettempdir())
import base64
import numpy as np
import ichor, vessel
PATCH = Path(__file__).resolve().parents[2] / "Presets/Factory/Synth/cold-stairwell.ichor"


def state(text, behind=b"\0" * 8 + b"JUCEPrivateData\0\1"):
    xml = b"<?xml version=\"1.0\"?> <VST3PluginState><IComponent>" + vessel.pack(text.encode() + behind).encode() + b"</IComponent><IEditController>1.b.</IEditController></VST3PluginState>"; return base64.b64encode(b"VC2!" + len(xml).to_bytes(4, "little") + xml + b"\0").decode()


class Vessel(unittest.TestCase):
    def test_packing(self):
        for n in (0, 1, 2, 3, 7, 300): d = bytes(np.random.default_rng(n).integers(0, 256, n, np.uint8)); self.assertEqual(vessel.unpack(vessel.pack(d)), d)
    def test_sound_in_and_out(self):
        a = state("ichor 1\nname = a\n"); self.assertEqual(vessel.patch_of(a), "ichor 1\nname = a\n"); self.assertEqual(vessel.with_patch(a, "ichor 1\nname = a\n"), a); b = vessel.with_patch(a, "ichor 1\nname = longer\n"); self.assertEqual(vessel.patch_of(b), "ichor 1\nname = longer\n"); self.assertEqual(b, state("ichor 1\nname = longer\n"))
    def test_number_of_a_parameter(self): self.assertEqual(vessel.hashed("macro5"), "1065737705")
    def test_automation(self):
        p = [[0, 0.2, 0, True], [100, 0.4, 0, False], [200, 0.8, 0, False]]; self.assertEqual([vessel.value_at(p, t) for t in (-5, 50, 100, 150, 900)], [0.2, 0.2, 0.4, 0.6000000000000001, 0.8])


class Playing(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.text = PATCH.read_text(); cls.passage = ichor.Passage([(4, 0.45, 67, 0.6), (4.75, 0.2, 67, 0.6), (5, 0.4, 68, 0.6), (6.5, 3, 62, 0.6)], {"macro1": [[0, 0.2, 0, True], [5 * vessel.QUARTER, 0.6, 0, True]]}, 148, 4, 8); cls.one = ichor.make(cls.text, cls.passage)
    @classmethod
    def tearDownClass(cls): cls.one.close()
    def test_length_and_notes(self): self.assertEqual(len(self.one.render()), round((4 * 60 / 148 + 0.8) * 48000)); self.assertAlmostEqual(self.one.heard()[-1][1], 4 * 60 / 148); self.assertEqual(len(self.one.heard()), 4)
    def test_the_same_again_is_the_same(self): self.assertEqual(abs(self.one.render() - self.one.render()).max(), 0)
    def test_takes_begin_at_the_same_moment(self):
        a, b = (abs(self.one.render(None, t)).max(1) for t in (0, 3)); first = [int(np.argmax(x > 0.05 * x.max())) for x in (a, b)]; self.assertLess(abs(first[0] - first[1]), 96)
    def test_what_may_be_turned(self):
        k = {x.id for x in self.one.knobs()}; self.assertNotIn("macro1", k); self.assertIn("macro2", k); self.assertIn("filter.cutoff", k); self.assertTrue(any(i.startswith("route") for i in k))
        for i in k: self.assertFalse(i.startswith(("global.", "amt", "arp.")) or i.endswith((".octave", ".semi", ".fine")), i)
    def test_places_of_the_matrix(self):
        """Lines with a number and lines without"""
        self.assertEqual([r[4] for r in ichor.routes("mod2 = lfo1 -> a : 0.1\nmod = lfo2 -> b : -0.2 bi\nmod = env1 -> c : 0.3\nmod7 = env2 -> d : 1e-01 aux=macro1")], [2, 1, 3, 7])
        import re; n = iter(range(5, 40)); two = ichor.make(re.sub("^mod = ", lambda m: f"mod{next(n)} = ", self.text, flags=re.M), self.passage); a = {k.name: k.at for k in self.one.knobs() if k.id.startswith("route")}; self.assertEqual({k.name: k.at for k in two.knobs() if k.id.startswith("route")}, a); two.close()
    def test_played_and_written_are_the_same(self):
        """Turned for a moment and written into the sound: the same to the last bits, for knobs and for the matrix"""
        ks = {x.id: x for x in self.one.knobs()}; r = next(i for i in ks if i.startswith("route")); to = {"filter.cutoff": ks["filter.cutoff"].at * 0.9, r: ks[r].at * 0.8}; text = self.one.with_knobs(to); self.assertEqual(text.count("mod = "), self.text.count("mod = ")); two = ichor.make(text, self.passage); a, b = self.one.render(to).astype(float), two.render().astype(float); two.close()
        self.assertLess(10 * np.log10(((a - b) ** 2).mean() / (a ** 2).mean() + 1e-20), -60); self.assertGreater(abs(a - self.one.render()).max(), 1e-3)


if __name__ == "__main__": unittest.main()
