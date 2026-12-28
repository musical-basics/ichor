// The probe behind the visualisations: it must show the truth, and it must not touch the sound.
#include "dsp/Engine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static constexpr double kSr = 48000;
struct Rig {
    std::unique_ptr<Engine> e = std::make_unique<Engine>(); std::unique_ptr<EventList> ev = std::make_unique<EventList>();
    std::vector<float> l, r; Transport t; double sr;
    explicit Rig(double rate = kSr) : sr(rate) { e->prepare(rate); }
    Rig& note(int n, int at = 0, float v = 0.8f) { ev->push({ at, NoteEvent::On, n, v }); return *this; }
    Rig& off(int n, int at = 0) { ev->push({ at, NoteEvent::Off, n, 0 }); return *this; }
    Rig& run(double seconds, int block = 256) {
        l.clear(); r.clear(); int left = (int) (seconds * sr); std::vector<float> a((size_t) block), b((size_t) block);
        while (left > 0) { const int n = std::min(block, left); e->process(a.data(), b.data(), n, *ev, t); ev->clear(); l.insert(l.end(), a.begin(), a.begin() + n); r.insert(r.end(), b.begin(), b.begin() + n); t.ppq += n * t.bpm / (60 * sr); left -= n; }
        return *this;
    }
    std::vector<float> tap(int which, int n, int back = 0) const { std::vector<float> a((size_t) n), b((size_t) n); CHECK(e->probe()->read(which, e->probe()->clock() - (uint64_t) back, n, a.data(), b.data()), "tap read"); return a; }
};
static void set(Patch& p, const char* id, float v) { const int i = paramIndex(id); CHECK(i >= 0, "no param %s", id); if (i >= 0) p.values[(size_t) i] = v; }
static double rms(const std::vector<float>& x) { double s = 0; for (float v : x) s += v * v; return std::sqrt(s / (double) x.size()); }
static double diff(const std::vector<float>& a, const std::vector<float>& b, double gain = 1) { double s = 0; for (size_t i = 0; i < a.size(); ++i) s += std::pow(a[i] * gain - b[i], 2.0); return std::sqrt(s / (double) a.size()); }
static double tone(const std::vector<float>& x, double hz, double sr = kSr) {       // amplitude of one partial, Hann window
    double re = 0, im = 0; const double n = (double) x.size();
    for (size_t i = 0; i < x.size(); ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * (double) i / n), a = 2 * M_PI * hz * (double) i / sr; re += x[i] * w * std::cos(a); im += x[i] * w * std::sin(a); }
    return 4 * std::sqrt(re * re + im * im) / n;
}
static std::vector<Probe::Event> events(const Engine& e) { std::vector<Probe::Event> v; Probe::Event x; for (uint64_t i = 0; i < e.probe()->events.count(); ++i) if (e.probe()->events.read(i, x)) v.push_back(x); return v; }

