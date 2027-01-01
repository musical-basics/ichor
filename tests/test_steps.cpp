// Step patterns: which step stands when (hits, note, once, song), where the count begins again, glide, voices of their own, text, exports, old sounds.
#include "dsp/Engine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Note { double on, off; int key; };              // in beats
struct Host {
    std::unique_ptr<Engine> e = std::make_unique<Engine>(); std::unique_ptr<EventList> ev = std::make_unique<EventList>();
    double sr, bpm; bool playing = true; std::vector<float> l, r, out;
    explicit Host(const Patch& p, double rate = 48000, double tempo = 145) : sr(rate), bpm(tempo), l(4096), r(4096) { e->prepare(sr); e->loadPatch(p); }
    // Calls look(beat) after every block.
    void play(const std::vector<Note>& s, double from, double to, int block = 32, const std::function<void(double)>& look = {}) {
        const double perBeat = 60 * sr / bpm; const auto total = (int64_t) std::llround((to - from) * perBeat);
        for (int64_t pos = 0; pos < total;) {
            const int n = (int) std::min<int64_t>(block, total - pos); ev->clear();
            for (int off = 1; off >= 0; --off) for (const auto& x : s) { const auto a = (int64_t) std::ceil(((off ? x.off : x.on) - from) * perBeat - 1e-6); if (a >= pos && a < pos + n) ev->push({ (int) (a - pos), off ? NoteEvent::Off : NoteEvent::On, x.key, 0.9f }); }
            std::stable_sort(ev->e.begin(), ev->e.begin() + ev->n, [](const NoteEvent& a, const NoteEvent& b) { return a.offset < b.offset; });
            Transport t; t.bpm = bpm; t.playing = playing; t.ppq = from + (double) pos / perBeat;
            e->process(l.data(), r.data(), n, *ev, t); out.insert(out.end(), l.begin(), l.begin() + n); pos += n;
            if (look) look(from + (double) pos / perBeat);
        }
        ev->clear();
    }
    int step(int lane = 0) const { return e->ui.laneStep[(size_t) lane].load(); }
    float value(int lane = 0) const { return e->ui.source[(size_t) (SrcStep1 + lane)].load(); }
};
static Patch with(int clock, int length, int div = 15, float glide = 0, int restart = 2) {
    Patch p; auto set = [&](int k, float v) { p.values[(size_t) P::step(0, k)] = v; };
    set(P::StClock, (float) clock); set(P::StLength, (float) length); set(P::StDiv, (float) div); set(P::StGlide, glide); set(P::StRestart, (float) restart);
    for (size_t i = 0; i < kLaneSteps; ++i) p.stepLanes[0].v[i] = (float) i / 32;
    return p;
}
static std::string list(const std::vector<int>& v) { std::string s; for (int x : v) s += std::to_string(x) + " "; return s; }
static std::vector<int> stepsOfHits(Host& h, const std::vector<Note>& s, double from, double to) {       // the step a tenth of a beat after every note
    std::vector<int> got; size_t next = 0; std::vector<double> at; for (const auto& n : s) if (n.on >= from && n.on < to && (at.empty() || n.on > at.back() + 0.05)) at.push_back(n.on);
    h.play(s, from, to, 32, [&](double beat) { if (next < at.size() && beat > at[next] + 0.1) { got.push_back(h.step()); ++next; } }); return got;
}
#define SAME(got, ...) do { const std::vector<int> want_ __VA_ARGS__; const auto got_ = got; CHECK(got_ == want_, "steps %s, should be %s", list(got_).c_str(), list(want_).c_str()); } while (0)

static std::vector<Note> pocket() {                    // triplet riddim: hits off the grid of the bar, five in the first bar, four in the next
    std::vector<Note> s; for (int b = 0; b < 4; ++b) { const double o = b * 8; for (double x : { 0.3333, 1.6667, 2.3333, 3.0, 3.6667, 4.3333, 5.6667, 6.3333, 7.3333 }) s.push_back({ o + x, o + x + 0.4, 29 }); }
    return s;
}

