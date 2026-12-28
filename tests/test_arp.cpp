// Arpeggiator: note order, sample-exact timing, clock behaviour, and that no note is ever left hanging.
#include "dsp/Arp.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <new>
#include <string>
#include <tuple>
#include <vector>
using namespace ichor;

static int fails = 0, checks = 0;
#define CHECK(c, ...) do { ++checks; if (! (c)) { ++fails; if (fails < 60) { std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } } while (0)

static long allocations = 0;
void* operator new(std::size_t n) { ++allocations; if (void* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using Type = NoteEvent::Type;
struct Ev {
    int64_t at; Type type; int note; float value;
    bool operator==(const Ev&) const = default;
};
using Evs = std::vector<Ev>;
using Ints = std::vector<int64_t>;

static std::string show(const Ints& v) { std::string s; for (auto x : v) s += std::to_string(x) + " "; return s; }
static void expect(const Ints& got, const Ints& want, const char* what) {
    CHECK(got == want, "%s\n     got  %s\n     want %s", what, show(got).c_str(), show(want).c_str());
}

static Transport stopped(double bpm = 120) { return { bpm, 0, false }; }

struct Rig {
    double sr = 48000;
    std::array<float, P::kArpCount> p {};
    std::array<ArpStep, kArpSteps> steps {};
    Evs input;
    std::function<Transport(int64_t)> transport = [](int64_t) { return stopped(); };
    std::function<void(int64_t, Rig&)> beforeBlock;      // parameter changes
    Arpeggiator arp;

    Rig() {
        for (int i = 0; i < P::kArpCount; ++i) p[(size_t) i] = paramDef(P::arp(i)).def;
        p[P::ArpOn] = 1;
    }
    Rig& set(int i, float v) { p[(size_t) i] = v; return *this; }
    Rig& on(int64_t at, std::initializer_list<int> notes, float v = 0.8f) { for (int n : notes) input.push_back({ at, Type::On, n, v }); return *this; }
    Rig& off(int64_t at, std::initializer_list<int> notes) { for (int n : notes) input.push_back({ at, Type::Off, n, 0 }); return *this; }
    Rig& play(double bpm, double ppq = 0) {
        transport = [this, bpm, ppq](int64_t at) { return Transport { bpm, ppq + (double) at * bpm / 60 / sr, true }; };
        return *this;
    }
    Rig& pattern(const char* text) {       // same syntax as arp.steps
        Patch patch; std::string err;
        CHECK(patch.fromText(std::string("ichor 1\narp.steps = ") + text + "\n", &err), "%s", err.c_str());
        steps = patch.arpSteps;
        int n = 1; for (const char* c = text; *c; ++c) n += *c == ' ';
        return set(P::ArpPattern, 1).set(P::ArpLength, (float) n);
    }

    Evs run(int64_t total, int block, uint32_t varySeed = 0) {
        arp.prepare(sr);
        Evs result; size_t next = 0;
        Rng rng; rng.seed(varySeed);
        static EventList in, out;
        for (int64_t at = 0; at < total;) {
            const int n = (int) std::min<int64_t>(total - at, varySeed ? 1 + (int) (rng.uni() * (float) block) : block);
            if (beforeBlock) beforeBlock(at, *this);
            in.clear();
            for (; next < input.size() && input[next].at < at + n; ++next)
                in.push({ (int) (input[next].at - at), input[next].type, input[next].note, input[next].value });
            const auto t = transport(at);
            const long before = allocations;
            arp.process(in, n, p.data(), steps, t, out);
            CHECK(allocations == before, "allocated on the audio thread");
            for (int i = 0; i < out.n; ++i) {
                const auto& e = out.e[(size_t) i];
                CHECK(e.offset >= 0 && e.offset < n, "offset %d outside block of %d", e.offset, n);
                result.push_back({ at + e.offset, e.type, e.note, e.value });
            }
            at += n;
        }
        return result;
    }
};

static Ints notes(const Evs& e, Type t = Type::On)  { Ints v; for (auto& x : e) if (x.type == t) v.push_back(x.note); return v; }
static Ints times(const Evs& e, Type t = Type::On)  { Ints v; for (auto& x : e) if (x.type == t) v.push_back(x.at); return v; }
static Ints first(Ints v, size_t n) { v.resize(std::min(v.size(), n)); return v; }

// Pitch-level bookkeeping of what a synth behind the arp would have sounding.
struct Listener {
    std::map<int, int64_t> sounding; int64_t last = -1; bool onSeen = false;
    void hear(const Ev& e, bool strict, const char* what) {
        CHECK(e.at >= last, "%s: output not sorted at %lld", what, (long long) e.at);
        if (e.at != last) onSeen = false;
        last = e.at;
        if (e.type == Type::On) {
            CHECK(! strict || ! sounding.count(e.note), "%s: On %d while it is sounding at %lld", what, e.note, (long long) e.at);
            CHECK(! strict || (e.note >= 0 && e.note < 128 && e.value > 0 && e.value <= 1), "%s: bad On %d %f", what, e.note, e.value);
            sounding[e.note] = e.at; onSeen = true;
        } else if (e.type == Type::Off) {
            CHECK(! strict || ! onSeen, "%s: Off after On at %lld", what, (long long) e.at);
            CHECK(! strict || sounding.count(e.note), "%s: Off %d without On at %lld", what, e.note, (long long) e.at);
            if (strict && sounding.count(e.note)) CHECK(e.at > sounding[e.note], "%s: zero-length note %d", what, e.note);
            sounding.erase(e.note);
        } else if (e.type == Type::AllOff) sounding.clear();
    }
};
static void expectClean(const Evs& e, const char* what) {
    Listener l; for (auto& x : e) l.hear(x, true, what);
    CHECK(l.sounding.empty(), "%s: %zu notes left sounding", what, l.sounding.size());
}

static constexpr int kStep = 6000;      // 1/16 at 120 bpm, 48 kHz

static void modes() {
    struct Case { int mode; Ints seq; };
    const std::vector<Case> cases {
        { ArpUp,       { 60, 64, 67, 72 } },
        { ArpDown,     { 72, 67, 64, 60 } },
        { ArpUpDown,   { 60, 64, 67, 72, 67, 64 } },
        { ArpDownUp,   { 72, 67, 64, 60, 64, 67 } },
        { ArpPlayed,   { 67, 60, 72, 64 } },
        { ArpConverge, { 60, 72, 64, 67 } },
        { ArpDiverge,  { 67, 64, 72, 60 } },
        { ArpThumbUp,  { 60, 64, 60, 67, 60, 72 } },
    };
    for (auto& c : cases) for (int octaves : { 1, 2, 4 }) {
        Rig r; r.set(P::ArpModeP, (float) c.mode).set(P::ArpOctaves, (float) octaves).on(1000, { 67, 60, 72, 64 });
        const auto got = r.run(1000 + 40 * kStep, 512);
        Ints wantN, wantOn, wantOff;
        for (int i = 0; i < 40; ++i) {
            const int len = (int) c.seq.size();
            wantN.push_back(c.seq[(size_t) (i % len)] + 12 * (i / len % octaves));
            wantOn.push_back(1000 + i * kStep); wantOff.push_back(1000 + i * kStep + 3600);
        }
        const auto name = arpModeNames()[(size_t) c.mode] + " x" + std::to_string(octaves);
        expect(notes(got), wantN, name.c_str());
        expect(times(got), wantOn, (name + " on times").c_str());
        expect(notes(got, Type::Off), wantN, (name + " offs").c_str());
        expect(times(got, Type::Off), wantOff, (name + " off times").c_str());
    }
    for (int mode = 0; mode <= ArpThumbUp; ++mode) {
        Rig one; one.set(P::ArpModeP, (float) mode).on(0, { 60 });
        expect(notes(one.run(4 * kStep, 512)), { 60, 60, 60, 60 }, "one key");
        Rig two; two.set(P::ArpModeP, (float) mode).on(0, { 60, 64 });
        const auto n = notes(two.run(4 * kStep, 512));
        if (mode == ArpChord) expect(n, { 60, 64, 60, 64, 60, 64, 60, 64 }, "two keys chord");
        else CHECK(n.size() == 4 && n[0] != n[1] && n[0] == n[2] && n[1] == n[3], "two keys, mode %d: %s", mode, show(n).c_str());
    }
    {
        Rig r; r.set(P::ArpModeP, ArpUpDown).on(0, { 60, 64, 67 });
        expect(notes(r.run(8 * kStep, 512)), { 60, 64, 67, 64, 60, 64, 67, 64 }, "three keys up-down");
        Rig c; c.set(P::ArpModeP, ArpConverge).on(0, { 60, 64, 67 });
        expect(notes(c.run(3 * kStep, 512)), { 60, 67, 64 }, "three keys converge");
        Rig d; d.set(P::ArpModeP, ArpDiverge).on(0, { 60, 64, 67 });
        expect(notes(d.run(3 * kStep, 512)), { 64, 67, 60 }, "three keys diverge");
    }
    {
        Rig r; r.set(P::ArpModeP, ArpChord).set(P::ArpOctaves, 2).on(0, { 67, 60, 64 });
        const auto got = r.run(3 * kStep, 512);
        expect(notes(got), { 60, 64, 67, 72, 76, 79, 60, 64, 67 }, "chord");
        expect(times(got), { 0, 0, 0, 6000, 6000, 6000, 12000, 12000, 12000 }, "chord times");
        // a jump puts a step on the very sample where a late key arrives: the step contains it, it does not also join
        Rig j; j.set(P::ArpModeP, ArpChord).on(0, { 60 }).on(6500, { 64 }).off(9000, { 60, 64 });
        j.transport = [](int64_t at) { return Transport { 120, at < 6500 ? (double) at / 24000 : 8 + (double) (at - 6500) / 24000, true }; };
        const auto jumped = j.run(10000, 500);
        expect(notes(jumped), { 60, 60, 60, 64 }, "late key on a jump");
        expectClean(jumped, "late key on a jump");
        // strummed: late keys join the running step instead of waiting for the next
        Rig s; s.set(P::ArpModeP, ArpChord).set(P::ArpDiv, 9).on(0, { 60 }).on(300, { 64 }).on(700, { 67 }).on(2000, { 71 });
        const auto strum = s.run(30000, 512);
        expect(notes(strum), { 60, 64, 67, 60, 64, 67, 71 }, "strummed chord");
        expect(times(strum), { 0, 300, 700, 24000, 24000, 24000, 24000 }, "strummed chord times");
    }
    {
        Rig r; r.set(P::ArpModeP, ArpRandom).set(P::ArpDiv, 20).set(P::ArpOctaves, 2).on(0, { 60, 64, 67, 72 });
        const auto n = notes(r.run(20000 * 1500, 4096));
        std::map<int64_t, int> hist; int repeats = 0;
        for (size_t i = 0; i < n.size(); ++i) { ++hist[n[i]]; repeats += i > 0 && n[i] == n[i - 1]; }
        CHECK(n.size() == 20000 && repeats == 0, "random: %zu notes, %d immediate repeats", n.size(), repeats);
        CHECK(hist.size() == 7, "random: %zu different pitches", hist.size());      // 72 is reachable twice
        for (auto& [note, count] : hist) if (note != 72) CHECK(count > 2100 && count < 2700, "random: note %d played %d times", (int) note, count);
        std::printf("random over 7 pitches, 20000 steps: 0 repeats expected, %d found\n", repeats);
    }
}

static void timing() {
    // every rate at the tempo extremes: step n must land on the first sample at or after its exact time, with no drift
    int64_t worst = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (double bpm : { 20.0, 120.0, 133.7, 999.0 }) for (int div = 0; div <= 20; ++div) {
        for (bool playing : { false, true }) {
            Rig r; r.sr = sr; r.set(P::ArpDiv, (float) div).on(0, { 60, 62 });
            if (playing) r.play(bpm); else r.transport = [bpm](int64_t) { return stopped(bpm); };
            const double ticks = std::round((double) divisionBeats(div) * 48), step = ticks / 48 * 60 / bpm * sr;
            const auto t = times(r.run((int64_t) std::min(step * 200, 3e6), 2048));
            CHECK(! t.empty(), "no steps at div %d", div);
            for (size_t i = 0; i < t.size(); ++i) worst = std::max<int64_t>(worst, std::abs(t[i] - (int64_t) std::ceil((double) i * step - 1e-3)));
        }
    }
    CHECK(worst == 0, "step timing off by %lld samples", (long long) worst);
    std::printf("step timing, 21 rates x 4 tempi x 4 sample rates, playing and stopped: worst error %lld samples\n", (long long) worst);

    for (auto [swing, late] : { std::pair { 0.25f, 1000 }, { 0.5f, 2000 }, { 0.75f, 3000 } }) {
        Rig r; r.set(P::ArpSwing, swing).set(P::ArpGate, 0.5f).on(0, { 60 });
        const auto got = r.run(4 * kStep, 512);
        expect(times(got), { 0, kStep + late, 2 * kStep, 3 * kStep + late }, "swing");
        const int longStep = (kStep + late) / 2, shortStep = (kStep - late) / 2;
        expect(times(got, Type::Off), { longStep, kStep + late + shortStep, 2 * kStep + longStep, 3 * kStep + late + shortStep }, "swing gate");
        Rig h; h.set(P::ArpSwing, swing).on(0, { 60 }).play(120);
        expect(times(h.run(4 * kStep, 512)), { 0, kStep + late, 2 * kStep, 3 * kStep + late }, "swing, host clock");
    }
}

static void gates() {
    {
        Rig r; r.set(P::ArpGate, 1.5f).on(0, { 60, 64 });
        const auto got = r.run(3 * kStep, 512);
        expect(times(got), { 0, 6000, 12000 }, "overlap ons");
        expect(notes(got, Type::Off), { 60 , 64 }, "overlap offs");       // third Off falls outside the run
        expect(times(got, Type::Off), { 9000, 15000 }, "overlap off times");
    }
    for (float gate : { 1.f, 1.2f, 1.5f }) {      // same pitch every step
        Rig r; r.set(P::ArpGate, gate).on(0, { 60 }).off(3 * kStep - 10, { 60 });
        const auto got = r.run(5 * kStep, 512);
        const Evs want { { 0, Type::On, 60, .8f }, { 6000, Type::Off, 60, 0 }, { 6000, Type::On, 60, .8f }, { 12000, Type::Off, 60, 0 },
                         { 12000, Type::On, 60, .8f }, { 17990, Type::Off, 60, 0 } };
        CHECK(got == want, "same pitch, gate %.1f: %s", gate, show(times(got)).c_str());
    }
    {
        Rig r; r.set(P::ArpGate, 0.02f).set(P::ArpDiv, 20).on(0, { 60 }).off(100000, { 60 });
        for (double bpm : { 999.0, 9100.0 }) {      // the second is outside the promised range, but must not produce empty notes
            r.transport = [bpm](int64_t) { return stopped(bpm); };
            expectClean(r.run(200000, 64), "shortest notes");
        }
    }
    {
        Rig r; r.set(P::ArpTranspose, 24).set(P::ArpOctaves, 4).on(0, { 96 }).off(8 * kStep, { 96 });
        const auto got = r.run(9 * kStep, 512);
        expect(notes(got), { 120, 120 }, "out of range notes are dropped");
        expect(times(got), { 0, 4 * kStep }, "dropped notes leave a gap");
    }
}

static void patterns() {
    {
        Rig r; r.pattern("x:1:0 -:0:0 t:1:0 t:1:5 x:0.5:12").set(P::ArpGate, 0.5f).on(0, { 60, 64, 67 }).off(10 * kStep, { 60, 64, 67 });
        const auto got = r.run(11 * kStep, 512);
        expect(notes(got), { 60, 64, 79, 60, 64, 79 }, "pattern notes: rests and held ties do not advance the order");
        expect(times(got), { 0, 12000, 24000, 30000, 42000, 54000 }, "pattern on times");
        expect(times(got, Type::Off), { 3000, 24000, 27000, 33000, 54000, 57000 }, "pattern off times");
        expectClean(got, "pattern");
    }
    {
        Rig r; r.pattern("t:1:0 x:1:0 -:1:0").set(P::ArpGate, 1.5f).on(0, { 60, 64 });
        const auto got = r.run(3 * kStep, 512);
        expect(times(got), { 0, 6000 }, "tie with long gate ons");
        expect(times(got, Type::Off), { 9000, 15000 }, "a tie overlaps the next step by GATE - 1 as well");
    }
    {
        Rig r; r.pattern("t:1:0 t:1:0").on(0, { 60, 64 }).off(10 * kStep + 7, { 60 }).off(20 * kStep, { 64 });
        const auto got = r.run(22 * kStep, 512);
        expect(notes(got), { 60, 64 }, "all ties: one note until its key is gone");
        expect(times(got), { 0, 11 * kStep }, "all ties times");
        expect(times(got, Type::Off), { 11 * kStep, 20 * kStep }, "all ties off times");
    }
    {   // pattern switched off in the middle of a tie
        Rig r; r.pattern("t:1:0 t:1:0 t:1:0 t:1:0").on(0, { 60 });
        r.beforeBlock = [](int64_t at, Rig& q) { q.set(P::ArpPattern, at < 9000); };
        expect(first(times(r.run(4 * kStep, 1000), Type::Off), 1), { 12000 }, "pattern off during a tie");
    }
    for (float amt : { 0.f, 0.5f, 1.f }) {
        Rig r; r.pattern("x:1:0 x:0.5:0 x:0:0").set(P::ArpVelAmt, amt).on(0, { 60 }, 0.8f);
        const auto got = r.run(3 * kStep, 512);
        std::vector<float> v; for (auto& e : got) if (e.type == Type::On) v.push_back(e.value);
        CHECK(v.size() == 3 && std::abs(v[0] - .8f) < 1e-6f && std::abs(v[1] - .8f * (1 - .5f * amt)) < 1e-6f
              && std::abs(v[2] - std::max(.8f * (1 - amt), 1 / 127.f)) < 1e-6f, "velocity amount %.1f", amt);
    }
    {
        Rig r; r.pattern("x:0.2:7 -:0:0").set(P::ArpPattern, 0).on(0, { 60 }, 0.6f);
        const auto got = r.run(3 * kStep, 512);
        expect(notes(got), { 60, 60, 60 }, "PATTERN off ignores steps");
        for (auto& e : got) if (e.type == Type::On) CHECK(e.value == 0.6f, "PATTERN off velocity %f", e.value);
    }
    for (float chance : { 0.f, 0.3f, 0.75f, 1.f }) {
        Rig r; r.set(P::ArpDiv, 20).set(P::ArpChance, chance).on(0, { 60 });
        const double share = (double) times(r.run(20000 * 1500, 4096)).size() / 20000;
        CHECK(std::abs(share - chance) < (chance == 0 || chance == 1 ? 1e-9 : 0.015), "chance %.2f played %.4f", chance, share);
        std::printf("chance %.2f: %.4f of 20000 steps played\n", chance, share);
        Rig t; t.pattern("t:1:0 t:1:0 t:1:0 -:0:0").set(P::ArpDiv, 20).set(P::ArpChance, chance).on(0, { 60 });
        const auto on = times(t.run(20000 * 1500, 4096));
        CHECK(std::abs((double) on.size() / 5000 - chance) < (chance == 0 || chance == 1 ? 1e-9 : 0.03), "a tied run is one roll: %zu", on.size());
        for (auto at : on) CHECK(at % 6000 == 0, "tied run started late at %lld", (long long) at);
    }
}

static void latch() {
    Rig r; r.set(P::ArpLatch, 1).on(0, { 60, 64 }).off(2000, { 60, 64 }).on(20000, { 72 }).on(20100, { 76 }).off(21000, { 72, 76 });
    r.beforeBlock = [](int64_t at, Rig& q) { q.set(P::ArpLatch, at < 40960); };
    const auto got = r.run(60000, 512);
    expect(notes(got), { 60, 64, 60, 64, 72, 76, 72, 76 }, "latch");
    expect(times(got), { 0, 6000, 12000, 18000, 20000, 26000, 32000, 38000 }, "latch times");
    CHECK(got.back().type == Type::Off && got.back().at == 40960, "latch off releases at once, last event at %lld", (long long) got.back().at);
    expectClean(got, "latch");

    Rig h; h.set(P::ArpLatch, 1).on(0, { 60, 64, 67 }).off(100, { 60, 67 });
    h.beforeBlock = [](int64_t at, Rig& q) { q.set(P::ArpLatch, at < 3 * kStep); };
    expect(notes(h.run(6 * kStep, 1000)), { 60, 64, 67, 64, 64, 64 }, "latch off keeps keys that are physically held");

    // host clock: the replacement chord waits for the grid, the old one plays on until it has been replaced
    Rig g; g.set(P::ArpLatch, 1).play(120).on(0, { 60 }).off(100, { 60 }).on(8500, { 72 }).off(8600, { 72 });
    const auto grid = g.run(4 * kStep, 512);
    expect(notes(grid), { 60, 60, 72, 72 }, "latched chord replaced on the grid");
    expect(times(grid), { 0, 6000, 12000, 18000 }, "latched chord replaced on the grid, times");
}

static void hostClock() {
    {
        Rig r; r.play(120, 1.0).on(0, { 60, 64 }).off(20000, { 60, 64 }).on(26500, { 60 }).off(29000, { 60 }).on(32000, { 60 }).off(37000, { 60 });
        const auto got = r.run(48000, 512);
        // 26500 is 2500 late: waits for 30000 but is released first. 32000 is 2000 late: waits for 36000.
        expect(times(got), { 0, 6000, 12000, 18000, 36000 }, "grid lock");
        expectClean(got, "grid lock");
    }
    for (auto [late, want] : { std::pair { 0, 24000 }, { 1, 24001 }, { 500, 24500 }, { 960, 24960 }, { 970, 30000 }, { -1, 24000 } }) {
        Rig r; r.play(120).on(24000 + late, { 60 });
        expect(first(times(r.run(48000, 441)), 2), { want, want == 30000 ? 36000 : 30000 }, "late tolerance");
    }
    {   // pattern index comes from the song position, the note order from the key press
        Rig r; r.pattern("x:1:0 x:1:1 x:1:2 x:1:3").play(120, 100.5).on(0, { 60, 70 });
        expect(notes(r.run(5 * kStep, 512)), { 62, 73, 60, 71, 62 }, "pattern position from ppq");
        Rig n; n.pattern("x:1:0 x:1:1 x:1:2 x:1:3").play(120, -0.5).on(0, { 60 });
        expect(notes(n.run(4 * kStep, 512)), { 62, 63, 60, 61 }, "negative ppq");
    }
    // one-bar loop; 64 and 480 hit the loop point exactly, the others wrap inside a block
    for (int block : { 64, 480, 441, 512, 1024 }) {
        const int64_t loop = 96000;
        Rig r; r.pattern("x:1:0 x:1:12 -:1:0 x:1:0 t:1:0 t:1:0 x:1:7").on(0, { 60, 64, 67 }).set(P::ArpGate, 0.5f);
        r.transport = [&](int64_t at) { return Transport { 120, (double) (at % loop) / 24000, true }; };
        const auto got = r.run(4 * loop, block);
        std::map<int64_t, Ints> passes;
        for (auto& e : got) if (e.type == Type::On) { passes[e.at / loop].push_back(e.at % loop); passes[e.at / loop].push_back(e.note); }
        const bool exact = loop % block == 0;
        for (int pass = 1; pass < 4; ++pass) {
            // an unsplit wrap plays the downbeat with the pre-wrap step index, everything after it is identical
            auto a = passes[0], b = passes[pass];
            if (! exact) {
                const auto after = [](const Ints& v) { Ints o; for (size_t i = 0; i < v.size(); i += 2) if (v[i] >= 12000) { o.push_back(v[i]); o.push_back(v[i + 1]); } return o; };
                a = after(a); b = after(b);
            }
            expect(b, a, "loop pass repeats the first");
        }
    }
    for (int block : { 64, 441, 512, 1000, 1024 }) {   // no doubled or missing downbeat when the wrap is inside a block
        Rig r; r.on(0, { 60 });
        r.transport = [](int64_t at) { return Transport { 120, (double) (at % 24000) / 24000, true }; };
        Ints want; for (int i = 0; i < 40; ++i) want.push_back(i * kStep);
        expect(times(r.run(40 * kStep, block)), want, "one-beat loop");
    }
    {   // loop length that is not a multiple of the step: the pre-wrap grid misses the loop start
        Rig r; r.set(P::ArpDiv, 10).on(0, { 60 });      // 1/8. = 18000
        r.transport = [](int64_t at) { return Transport { 120, (double) (at % 48000) / 24000, true }; };
        const auto t = times(r.run(96000, 500));
        expect(t, { 0, 18000, 36000, 48000, 66000, 84000 }, "odd loop, aligned");
        const auto u = times(r.run(96000, 512));
        CHECK(u.size() == 6 && u[3] >= 48000 && u[3] < 48512 && u[4] == 66000, "odd loop, wrap inside a block: %s", show(u).c_str());
    }
    for (auto [target, wantA, wantB] : { std::tuple { 7.6, 13840, 19840 },     // 0.15 beats before the 7.75 grid point
                                      std::tuple { 7.52, 10240, 15760 },    // 480 samples after 7.5: still played, at once
                                      std::tuple { 7.5, 10240, 16240 } }) { // exactly on it
        Rig r; r.on(0, { 60 });       // locate while playing
        r.transport = [to = target](int64_t at) { return Transport { 120, at < 10240 ? (double) at / 24000 : to + (double) (at - 10240) / 24000, true }; };
        expect(first(times(r.run(20480, 512)), 4), { 0, 6000, wantA, wantB }, "jump keeps to the new grid");
        CHECK(r.arp.currentStep() == (int) std::floor((target + 10239.0 / 24000) * 4) % 16, "step after jump %d", r.arp.currentStep());
    }
    {   // stop -> start -> stop with a held chord
        Rig r; r.on(0, { 60, 64, 67 });
        r.transport = [](int64_t at) {
            if (at >= 10000 && at < 40000) return Transport { 120, 8.0 + (double) (at - 10000) / 24000, true };
            return stopped();
        };
        const auto got = r.run(60000, 1000);
        expect(times(got), { 0, 6000, 10000, 16000, 22000, 28000, 34000, 40000, 46000, 52000, 58000 }, "start and stop");
        expect(notes(got), { 60, 64, 60, 64, 67, 60, 64, 67, 60, 64, 67 }, "play starts the order again, stop carries on");
    }
    {   // tempo changes: note times against the integral of the tempo map
        Rig r; r.on(0, { 60 }).off(400000, { 60 });
        auto bpmAt = [](int64_t block) { return 60.0 + 30.0 * (double) (block % 9); };
        std::vector<double> ppq { 0 };
        for (int64_t b = 0; b < 800; ++b) ppq.push_back(ppq.back() + 512 * bpmAt(b) / 60 / 48000);
        for (bool playing : { true, false }) {
            r.transport = [&, playing](int64_t at) { return Transport { bpmAt(at / 512), ppq[(size_t) (at / 512)], playing }; };
            const auto got = r.run(409600, 512);
            Ints want;
            for (int k = 0;; ++k) {
                size_t b = 0; while (b + 1 < ppq.size() && ppq[b + 1] <= k * 0.25 - 1e-9) ++b;
                const auto at = (int64_t) b * 512 + (int64_t) std::ceil((k * 0.25 - ppq[b]) / (bpmAt((int64_t) b) / 60 / 48000) - 1e-3);
                if (at >= 400000) break;
                want.push_back(at);
            }
            expect(times(got), want, playing ? "tempo map, playing" : "tempo map, stopped");
            expectClean(got, "tempo map");
        }
        // hosts that ramp the tempo inside a block report a ppq that is slightly off the prediction
        for (double wobble : { -0.0008, 0.0008 }) {
            r.transport = [&](int64_t at) { return Transport { 120, (double) at / 24000 + ((at / 512) & 1 ? wobble : 0.0), true }; };
            const auto t = times(r.run(409600, 512));
            CHECK(t.size() == 67, "ppq jitter: %zu steps instead of 67", t.size());
        }
    }
}

static void onOff() {
    {   // exact passthrough, order and out-of-range notes included
        Arpeggiator a; a.prepare(48000);
        std::array<float, P::kArpCount> p {}; std::array<ArpStep, kArpSteps> steps {};
        static EventList in, out; Rng rng;
        for (int b = 0; b < 200; ++b) {
            in.clear();
            const int n = b == 7 ? EventList::kCap : (int) (rng.uni() * 40);
            for (int i = 0; i < n; ++i) in.push({ i / 3, (Type) (int) (rng.uni() * 7), (int) (rng.uni() * 140) - 5, rng.uni() });
            a.process(in, 512, p.data(), steps, stopped(), out);
            bool same = out.n == in.n;
            for (int i = 0; same && i < in.n; ++i) {
                const auto &x = in.e[(size_t) i], &y = out.e[(size_t) i];
                same = x.offset == y.offset && x.type == y.type && x.note == y.note && x.value == y.value;
            }
            CHECK(same, "passthrough changed block %d", b);
        }
    }
    Rig r; r.on(500, { 67, 60 }).on(900, { 64 }).off(30000, { 60, 64, 67 });
    r.set(P::ArpModeP, ArpPlayed);
    r.beforeBlock = [](int64_t at, Rig& q) { q.set(P::ArpOn, at >= 5000 && at < 20000); };
    const auto got = r.run(40000, 1000);
    expect(notes(got), { 67, 60, 64, 67, 60, 64 }, "arp switched on under held keys");
    expect(times(got), { 500, 500, 900, 5000, 11000, 17000 }, "arp switched on, times");
    Listener l; bool silent = true;
    for (auto& e : got) { l.hear(e, false, "on/off"); if (e.at >= 20000) silent = silent && l.sounding.empty(); }
    CHECK(silent, "something sounds after the arp was switched off");
    int offsAt5000 = 0, offsAt20000 = 0;
    for (auto& e : got) if (e.type == Type::Off) { offsAt5000 += e.at == 5000; offsAt20000 += e.at == 20000; }
    CHECK(offsAt5000 == 3 && offsAt20000 == 1, "handover Offs %d %d", offsAt5000, offsAt20000);

    // with the host playing, the direct notes stop at the switch even though the first step is still to come
    Rig h; h.play(120).on(500, { 60, 64 }).off(20000, { 60, 64 });
    h.beforeBlock = [](int64_t at, Rig& q) { q.set(P::ArpOn, at >= 9000); };
    const auto hand = h.run(21000, 1000);
    expect(times(hand), { 500, 500, 12000, 18000 }, "handover, host clock");
    expect(first(times(hand, Type::Off), 3), { 9000, 9000, 15600 }, "handover Offs, host clock");

    // controllers pass at their own offsets, AllOff clears a latched chord
    Rig c; c.set(P::ArpLatch, 1).on(0, { 60 }).off(10, { 60 });
    c.input.push_back({ 1234, Type::PitchBend, 0, -0.5f }); c.input.push_back({ 7000, Type::AllOff, 0, 0 });
    const auto e = c.run(30000, 512);
    const Evs want { { 0, Type::On, 60, .8f }, { 1234, Type::PitchBend, 0, -.5f }, { 3600, Type::Off, 60, 0 }, { 6000, Type::On, 60, .8f },
                     { 7000, Type::Off, 60, 0 }, { 7000, Type::AllOff, 0, 0 } };
    CHECK(e == want, "controllers and AllOff");
    CHECK(c.arp.currentStep() == -1, "idle step %d", c.arp.currentStep());
}

static void overflow() {
    // 128 keys in Chord mode at the fastest rate needs over ten times the event capacity in one block
    static EventList in, out;
    std::array<float, P::kArpCount> p {}; std::array<ArpStep, kArpSteps> steps {};
    for (int i = 0; i < P::kArpCount; ++i) p[(size_t) i] = paramDef(P::arp(i)).def;
    p[P::ArpOn] = 1; p[P::ArpModeP] = ArpChord; p[P::ArpDiv] = 20;
    for (float gate : { 0.02f, 0.6f, 1.5f }) for (bool switchOff : { false, true }) {
        p[P::ArpGate] = gate; p[P::ArpOn] = 1;
        Arpeggiator a; a.prepare(48000);
        Listener l; int64_t base = 0; int peak = 0;
        for (int b = 0; b < 40; ++b) {
            in.clear();
            if (b == 0) for (int n = 0; n < 128; ++n) in.push({ 0, Type::On, n, 1 });
            if (b > 0 && b < 30) for (int i = 0; i < 900; ++i) in.push({ i, Type::ModWheel, 0, 0.5f });
            if (b == 30) {
                if (switchOff) { p[P::ArpOn] = 0; for (int i = 0; i < 768; ++i) in.push({ i / 2, Type::ModWheel, 0, 0.5f }); for (int n = 0; n < 128; ++n) in.push({ 400, Type::On, n, 1 }); for (int n = 0; n < 128; ++n) in.push({ 500, Type::Off, n, 0 }); }
                else for (int n = 0; n < 128; ++n) in.push({ 8000, Type::Off, n, 0 });
            }
            a.process(in, 8192, p.data(), steps, stopped(999), out);
            peak = std::max(peak, out.n);
            for (int i = 0; i < out.n; ++i) { const auto& e = out.e[(size_t) i]; l.hear({ base + e.offset, e.type, e.note, e.value }, p[P::ArpOn] > 0, "overflow"); }
            base += 8192;
        }
        CHECK(peak == EventList::kCap, "overflow test never filled the list (%d)", peak);
        CHECK(l.sounding.empty(), "overflow lost %zu Offs (gate %.2f, switchOff %d)", l.sounding.size(), gate, switchOff);
    }
    // switching off with 128 notes sounding while the host delivers a full list whose Offs come last
    p[P::ArpOn] = 1; p[P::ArpDiv] = 9;
    Arpeggiator a; a.prepare(48000);
    Listener l;
    auto block = [&](int b) {
        a.process(in, 512, p.data(), steps, stopped(), out);
        for (int i = 0; i < out.n; ++i) { const auto& e = out.e[(size_t) i]; l.hear({ b * 512 + e.offset, e.type, e.note, e.value }, false, "full switch-off"); }
    };
    in.clear(); for (int n = 0; n < 128; ++n) in.push({ 0, Type::On, n, 1 });
    block(0);
    CHECK(l.sounding.size() == 128, "%zu of 128 notes sounding", l.sounding.size());
    in.clear();
    for (int i = 0; i < 768; ++i) in.push({ i / 2, Type::ModWheel, 0, 0.5f });
    for (int n = 0; n < 128; ++n) in.push({ 400, Type::On, n, 1 });
    for (int n = 0; n < 128; ++n) in.push({ 500, Type::Off, n, 0 });
    p[P::ArpOn] = 0;
    block(1);
    CHECK(l.sounding.empty(), "full switch-off lost %zu Offs", l.sounding.size());
}

static void blockSizes() {
    Rng rng; int compared = 0; size_t events = 0;
    for (int trial = 0; trial < 250; ++trial) {
        Rig r; r.sr = std::array { 44100., 48000., 96000., 192000. }[(size_t) (rng.uni() * 4)];
        for (int i = P::ArpModeP; i < P::kArpCount; ++i) r.p[(size_t) i] = toPlain(P::arp(i), rng.uni());
        r.set(P::ArpDiv, (float) (9 + (int) (rng.uni() * 12))).set(P::ArpChance, rng.uni() < .5f ? 1.f : 0.7f);
        for (auto& s : r.steps) s = { rng.uni() < .8f, rng.uni() < .3f, rng.uni(), (int) (rng.uni() * 25) - 12 };
        const double bpm = 20 + 400 * rng.uni(), ppq = rng.bi() * 50;
        if (trial % 3) r.play(bpm, ppq); else r.transport = [bpm](int64_t) { return stopped(bpm); };
        const int64_t total = 150000;
        std::array<bool, 128> held {};
        for (int64_t at = 0; at < total; at += (int64_t) (rng.uni() * rng.uni() * 9000)) {
            const int n = 40 + (int) (rng.uni() * 40);
            r.input.push_back({ at, held[(size_t) n] ? Type::Off : Type::On, n, rng.uni() * .9f + .1f });
            held[(size_t) n] = ! held[(size_t) n];
        }
        const auto ref = r.run(total, 1);
        events += ref.size();
        for (int block : { 64, 441, 512, 4096, 8192 }) { const auto got = r.run(total, block); CHECK(got == ref, "trial %d: block size %d changed the output (%zu vs %zu events)", trial, block, got.size(), ref.size()); ++compared; }
        CHECK(r.run(total, 3000, 77u + (uint32_t) trial) == ref, "trial %d: varying block sizes changed the output", trial); ++compared;
    }
    std::printf("block size independence: %d runs identical to block size 1 (%zu events)\n", compared, events);
}

static void fuzz(int rounds) {
    static EventList in, out;
    size_t events = 0; int64_t samples = 0; int silences = 0;
    for (int round = 0; round < rounds; ++round) {
        Rng rng; rng.seed(1000u + (uint32_t) round * 7919u);
        const double sr = std::array { 44100., 48000., 96000., 192000. }[(size_t) (rng.uni() * 4)];
        Arpeggiator a; a.prepare(sr);
        std::array<float, P::kArpCount> p {}; std::array<ArpStep, kArpSteps> steps {};
        for (int i = 0; i < P::kArpCount; ++i) p[(size_t) i] = paramDef(P::arp(i)).def;
        p[P::ArpOn] = 1;
        Transport t; std::array<bool, 128> held {}; Listener l; int64_t base = 0;
        const bool wild = round % 4 == 3;          // duplicate Ons, stray Offs, out-of-range notes, broken transport values
        const int maxBlock = round % 3 == 0 ? 64 : 8192;
        for (int b = 0; b < 400; ++b) {
            const int n = wild && rng.uni() < .03f ? 0 : 1 + (int) (rng.uni() * (float) maxBlock * (round % 2 ? rng.uni() : 1.f));
            if (rng.uni() < .15f) { const int i = 1 + (int) (rng.uni() * (P::kArpCount - 1)); p[(size_t) i] = wild && rng.uni() < .05f ? NAN : toPlain(P::arp(i), rng.uni()); }
            if (rng.uni() < .03f) p[P::ArpOn] = p[P::ArpOn] > 0 ? 0.f : 1.f;
            if (rng.uni() < .10f) steps[(size_t) (rng.uni() * kArpSteps)] = { rng.uni() < .8f, rng.uni() < .5f, rng.uni(), (int) (rng.uni() * 49) - 24 };
            if (rng.uni() < .05f) t.playing = ! t.playing;
            if (rng.uni() < .06f) t.ppq = rng.uni() < .5f ? std::floor(rng.uni() * 64) : rng.bi() * 1000;
            if (rng.uni() < .06f) t.bpm = 20 + 979 * rng.uni() * rng.uni();
            Transport given = t;
            if (wild && rng.uni() < .05f) (rng.uni() < .5f ? given.ppq : given.bpm) = rng.uni() < .5f ? NAN : 1e300;

            in.clear();
            const bool on = p[P::ArpOn] > 0, end = b % 50 == 49;
            const int m = rng.uni() < .5f ? 0 : (int) (rng.uni() * rng.uni() * 24);
            for (int i = 0, at = 0; i < m && n > 0; ++i) {
                at = std::min(n - 1, at + (int) (rng.uni() * rng.uni() * (float) n * .5f));
                const float what = rng.uni(); const auto note = (size_t) (30 + (int) (rng.uni() * 40));
                if (what < .06f) in.push({ at, (Type) (3 + (int) (rng.uni() * 4)), 0, rng.uni() });
                else if (what < .07f) { in.push({ at, Type::AllOff, 0, 0 }); held.fill(false); }
                else if (wild && what < .2f) { in.push({ at, rng.uni() < .5f ? Type::On : Type::Off, (int) (rng.uni() * 200) - 30, 0.5f }); const auto& e = in.e[(size_t) in.n - 1]; if (e.note >= 0 && e.note < 128) held[(size_t) e.note] = e.type == Type::On; }
                else { in.push({ at, held[note] ? Type::Off : Type::On, (int) note, .1f + .9f * rng.uni() }); held[note] = ! held[note]; }
            }
            if (end) {       // everything up: by releasing keys (latch off) or by AllOff
                if (b % 100 == 99) { in.push({ std::max(0, n - 1), Type::AllOff, 0, 0 }); held.fill(false); }
                else { p[P::ArpLatch] = 0; for (size_t k = 0; k < 128; ++k) if (held[k]) { in.push({ std::max(0, n - 1), Type::Off, (int) k, 0 }); held[k] = false; } }
            }
            const long before = allocations;
            a.process(in, n, p.data(), steps, given, out);
            CHECK(allocations == before, "allocation in fuzz");
            for (int i = 0; i < out.n; ++i) {
                const auto& e = out.e[(size_t) i];
                CHECK(e.offset >= 0 && e.offset < std::max(n, 1), "fuzz offset");
                if (! on && (e.note < 0 || e.note > 127)) continue;     // passed through as is, and never released by this generator
                l.hear({ base + e.offset, e.type, e.note, e.value }, on && ! (wild && n == 0), "fuzz");
            }
            events += (size_t) out.n;
            if (end) { CHECK(l.sounding.empty(), "round %d block %d: %zu notes sounding with all keys up", round, b, l.sounding.size()); ++silences; l.sounding.clear(); }
            CHECK(a.currentStep() >= -1 && a.currentStep() < kArpSteps, "step range");
            if (t.playing) t.ppq += n * t.bpm / 60 / sr;
            base += n; samples += n;
        }
    }
    std::printf("fuzz: %d rounds, %.0f M samples, %zu output events, %d all-keys-up checks\n", rounds, (double) samples * 1e-6, events, silences);
}

int main(int argc, char** argv) {
    modes(); timing(); gates(); patterns(); latch(); hostClock(); onOff(); overflow(); blockSizes();
    fuzz(argc > 1 ? std::atoi(argv[1]) : 2000);
    std::printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