int main() {
    // Watching changes nothing, whether it is on from the start, switched on midway, or toggled.
    {
        Patch p; for (const char* o : { "osc1", "osc2", "osc3" }) { const std::string s(o); set(p, (s + ".on").c_str(), 1); set(p, (s + ".unison").c_str(), 4); set(p, (s + ".filter").c_str(), 1); set(p, (s + ".drive").c_str(), 0.4f); }
        set(p, "sub.on", 1); set(p, "noise.on", 1); set(p, "osc2.route", 1); set(p, "osc3.route", 2); set(p, "filter.on", 1); set(p, "arp.on", 1);
        for (int u = 0; u < P::kNumFx; ++u) p.values[(size_t) P::fx(u, P::FxOn)] = 1;
        for (int k = 0; k < kNumModSlots; ++k) { p.routes[(size_t) k] = { SrcEnv1 + k % (kNumSources - 1), (k * 37) % kNumParams, k % 5 == 0 ? (int) SrcLfo2 : (int) SrcNone, k % 2 == 0 }; if (! paramDef(p.routes[(size_t) k].dest).modulatable) p.routes[(size_t) k] = {}; p.values[(size_t) P::amt(k)] = 0.3f; }
        std::vector<float> ref;
        for (int way = 0; way < 3; ++way) {
            Rig r; r.e->loadPatch(p); std::vector<float> all;
            for (int step = 0; step < 12; ++step) {
                if (way == 1 && step == 0) r.e->watch();
                if (way == 2) { if (step % 3 == 1) r.e->watch(); if (step % 3 == 2) r.e->unwatch(); }
                if (step % 4 == 0) r.note(40 + step).note(52 + step, 17); if (step % 4 == 3) r.off(37 + step).off(49 + step, 100);
                r.run(0.1, 113 + step * 31); all.insert(all.end(), r.l.begin(), r.l.end()); all.insert(all.end(), r.r.begin(), r.r.end());
            }
            if (way == 0) ref = all; else CHECK(all == ref, "output changed while watched (way %d)", way);
        }
    }
    // Every tap is the signal it claims to be.
    {
        Rig r; Patch p; set(p, "osc1.cutoff", 500); set(p, "osc1.ftype", 2); set(p, "osc1.filter", 1); set(p, "sub.on", 1); set(p, "sub.route", 1); set(p, "osc2.on", 1); set(p, "osc2.route", 2);
        set(p, "env1.sustain", 0.5f); set(p, "env1.decay", 0.05f); set(p, "global.velsens", 0); set(p, "global.limiter", 0); set(p, "global.volume", 0);
        r.e->loadPatch(p); r.e->watch(); r.note(45).run(1);
        const int n = 8192; const double f = 110;
        const auto raw = r.tap(TapOsc, n), cut = r.tap(TapOscOut, n), main = r.tap(TapMainIn, n), mainOut = r.tap(TapMainOut, n), sub = r.tap(TapSub, n), fxIn = r.tap(TapFxIn, n), direct = r.tap(TapDirect, n), b = r.tap(TapOscOut + 1, n), out = r.tap(TapOut, n);
        CHECK(tone(raw, f * 30) > 1e-3, "no high partials to remove: %g", tone(raw, f * 30));
        CHECK(tone(cut, f * 30) < tone(raw, f * 30) * 0.02, "low-pass leaves %g of %g at 3.3 kHz", tone(cut, f * 30), tone(raw, f * 30));
        CHECK(tone(cut, f) > tone(raw, f) * 0.8, "low-pass removes the fundamental");
        CHECK(diff(cut, main) < 1e-6, "main filter input is not osc A"); CHECK(diff(main, mainOut) < 1e-6, "a filter that is off changes the sound");
        std::vector<float> sum((size_t) n); for (size_t i = 0; i < sum.size(); ++i) sum[i] = mainOut[i] + sub[i];
        CHECK(diff(sum, fxIn, 0.5) < rms(fxIn) * 1e-3, "amp at sustain 0.5: %g of %g", diff(sum, fxIn, 0.5), rms(fxIn)); CHECK(diff(b, direct, 0.5) < rms(direct) * 1e-3, "direct bus");
        CHECK(rms(r.tap(TapNoise, n)) == 0, "noise is off but its tap is not silent"); CHECK(rms(r.tap(tapAfter(P::FxReverb), n)) == 0, "reverb is off but its tap is not silent");
        CHECK(diff(out, std::vector<float>(r.l.end() - n, r.l.end())) == 0, "final tap is not the output");
        // an effect appears when it is switched on, and its tap falls silent when it is switched off again
        r.e->setParamNorm(P::fx(P::FxDist, P::FxOn), 1); r.run(0.5);
        CHECK(rms(r.tap(tapAfter(P::FxDist), n)) > 0.01, "distortion tap silent"); CHECK(diff(r.tap(TapFxIn, n), r.tap(tapAfter(P::FxDist), n)) > 0.005, "distortion does nothing");
        r.e->setParamNorm(P::fx(P::FxDist, P::FxOn), 0); r.run(0.5); CHECK(rms(r.tap(tapAfter(P::FxDist), n)) == 0, "distortion tap still sounding after bypass");
        r.run(1); CHECK(rms(r.tap(tapAfter(P::FxDist), n)) == 0, "old audio comes back when the buffer wraps");
        // after a gap nothing from before it is left
        r.e->unwatch(); r.run(0.05); r.off(45).run(1); r.e->watch(); r.run(0.05); CHECK(rms(r.tap(TapOsc, n)) == 0, "stale audio after watching again");
    }
    // Note events sit on the exact sample; frames follow the envelope closely enough to see a 5 ms attack.
    for (double sr : { 44100., 48000., 96000., 192000. }) {
        Rig r(sr); Patch p; set(p, "env1.attack", 0.005f); set(p, "env1.decay", 0.1f); set(p, "env1.sustain", 0.4f); set(p, "env1.release", 0.2f); r.e->loadPatch(p); r.e->watch();
        r.run(0.1); const uint64_t start = r.e->probe()->clock();
        r.note(60, 77).run(0.4); r.off(60, 33); const uint64_t up = r.e->probe()->clock() + 33; r.run(0.5);
        const auto ev = events(*r.e);
        CHECK(ev.size() == 3 && ev[0].type == Probe::Event::On && ev[1].type == Probe::Event::Off && ev[2].type == Probe::Event::End, "events: %zu", ev.size());
        if (ev.size() == 3) {
            CHECK(ev[0].at == start + 77 && ev[1].at == up, "note on %lld off %lld samples away", (long long) (ev[0].at - start - 77), (long long) (ev[1].at - up));
            const double tail = (double) (ev[2].at - ev[1].at) / sr; CHECK(tail > 0.15 && tail < 0.3, "voice ends %.3f s after release", tail);
            Probe::Frame f; double peakAt = 0, half = 0; uint64_t last = 0; int inAttack = 0; double gap = 0;
            for (uint64_t i = 0; i < r.e->probe()->frames.count(); ++i) if (r.e->probe()->frames.read(i, f)) {
                if (last != 0) { gap = std::max(gap, (double) (f.end - last) / sr); CHECK(f.end > last, "frames out of order"); } last = f.end;
                const double t = ((double) f.end - (double) ev[0].at) / sr; if (t < 0 || f.note == 0) continue;
                CHECK(f.note == ev[0].note && f.voices[0].key == 60, "wrong note in frame");
                inAttack += f.envStage[0] == Envelope::Attack; if (peakAt == 0 && f.src[SrcEnv1] > 0.96f) peakAt = t; if (half == 0 && f.src[SrcEnv1] > 0.5f) half = t;
            }
            CHECK(inAttack >= 5, "%.0f Hz: only %d frames in a 5 ms attack", sr, inAttack); CHECK(std::abs(peakAt - 0.005) < 0.0016, "%.0f Hz: peak at %.4f s", sr, peakAt); CHECK(gap < 0.0016, "%.0f Hz: %.4f s between frames", sr, gap);
        }
    }
    // Each route's share is what the engine really adds, including chains, "scale by" and the effects' own set.
    {
        Rig r; Patch p; const int cut = P::filt(P::FltCutoff), mix = P::fx(P::FxReverb, P::FxMix);
        p.routes[0] = { SrcLfo1, cut, SrcNone, true }; p.routes[3] = { SrcMacro1, cut, SrcNone, false }; p.routes[5] = { SrcMacro1, P::amt(0), SrcNone, false }; p.routes[9] = { SrcVelocity, mix, SrcConstant, false }; p.routes[11] = { SrcEnv2, cut, SrcModWheel, false };
        p.values[(size_t) P::amt(0)] = 0.1f; p.values[(size_t) P::amt(3)] = -0.2f; p.values[(size_t) P::amt(5)] = 0.4f; p.values[(size_t) P::amt(9)] = 0.5f; p.values[(size_t) P::amt(11)] = 0.7f; p.values[(size_t) P::macro(0)] = 0.5f;
        r.e->loadPatch(p); r.e->watch(); r.note(60, 0, 0.6f).run(0.731);
        Probe::Frame f; CHECK(r.e->probe()->frames.read(r.e->probe()->frames.count() - 1, f), "no frame");
        CHECK(std::abs(f.routed[3] + 0.1f) < 1e-4f, "macro route %f", f.routed[3]); CHECK(std::abs(f.fxRouted[9] - 0.3f) < 1e-4f, "velocity route %f", f.fxRouted[9]); CHECK(f.routed[11] == 0, "wheel down: %f", f.routed[11]);
        const float depth = toPlain(P::amt(0), toNorm(P::amt(0), 0.1f) + f.routed[5]); CHECK(std::abs(f.routed[0] - depth * (2 * f.src[SrcLfo1] - 1)) < 1e-3f, "LFO route %f, depth %f", f.routed[0], depth);
        bool found = false; for (int k = 0; k < f.numDest; ++k) if (f.dest[(size_t) k] == cut) { found = true; CHECK(std::abs(f.offset[(size_t) k] - (f.routed[0] + f.routed[3] + f.routed[11])) < 1e-5f, "routes do not add up"); }
        CHECK(found, "cutoff missing from the frame"); CHECK(std::abs(f.voices[0].gain - f.src[SrcEnv1] * lerp(1.f, 0.6f, p.values[(size_t) P::glo(P::GloVelSens)])) < 1e-3f, "amp gain %f", f.voices[0].gain);
    }
    // A reader on another thread never sees a torn frame.
    {
        Rig r; Patch p; p.routes[0] = { SrcLfo1, P::filt(P::FltCutoff), SrcNone, true }; p.values[(size_t) P::amt(0)] = 0.5f; r.e->loadPatch(p); r.e->watch(); r.note(60);
        std::atomic<bool> stop { false }; std::atomic<int> torn { 0 }, seen { 0 };
        std::thread reader([&] { uint64_t next = 0; Probe::Frame f; while (! stop) { const uint64_t n = r.e->probe()->frames.count(); if (n - next > 1500) next = n - 1500; for (; next < n; ++next) if (r.e->probe()->frames.read(next, f)) { ++seen; if (f.note != 0 && std::abs(f.offset[0] - f.routed[0]) > 1e-6f) ++torn; } } });
        r.run(20, 512); stop = true; reader.join(); CHECK(torn == 0, "%d torn frames of %d", torn.load(), seen.load()); CHECK(seen > 1000, "reader saw %d frames", seen.load());
    }
    // Legato: one voice carries on, the notes are still told apart. Arp: every step is a note.
    { Rig r; Patch p; set(p, "global.mode", VmLegato); r.e->loadPatch(p); r.e->watch(); r.note(60).run(0.1); r.note(64).run(0.1); r.off(64).run(0.1); r.off(60).run(1);
      int on = 0, off = 0, end = 0, tied = 0; for (auto& x : events(*r.e)) { on += x.type == Probe::Event::On; off += x.type == Probe::Event::Off; end += x.type == Probe::Event::End; tied += x.legato; } CHECK(on == 3 && off == 3 && end == 3 && tied == 2, "legato: %d on, %d off, %d end, %d tied", on, off, end, tied); }
    { Rig r; Patch p; set(p, "arp.on", 1); r.e->loadPatch(p); r.e->watch(); r.note(60).note(64).note(67).run(1.01); int on = 0; for (auto& x : events(*r.e)) on += x.type == Probe::Event::On; CHECK(on == 9 || on == 8, "arp at 1/16, 120 bpm: %d notes in a second", on); }

    std::printf("probe: %d failures\n", fails);
    return fails != 0;
}