static void hits() {
    { Host h(with(ScHits, 8)); SAME(stepsOfHits(h, pocket(), 0, 16), { 0, 1, 2, 3, 4, 5, 6, 7, 0, 0, 1, 2, 3, 4, 5, 6, 7, 0 }); }            // two bars, then from the first step again
    { Host h(with(ScHits, 8, 15, 0, 1)); SAME(stepsOfHits(h, pocket(), 0, 8), { 0, 1, 2, 3, 4, 0, 1, 2, 3 }); }                                 // every bar
    { Host h(with(ScHits, 4, 15, 0, 0)); SAME(stepsOfHits(h, pocket(), 0, 16), { 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1 }); }    // never
    { Host h(with(ScHits, 8)); h.play(pocket(), 0, 13); SAME(stepsOfHits(h, pocket(), 8, 13), { 0, 1, 2, 3, 4, 5 }); }                           // a loop comes round
    { Host h(with(ScHits, 8)); SAME(stepsOfHits(h, { { 0, 0.4, 29 }, { 1, 1.4, 29 }, { 7.985, 8.4, 29 }, { 9, 9.4, 29 } }, 0, 10), { 0, 1, 0, 1 }); }     // a note a little before the bar opens it
    { Host h(with(ScHits, 8)); SAME(stepsOfHits(h, { { 0, 0.4, 29 }, { 0.01, 0.4, 36 }, { 0.02, 0.4, 41 }, { 1, 1.4, 29 }, { 1, 1.4, 36 } }, 0, 2), { 0, 1 }); }           // chords are one hit, also strummed ones
    { Host h(with(ScHits, 8)); h.playing = false; SAME(stepsOfHits(h, { { 0, 0.4, 29 }, { 1, 1.4, 29 }, { 2, 2.4, 29 }, { 11, 11.4, 29 }, { 12, 12.4, 29 } }, 0, 13), { 0, 1, 2, 0, 1 }); }       // song stopped: a pause of two bars
    { auto p = with(ScHits, 8); p.values[(size_t) P::glo(P::GloVoiceMode)] = VmLegato; Host h(p); SAME(stepsOfHits(h, { { 0, 1.2, 29 }, { 1, 2, 31 }, { 3, 3.4, 29 } }, 0, 4), { 0, 0, 1 }); }         // tied notes are one hit
}

static void inside() {
    // at 145 bpm and 1/16: steps change every quarter beat after the note began, wherever that was
    for (const int clock : { (int) ScNote, (int) ScOnce, (int) ScSong }) for (const double sr : { 44100.0, 96000.0 }) {
        Host h(with(clock, 6), sr); int wrong = 0, seen = 0; const double on = 0.40;
        h.play({ { on, 4, 29 } }, 0, 3.9, 16, [&](double beat) {
            const double x = ((clock == ScSong ? beat : beat - on)) / 0.25, edge = std::abs(x - std::round(x)); if (beat < on + 0.01 || edge < 0.02) return;
            const int n = (int) std::floor(x), want = clock == ScOnce ? std::min(n, 5) : n % 6; ++seen; wrong += h.step() != want; });
        CHECK(seen > 1000 && wrong == 0, "clock %d at %.0f: %d of %d blocks on another step", clock, sr, wrong, seen);
    }
}

static void glide() {
    auto p = with(ScNote, 4, 12, 0.5f); p.stepLanes[0].v[0] = 0.2f; p.stepLanes[0].v[1] = 1.f; p.stepLanes[0].v[2] = 0.5f; p.stepLanes[0].slide[1] = true;
    Host h(p); double worst = 0; float before = -1, jump = 0;
    h.play({ { 0, 2, 29 } }, 0, 1.45, 32, [&](double beat) {                                                   // the value stands for the start of the last block
        const double x = (beat - 32 * h.bpm / 60 / h.sr) / 0.5; const float v = h.value(); if (x < 0.01) return;
        const double want = x < 1 ? 0.2 : (x < 1.5 ? 0.2 + 0.8 * (x - 1) / 0.5 : (x < 2 ? 1.0 : 0.5)); if (std::abs(x - 2) > 0.02) worst = std::max(worst, std::abs(v - want));
        if (x > 1 && x < 1.9 && before >= 0) jump = std::max(jump, std::abs(v - before));
        before = v; });
    CHECK(worst < 0.004, "glide is off by %.4f", worst); CHECK(jump < 0.02f, "a glide jumps by %.3f", jump);
}

static void voices() {
    // Two notes that overlap: the older one stays on its step, heard through the level of the oscillator.
    auto p = with(ScHits, 2, 15, 0, 0); p.stepLanes[0].v[0] = 1; p.stepLanes[0].v[1] = 0; p.values[(size_t) P::osc(0, P::OscLevel)] = 0; p.values[(size_t) P::osc(0, P::OscPhaseRand)] = 0;
    p.routes[0] = { SrcStep1, P::osc(0, P::OscLevel), SrcNone, false }; p.values[(size_t) P::amt(0)] = 0.7f;
    auto level = [](const std::vector<float>& v, size_t a) { double e = 0; for (size_t i = a; i < v.size(); ++i) e += v[i] * v[i]; return std::sqrt(e / (double) (v.size() - a)); };
    Host one(p), two(p); one.play({ { 0, 4, 40 } }, 0, 2); two.play({ { 0, 4, 40 }, { 1, 4, 47 } }, 0, 2);
    const double a = level(one.out, 24000), b = level(two.out, 24000); CHECK(a > 0.02 && std::abs(b / a - 1) < 0.02, "the first note changed with the second: %.4f, %.4f", a, b);
    // effects follow the newest note
    Patch q = with(ScHits, 2, 15, 0, 0); q.stepLanes[0].v[0] = 0; q.stepLanes[0].v[1] = 1; q.values[(size_t) P::fx(P::FxUtil, P::FxOn)] = 1; q.values[(size_t) P::fx(P::FxUtil, P::UtiGain)] = -24; q.routes[0] = { SrcStep1, P::fx(P::FxUtil, P::UtiGain), SrcNone, false }; q.values[(size_t) P::amt(0)] = 0.5f;
    Host f(q); f.play({ { 0, 0.9, 40 }, { 1, 1.9, 40 } }, 0, 2); const size_t half = f.out.size() / 2; const std::vector<float> first(f.out.begin() + 4000, f.out.begin() + (long) half - 4000), second(f.out.begin() + (long) half + 4000, f.out.end() - 4000);
    const double rise = 20 * std::log10(level(second, 0) / level(first, 0)); CHECK(std::abs(rise - 24) < 0.5, "an effect moves by %.2f dB, should be 24", rise);
}

static void text() {
    Patch p = with(ScNote, 5, 17, 0.25f, 3); p.stepLanes[2].v[3] = 0.123456f; p.stepLanes[2].slide[7] = true; std::string err; Patch q; CHECK(q.fromText(p.toText(), &err), "%s", err.c_str());
    CHECK(q.stepLanes == p.stepLanes && q.toText() == p.toText(), "a pattern does not survive its text");
    CHECK(Patch().toText().find("step") == std::string::npos, "the initial patch writes patterns down");
    CHECK(q.fromText("ichor 1\nstep2.values = 1 ~0.5 0\n") && q.stepLanes[1].v[1] == 0.5f && q.stepLanes[1].slide[1] && q.stepLanes[1].v[5] == 0, "short pattern");
    for (const char* bad : { "step5.values = 1", "step1.values = x", "step1.values =", "step1.values = 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1" }) CHECK(! q.fromText(std::string("ichor 1\n") + bad), "accepted: %s", bad);
    for (int i = P::StepBase; i < kNumParams; ++i) CHECK(paramGeneration(i) == (i < P::StrikeBase ? 3 : (i < P::AnewBase ? 4 : 5)), "%s has generation %d", paramDef(i).id.c_str(), paramGeneration(i));
    CHECK(paramIndex("fx.disp.pinch") == 423 && paramIndex("global.vary") == 427 && paramIndex("step1.clock") == 428, "an older parameter moved");
}

static void repeats() {
    // Pattern, mouth and grinder together: heard, exported twice, and with other block sizes.
    Patch p = with(ScHits, 8, 15, 0.4f); p.values[(size_t) P::fx(P::FxMouth, P::FxOn)] = 1; p.values[(size_t) P::fx(P::FxGrind, P::FxOn)] = 1; p.routes[0] = { SrcStep1, P::fx(P::FxGrind, P::GriFreq), SrcNone, false }; p.values[(size_t) P::amt(0)] = 0.4f; p.values[(size_t) P::osc(0, P::OscPhaseRand)] = 0; p.stepLanes[0].slide[3] = true;
    std::vector<std::vector<float>> all;
    for (int k = 0; k < 3; ++k) { Host h(p); if (k > 0) { h.e->setOffline(true); h.e->prepare(h.sr); } h.play(pocket(), 0, 12, k == 0 ? 512 : 512); all.push_back(h.out); }
    CHECK(all[0] == all[1] && all[1] == all[2], "two exports differ");
    Host other(p); other.play(pocket(), 0, 12, 96); double d = 0, s = 0; for (size_t i = 0; i < other.out.size(); ++i) { d += std::pow(other.out[i] - all[0][i], 2); s += std::pow(all[0][i], 2); }
    std::printf("Other block sizes: %.1f dB\n", 10 * std::log10(d / s + 1e-30)); CHECK(s > 1 && d < s * 1e-3, "block sizes change the sound");
    // from the second pair of bars on: the same as the first one, once the tail of the other is gone
    Host a(p), b(p); a.play(pocket(), 0, 8); b.play(pocket(), 8, 16); CHECK(a.out == b.out, "the same bars sound different at another place");
}

static void cost() {
    Patch p; p.values[(size_t) P::glo(P::GloPolyphony)] = 16; Host h(p); std::vector<Note> chord; for (int i = 0; i < 16; ++i) chord.push_back({ 0, 40, 40 + i });
    const auto t0 = std::chrono::steady_clock::now(); h.play(chord, 0, 24, 512); std::printf("16 voices of the initial patch: %.2f %% of a core\n", 100 * std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (24 * 60 / 145.0));
    StepRunner r; StepLane lane; std::array<float, P::kStepCount> v { 1, 15, 16, 0.5f, 2 }; Transport t; r.noteOn(v.data(), t); float sum = 0; const auto t1 = std::chrono::steady_clock::now();
    for (int i = 0; i < 3000000; ++i) sum += r.process(v.data(), lane, t, 48000, 32);
    const double ns = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count() / 3e6 * 1e9; std::printf("One pattern costs %.1f ns a block (%g), %.3f %% of a core for the four of a voice\n", ns, (double) sum, ns * 4 * 1500 / 1e7);
}

int main() {
    hits(); inside(); glide(); voices(); text(); repeats(); cost();
    std::printf("%d failures\n", fails); return fails != 0;
}
