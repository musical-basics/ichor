// Own tables: the text codec, the playable table, slicing pitched sound, bouncing patches, and how the engine plays the result.
// Everything is compared with the sound it was made from. "--measure" prints the numbers behind the limits.
#include "dsp/Engine.h"
#include "dsp/Resample.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
using namespace ichor;
static int fails = 0;
static bool verbose = false;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
#define SAY(...) do { if (verbose) std::printf(__VA_ARGS__); } while (0)

using Cx = std::complex<double>;
using Sound = std::vector<float>;
constexpr double TAU = 6.283185307179586;
#if defined(__has_feature)
 #if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
constexpr bool kSanitised = true;
 #else
constexpr bool kSanitised = false;
 #endif
#else
constexpr bool kSanitised = false;
#endif
static double msSince(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }
static double toDb(double power) { return 10 * std::log10(power + 1e-30); }

// ------------------------------------------------------------------ measuring

static void fft(std::vector<Cx>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len *= 2) {
        std::vector<Cx> w(len / 2);
        for (size_t k = 0; k < w.size(); ++k) w[k] = std::polar(1.0, -TAU * (double) k / (double) len);
        for (size_t i = 0; i < n; i += len) for (size_t k = 0; k < len / 2; ++k) { const Cx u = a[i + k], v = a[i + k + len / 2] * w[k]; a[i + k] = u + v; a[i + k + len / 2] = u - v; }
    }
}
constexpr std::array<double, 9> kBands { 60, 125, 250, 500, 1000, 2000, 4000, 8000, 14000 };      // centres; an octave wide, the last from 11 to 18 kHz
// dB in every band, every 5 ms, through a 30 ms window
static std::vector<std::array<double, kBands.size()>> picture(const Sound& x, double sr) {
    std::vector<std::array<double, kBands.size()>> out;
    const size_t win = (size_t) (0.03 * sr), n = sr > 60000 ? 8192 : 4096, hop = (size_t) (0.005 * sr);
    for (size_t at = 0; at + win <= x.size(); at += hop) {
        std::vector<Cx> a(n);
        for (size_t i = 0; i < win; ++i) a[i] = (double) x[at + i] * (0.5 - 0.5 * std::cos(TAU * (double) i / (double) win));
        fft(a);
        out.emplace_back();
        for (size_t b = 0; b < kBands.size(); ++b) {
            const double lo = b + 1 == kBands.size() ? 11314 : kBands[b] / 1.41421, hi = b + 1 == kBands.size() ? 18000 : kBands[b] * 1.41421;
            double e = 0;
            for (size_t i = 1; i < n / 2; ++i) if (const double f = (double) i * sr / (double) n; f >= lo && f < hi) e += std::norm(a[i]);
            out.back()[b] = toDb(e / ((double) win * (double) win));
        }
    }
    return out;
}
struct Match { std::array<double, kBands.size()> rms {}, mean {}; double worst = 0, level = 0; };
// How far b is from a, band by band over time, after one gain
static Match compare(const Sound& a, const Sound& b, double sr) {
    const auto p = picture(a, sr), q = picture(b, sr);
    const size_t frames = std::min(p.size(), q.size());
    double ea = 0, eb = 0, loud = -300;
    for (size_t t = 0; t < frames; ++t) for (size_t k = 0; k < kBands.size(); ++k) { ea += std::pow(10, p[t][k] / 10); eb += std::pow(10, q[t][k] / 10); loud = std::max(loud, p[t][k]); }
    Match m; m.level = toDb(eb / ea);
    for (size_t k = 0; k < kBands.size(); ++k) {
        double s = 0, s2 = 0; int count = 0;
        for (size_t t = 0; t < frames; ++t) if (p[t][k] > loud - 50) { const double d = q[t][k] - p[t][k] - m.level; s += d; s2 += d * d; ++count; }
        if (count > 0) { m.mean[k] = s / count; m.rms[k] = std::sqrt(s2 / count); m.worst = std::max(m.worst, m.rms[k]); }
    }
    return m;
}
static void print(const char* what, const Match& m) {
    if (! verbose) return;
    std::printf("%-34s", what);
    for (size_t k = 0; k < kBands.size(); ++k) std::printf(" %5.0f:%4.1f/%+4.1f", kBands[k], m.rms[k], m.mean[k]);
    std::printf("\n");
}

// ------------------------------------------------------------------ sounds

// A saw through two formants and a notch that travel up and down once every `cycle` seconds, clipped hard. Known exactly.
static Sound growl(double sr, double hz, double seconds, double cycle) {
    const int n = (int) (sr * seconds), top = (int) std::min({ 1000.0, 20000 / hz, 0.45 * sr / hz }), hop = (int) (sr / 2000);
    std::vector<Cx> now((size_t) top), next((size_t) top);
    auto mouth = [&](double t, std::vector<Cx>& out) {
        const double m = 0.5 - 0.5 * std::cos(TAU * t / cycle), f1 = 300 * std::pow(4, m), f2 = 800 * std::pow(5, m), f3 = 6000 * std::pow(0.15, m);
        for (int h = 1; h <= top; ++h) {
            const double f = h * hz;
            auto peak = [&](double c, double bw) { return Cx(0, f * bw) / Cx(c * c - f * f, f * bw); };
            out[(size_t) h - 1] = (1.5 * peak(f1, 0.15 * f1) + 2.0 * peak(f2, 0.12 * f2) + 0.6 * peak(f3, 0.3 * f3) + 0.08) * (1.0 - 0.95 * peak(0.5 * f3, 0.1 * f3)) / std::pow(h, 0.8);
        }
    };
    Sound x((size_t) n);
    mouth(0, next);
    double power = 0;
    for (int i = 0; i < n; ++i) {
        if (i % hop == 0) { now = next; mouth((i + hop) / sr, next); }
        const double u = (double) (i % hop) / hop;
        const Cx turn = std::polar(1.0, TAU * std::fmod(i * hz / sr, 1.0));
        Cx z = 1; double v = 0;
        for (size_t h = 0; h < (size_t) top; ++h) { z *= turn; v += (z * (now[h] + u * (next[h] - now[h]))).imag(); }
        x[(size_t) i] = (float) v; power += v * v;
    }
    const double g = 1.5 / std::sqrt(power / n);
    for (float& v : x) v = (float) (0.6 * std::tanh(g * v));
    return x;
}

static Patch patch(const std::string& lines) { Patch p; std::string e; CHECK(p.fromText("ichor 1\n" + lines, &e), "test patch: %s", e.c_str()); return p; }

// A riddim-like voice: FM, a talking filter, a sharp peak, hard clipping, multiband compression, all from one LFO
static const char* kRiddim = R"(osc1.table = Analog Saw
osc1.level = 1
osc1.phase = 0
osc1.rand = 0
osc1.warp1 = FM C
osc1.warp1amt = 0.12
osc1.filter = On
osc1.ftype = Talkbox
osc1.cutoff = 900
osc1.res = 0.5
osc1.drive = 0.5
osc3.on = On
osc3.table = Init Shapes
osc3.level = 0
osc3.phase = 0
osc3.rand = 0
sub.on = On
sub.level = 0.6
lfo1.div = 1/4
lfo1.shape = 0,1,-0.35; 0.34,0,0; 0.44,0,0.3; 0.86,1,0; 1,0.9,0
mod = lfo1 -> osc1.var : 0.9
mod = lfo1 -> osc1.warp1amt : 0.2
filter.on = On
filter.type = Peak
filter.cutoff = 520
filter.res = 0.6
mod = lfo1 -> filter.cutoff : 0.23
global.volume = 0
global.velsens = 0
fx.dist.on = On
fx.dist.mode = Hard Clip
fx.dist.drive = 0.5
fx.comp.on = On
fx.comp.multiband = On
fx.comp.mix = 0.5
)";

static Sound play(const Patch& p, double sr, int note, double seconds, double bpm = 145) {
    auto e = std::make_unique<Engine>(); e->prepare(sr); e->loadPatch(p);
    auto ev = std::make_unique<EventList>(); ev->push({ 0, NoteEvent::On, note, 0.8f });
    Transport t; t.bpm = bpm; t.playing = true;
    Sound l((size_t) (seconds * sr)), r(l.size());
    for (size_t i = 0; i < l.size(); i += 256) {
        const int n = (int) std::min((size_t) 256, l.size() - i);
        t.ppq = (double) i / sr * bpm / 60;
        e->process(l.data() + i, r.data() + i, n, *ev, t); ev->clear();
    }
    for (size_t i = 0; i < l.size(); ++i) l[i] = 0.5f * (l[i] + r[i]);
    return l;
}
// Plays a table alone. seconds > 0: position goes from 0 to 1 in that time, as it was recorded; otherwise it stays at pos.
static Patch player(const TableData& t, double seconds, float pos = 0, int octave = 0) {
    Patch p = patch("osc1.own = On\nosc1.phase = 0\nosc1.rand = 0\nosc1.level = 1\nenv1.attack = 0\nglobal.velsens = 0\nglobal.volume = 0\nglobal.limiter = Off\nlfo1.sync = Off\nlfo1.shape = sawup\n");
    p.tables[0] = std::make_shared<const TableData>(t);
    p.values[(size_t) P::osc(0, P::OscPos)] = pos;
    p.values[(size_t) P::osc(0, P::OscOctave)] = (float) octave;
    if (seconds > 0) { p.values[(size_t) P::lfo(0, P::LfoRate)] = (float) (1 / seconds); p.routes[0] = { SrcLfo1, P::osc(0, P::OscPos), SrcNone, false }; p.values[(size_t) P::amt(0)] = 1; }
    return p;
}
static Patch withoutSub(Patch p) { p.values[(size_t) P::sub(P::SubLevel)] = 0; return p; }
static double rms(const Sound& x, size_t from = 0) { double e = 0; for (size_t i = from; i < x.size(); ++i) e += (double) x[i] * x[i]; return std::sqrt(e / (double) (x.size() - from)); }

// ------------------------------------------------------------------ tests

static TableData randomTable(uint32_t seed, int frames, int harmonics) {
    Rng g; g.seed(seed);
    TableData t; t.name = "Random " + std::to_string(seed); t.frames = frames; t.harmonics = harmonics;
    for (int f = 0; f < frames; ++f) for (int h = 0; h < harmonics; ++h) {
        const bool silent = g.uni() < 0.2f || (f % 3 == 1 && h > harmonics / 2);
        t.amp.push_back(silent ? 0 : (uint8_t) (1 + (int) (g.uni() * 254.9f))); t.phase.push_back(silent ? 0 : (uint8_t) (g.uni() * 255.9f));
    }
    t.amp[(size_t) harmonics - 1] = 200;                        // something at the very top, so that it cannot be shortened
    return t;
}

static void testCodec() {
    uint32_t seed = 1;
    for (const auto& [frames, harmonics] : { std::pair(1, 1), std::pair(64, 1023), std::pair(64, 460), std::pair(7, 33), std::pair(1, 1023), std::pair(64, 1) }) {
        const auto t = randomTable(seed++, frames, harmonics);
        const auto text = t.toText();
        TableData back; back.name = "before";
        CHECK(back.fromText(text) && back == t, "%dx%d does not come back", frames, harmonics);
        CHECK(back.toText() == text, "%dx%d: text changes on the second trip", frames, harmonics);
        CHECK(text.find('\n') == text.npos, "more than one line");
        Patch p; p.tables[1] = std::make_shared<const TableData>(t); p.values[(size_t) P::oscMore(1, P::OmOwn)] = 1;
        Patch q; std::string e;
        CHECK(q.fromText(p.toText(), &e) && q.tables[1] != nullptr && *q.tables[1] == t && q.toText() == p.toText(), "%dx%d inside a patch: %s", frames, harmonics, e.c_str());
    }
    {   // only what sounds costs space
        auto t = randomTable(40, 64, 460); const size_t full = t.toText().size();
        for (size_t i = 0; i < t.amp.size(); ++i) if (i % 460 >= 100) t.amp[i] = t.phase[i] = 0;
        t.amp[99] = 9;
        TableData back; const auto text = t.toText();
        CHECK(back.fromText(text) && back.harmonics == 100 && back.toText() == text, "silent top is not dropped (%d harmonics)", back.harmonics);
        CHECK(text.size() < 0.3 * (double) full, "%zu bytes of text for 100 harmonics, %zu for 460", text.size(), full);
        SAY("codec: 64x460 random %zu characters, its lowest 100 harmonics %zu\n", full, text.size());
        CHECK(full < 90000, "64x460 takes %zu characters", full);
    }
    {   // names cannot break the line
        auto t = randomTable(41, 2, 5); t.name = "  a|b\nc\r = \xC3\xA9 " + std::string(200, 'x') + "\xC3\xA9";
        TableData back; const auto text = t.toText();
        CHECK(back.fromText(text) && back.toText() == text && back.name.size() <= 64 && back.name.find('|') == std::string::npos && back.name.substr(0, 3) == "a b", "name '%s'", back.name.c_str());
    }
    CHECK(TableData {}.toText().empty() && ! TableData {}.valid(), "empty table");
    { TableData t = randomTable(42, 4, 9); t.phase.pop_back(); CHECK(! t.valid() && t.toText().empty() && buildTable(t) == nullptr, "inconsistent table"); }

    // Damage: every single changed, missing or doubled character has to be noticed, and nothing may touch the old contents.
    const auto good = randomTable(50, 3, 40); const auto text = good.toText(); const size_t body = text.rfind(' ') + 1, size = text.find('|') + 2;
    const auto before = randomTable(51, 2, 3);
    TableData t = before; Rng g; g.seed(99);
    auto refuses = [&](const std::string& s, const char* what) { const bool ok = t.fromText(s); CHECK(ok ? t == good : t == before, "accepted %s", what); if (ok) t = before; };      // a missing blank does no harm
    for (size_t i = size; i < text.size(); ++i) {
        auto s = text; const char c = "ABCxyz019+/"[g.next() % 11]; s[i] = s[i] == c ? '7' : c; refuses(s, "a changed character");
        s = text; s.erase(i, 1); refuses(s, "a missing character");
        s = text; s.insert(i, 1, 'A'); refuses(s, "an extra character");
        refuses(text.substr(0, i), "a cut-off table");
    }
    for (const char* s : { "", "|", "||", "|||", "a | 64x460 |", "a | 64x460 | ", "a | 0x5 | AAAA", "a | 65x5 | AAAA", "a | 64x1024 | AAAA", "a | 99999999999x2 | AAAA", "a | 4294967297x1 | AAAA", "a | -1x5 | AAAA",
                           "a | 1x | AAAA", "a | x1 | AAAA", "a | 1 x 1 | AAAA", "a | 1x1 | ====", "a | 1x1 | AAAAAAAA", "a | 1x1 | \xff\xfe\x80", "a | 1x1x1 | AAAA", "64x64" }) refuses(s, s);
    refuses("a | 1x1 | " + std::string(20'000'000, 'A'), "twenty megabytes for one harmonic");
    refuses(text.substr(0, body) + std::string(500, '/'), "wrong contents");
    const auto t0 = std::chrono::steady_clock::now();
    for (int k = 0; k < 4000; ++k) { std::string s = text; for (int j = 0; j < 1 + k % 9; ++j) s[g.next() % s.size()] = (char) (g.next() & 255); if (t.fromText(s)) { CHECK(t.valid() && buildTable(t) != nullptr, "accepted nonsense"); t = before; } }
    SAY("codec: 4000 damaged texts in %.0f ms\n", msSince(t0));
    { Patch p; std::string e; const auto line = "ichor 1\nosc1.cutoff = 500\nosc1.own = On\nosc1.owntable = " + text.substr(0, text.size() - 3) + "\nosc2.on = On\n";
      CHECK(! p.fromText(line, &e) && p.tables[0] == nullptr && p.values[(size_t) P::osc(1, P::OscOn)] == 1.f && e.find("line 4") != e.npos, "a damaged table must not take the rest of the patch with it: %s", e.c_str());
      CHECK(play(p, 48000, 48, 0.1).size() == 4800 && rms(play(p, 48000, 48, 0.1)) > 0.01, "OWN on without a table must play the factory table"); }
}

static void testTable() {
    const auto big = randomTable(60, 64, 1023);
    auto t0 = std::chrono::steady_clock::now();
    const auto w = buildTable(big);
    const double build = msSince(t0);
    SAY("build: 64x1023 in %.1f ms, %.1f MB\n", build, (double) w->data.size() * 4 / 1048576);
    CHECK(kSanitised || build < 100, "building takes %.0f ms", build);

    // Mips: same rules as the factory tables
    const auto sound = growl(48000, noteToHz(29), 60 / 145.0, 60 / 145.0);
    SliceSettings s; s.hz = noteToHz(29);
    const auto data = sliceTable(sound.data(), (int) sound.size(), s);
    const auto table = buildTable(data);
    CHECK(table != nullptr && table->frames == 64, "no table");
    double dc = 0, peak = 0, leak = -300, wrong = 0;
    for (int f = 0; f < table->frames; f += 7) {
        std::vector<Cx> full;
        for (int m = 0; m < Wavetable::kMips; ++m) {
            const int n = table->mipSize(m), top = 1024 >> m; const float* y = table->frame(m, f);
            CHECK(y[-1] == y[n - 1] && y[n] == y[0] && y[n + 2] == y[2], "guards of mip %d", m);
            std::vector<Cx> c((size_t) n);
            for (int i = 0; i < n; ++i) { c[(size_t) i] = y[i]; peak = std::max(peak, (double) std::abs(y[i])); }
            fft(c); for (auto& v : c) v /= n;
            if (m == 0) full = c;
            dc = std::max(dc, std::abs(c[0]));
            for (int h = top + 1; h <= n / 2; ++h) leak = std::max(leak, toDb(std::norm(c[(size_t) h])));
            for (int h = 1; h <= std::min(top, 1023); ++h) wrong = std::max(wrong, std::abs(c[(size_t) h] - full[(size_t) h]));
        }
    }
    CHECK(dc < 1e-4 && peak <= 1 && leak < -120 && wrong < 1e-5, "dc %.6f, peak %.3f, above the limit %.0f dB, mips differ by %.6f", dc, peak, leak, wrong);

    // As loud as the factory table it was made from, at every note, for tables of very different kinds
    for (const char* name : { "Analog Saw", "Growl 1", "Growl 2", "Vowels", "PWM", "FM 2-1", "Noise Cycle" }) {
        const auto original = patch(std::string("osc1.table = ") + name + "\nosc1.pos = 0\nosc1.phase = 0\nosc1.rand = 0\nosc1.level = 1\nglobal.velsens = 0\nglobal.volume = -12\nlfo1.shape = sawup\nlfo1.div = 1/2\nmod = lfo1 -> osc1.pos : 1\n");
        BounceSettings b; b.beats = 2;
        auto again = original; again.tables[0] = std::make_shared<const TableData>(bounceTable(original, b)); again.values[(size_t) P::oscMore(0, P::OmOwn)] = 1;
        for (int note : { 29, 53 }) {
            const auto x = play(original, 48000, note, 120 / 145.0), y = play(again, 48000, note, 120 / 145.0);
            const double d = 20 * std::log10(rms(y) / rms(x));
            SAY("loudness: %-12s note %d  own table %+.2f dB\n", name, note, d);
            CHECK(std::abs(d) < 1.5, "%s at note %d: the resampled table is %+.1f dB against the factory table", name, note, d);
        }
    }
}

static void testSlicing() {
    const double hz = noteToHz(29), beat = 60 / 145.0;
    for (const double sr : { 44100., 48000., 96000. }) for (const double move : { beat, beat / 4 }) {
        const auto x = growl(sr, hz, beat, move);
        SliceSettings s; s.sampleRate = sr; s.hz = hz;
        const auto t0 = std::chrono::steady_clock::now();
        const auto t = sliceTable(x.data(), (int) x.size(), s);
        const double ms = msSince(t0);
        CHECK(t.valid() && t.frames == 64 && t.harmonics > 440, "%.0f Hz: %d frames, %d harmonics", sr, t.frames, t.harmonics);
        const auto y = play(player(t, beat), sr, 29, beat);
        const auto m = compare(x, y, sr);
        char what[80]; std::snprintf(what, sizeof what, "sliced at %.0f, moves in %.0f ms", sr, move * 1000); print(what, m);
        SAY("    slicing took %.0f ms, text %zu characters\n", ms, t.toText().size());
        // The oscillator itself fades out what lies above 11 kHz for this note at 44.1 and 48 kHz
        for (size_t k = 0; k < kBands.size() - (sr < 90000 ? 1 : 0); ++k) CHECK(m.rms[k] < 1.0, "%.0f Hz, movement of %.0f ms: %.1f dB rms off around %.0f Hz", sr, move * 1000, m.rms[k], kBands[k]);
    }
    {   // Position at rest: partials on the harmonics, nothing between them; position creeping: no holes between frames
        const auto x = growl(96000, hz, beat, beat); SliceSettings s; s.sampleRate = 96000; s.hz = hz;
        const auto t = sliceTable(x.data(), (int) x.size(), s);
        const auto still = play(player(t, 0, 0.37f), 96000, 29, 1.0);
        double on = 0, between = 0;
        for (int h = 1; h < 400; ++h) for (const double off : { 0.0, 0.5 }) {
            Cx c = 0; const size_t n = 65536;
            for (size_t i = 0; i < n; ++i) c += (double) still[20000 + i] * (0.5 - 0.5 * std::cos(TAU * (double) i / (double) n)) * std::polar(1.0, -TAU * std::fmod((h + off) * hz / 96000 * (double) i, 1.0));
            (off > 0 ? between : on) += std::norm(c);
        }
        SAY("position at rest: between the harmonics %.0f dB\n", toDb(between / on));
        CHECK(between < 1e-6 * on, "energy between the harmonics: %.0f dB", toDb(between / on));

        const auto w = buildTable(t); double worst = 0;
        for (int f = 0; f + 1 < w->frames; ++f) {
            double a = 0, b = 0, mid = 0; const float* p = w->frame(0, f); const float* q = w->frame(0, f + 1);
            for (int i = 0; i < w->mipSize(0); ++i) { a += p[i] * p[i]; b += q[i] * q[i]; mid += 0.25 * (p[i] + q[i]) * (p[i] + q[i]); }
            worst = std::min(worst, toDb(mid / (0.5 * (a + b))));
        }
        SAY("halfway between frames: at worst %.2f dB\n", worst);
        CHECK(worst > -1.0, "%.1f dB lost halfway between two frames", worst);
    }
    {   // The first and last frame are whole cycles of what is inside the stretch, not half silence
        Sound x(48000); for (size_t i = 12000; i < 36000; ++i) x[i] = (float) (0.5 * std::sin(TAU * 100 * (double) i / 48000) + 0.25 * std::sin(TAU * 700 * (double) i / 48000));
        SliceSettings s; s.hz = 100; s.from = 0.25; s.to = 0.75; s.frames = 5;
        const auto t = sliceTable(x.data(), (int) x.size(), s);
        for (int f = 0; f < 5; ++f) { const auto* a = t.amp.data() + f * t.harmonics; CHECK(t.harmonics == 7 && a[0] == 255 && std::abs(a[6] - 237) <= 1 && a[1] + a[2] + a[3] + a[4] + a[5] == 0, "frame %d of a steady tone: %d %d %d ... %d", f, a[0], a[1], a[2], a[6]); }
        for (size_t f = 1; f < 5; ++f) CHECK(std::abs((int8_t) (t.phase[f * 7 + 6] - t.phase[6])) <= 1, "phase reference moves");
    }
    {   // What cannot work says so
        Sound x(48000); SliceSettings s; CHECK(! sliceTable(x.data(), 48000, s).valid(), "silence"); s.hz = 50; CHECK(! sliceTable(x.data(), 48000, s).valid(), "silence at a known pitch");
        x = growl(48000, 50, 0.1, 0.1); CHECK(! sliceTable(x.data(), 500, s).valid(), "half a cycle"); CHECK(! sliceTable(nullptr, 0, s).valid(), "nothing"); CHECK(sliceTable(x.data(), 970, s).valid(), "one cycle");
        s.from = 9; CHECK(! sliceTable(x.data(), (int) x.size(), s).valid(), "after the end"); s.from = 0; s.sampleRate = 0; CHECK(! sliceTable(x.data(), (int) x.size(), s).valid(), "no sample rate");
        s = {}; s.hz = 50; s.from = 0.05; s.to = 0.0501; s.frames = 500; const auto t = sliceTable(x.data(), (int) x.size(), s); CHECK(t.valid() && t.frames == 64, "a very short stretch grows to a cycle, frames are limited");
        for (float& v : x) v = NAN; (void) sliceTable(x.data(), (int) x.size(), s); (void) findPitch(x.data(), (int) x.size(), 48000);
    }
}

static void testPitch() {
    struct Tone { const char* name; double (*amp)(int); double noise; };
    const Tone tones[] { { "sine", [](int h) { return h == 1 ? 1.0 : 0.0; }, 0 }, { "saw", [](int h) { return 1.0 / h; }, 0 }, { "square", [](int h) { return h & 1 ? 1.0 / h : 0.0; }, 0 },
                         { "no fundamental", [](int h) { return h < 3 ? 0.0 : 1.0 / h; }, 0 }, { "weak odd harmonics", [](int h) { return (h & 1 ? 0.25 : 1.0) / h; }, 0 },
                         { "one strong formant", [](int h) { return 0.05 / h + std::exp(-2.0 * (h - 7) * (h - 7)); }, 0 }, { "noisy", [](int h) { return 1.0 / h; }, 0.3 } };
    double worst = 0;
    Rng g;
    for (const auto& tone : tones) for (const double hz : { 23.1, 43.6535, 110.7, 329.63, 987.77 }) for (const double sr : { 44100., 96000. }) {
        Sound x((size_t) (0.5 * sr)); const int top = (int) std::min(300.0, 0.45 * sr / hz);
        std::vector<std::array<double, 2>> a; for (int h = 1; h <= top; ++h) a.push_back({ tone.amp(h), g.uni() });
        for (size_t i = 0; i < x.size(); ++i) { const Cx turn = std::polar(1.0, TAU * std::fmod(hz / sr * (double) i, 1.0)); Cx z = 1; double v = tone.noise * g.bi(); for (const auto& q : a) { z *= turn; if (q[0] > 1e-9) v += q[0] * (z * std::polar(1.0, TAU * q[1])).imag(); } x[i] = (float) (0.2 * v); }
        const double cents = 1200 * std::log2(std::max(1.0, findPitch(x.data(), (int) x.size(), sr)) / hz);
        if (hz > 25) worst = std::max(worst, std::abs(cents));
        CHECK(std::abs(cents) < (hz > 25 ? 0.1 : 2), "%s of %.2f Hz at %.0f: %.2f cents off", tone.name, hz, sr, cents);
    }
    for (const double cents : { 0., 12., -35. }) for (const double move : { 0.1, 0.4 }) {       // not only notes that are in tune
        const double hz = 43.6535 * std::exp2(cents / 1200); const auto x = growl(48000, hz, 0.42, move);
        const double off = 1200 * std::log2(std::max(1.0, findPitch(x.data(), (int) x.size(), 48000)) / hz);
        worst = std::max(worst, std::abs(off)); CHECK(std::abs(off) < 0.15, "growl %+.0f cents from F1: %.2f cents off", cents, off);
        CHECK(findPitch(x.data(), (int) x.size(), 48000, 87.3) == 0 || std::abs(1200 * std::log2(findPitch(x.data(), (int) x.size(), 48000, 87.3) / 87.3)) < 101, "near is not respected");
    }
    Sound x(48000); for (float& v : x) v = 0.3f * g.bi();
    CHECK(findPitch(x.data(), 48000, 48000) == 0, "noise has a pitch of %.1f Hz", findPitch(x.data(), 48000, 48000));
    std::fill(x.begin(), x.end(), 0.f); CHECK(findPitch(x.data(), 48000, 48000) == 0, "silence has a pitch"); CHECK(findPitch(x.data(), 3, 48000) == 0 && findPitch(nullptr, 0, 48000) == 0, "nothing has a pitch");
    SAY("pitch: at worst %.3f cents off\n", worst);
}

static void testBounce() {
    const double beat = 60 / 145.0; const auto riddim = patch(kRiddim);
    BounceSettings b; int octave = 9;
    auto t0 = std::chrono::steady_clock::now();
    const auto first = bounceTable(riddim, b, &octave);
    SAY("bounce: %.0f ms for a beat, %dx%d, %zu characters\n", msSince(t0), first.frames, first.harmonics, first.toText().size());
    CHECK(first.valid() && octave == 0 && first.frames == 64 && first.harmonics > 460 && first.harmonics * noteToHz(29) < 20600, "%dx%d, octave %d", first.frames, first.harmonics, octave);
    CHECK(bounceTable(riddim, b) == first, "two bounces of the same patch differ");

    // The table plays what the patch played, and going round again changes little
    const auto x = play(withoutSub(riddim), 96000, 29, beat), y = play(player(first, beat), 96000, 29, beat);
    const auto m = compare(x, y, 96000); print("patch -> table", m);
    for (size_t k = 1; k < kBands.size(); ++k) CHECK(m.rms[k] < 2.0 && std::abs(m.mean[k]) < 1.0, "bounced growl is %.1f dB rms, %+.1f dB on average off around %.0f Hz", m.rms[k], m.mean[k], kBands[k]);
    TableData last = first; Sound before = y;
    for (int generation = 2; generation <= 4; ++generation) {
        last = bounceTable(player(last, beat), b, &octave);
        const auto z = play(player(last, beat), 96000, 29, beat);
        const auto step = compare(before, z, 96000), all = compare(y, z, 96000);
        char what[80]; std::snprintf(what, sizeof what, "generation %d against %d (%+.2f dB)", generation, generation - 1, step.level); print(what, step);
        std::snprintf(what, sizeof what, "generation %d against 1 (%+.2f dB)", generation, all.level); print(what, all);
        CHECK(std::abs(step.level) < 0.5, "generation %d is %+.2f dB louder", generation, step.level);
        for (size_t k = 1; k < kBands.size(); ++k) CHECK(step.mean[k] > -0.5 && step.rms[k] < 1.0, "generation %d around %.0f Hz: %+.2f dB, %.2f dB rms", generation, kBands[k], step.mean[k], step.rms[k]);
        before = z;
    }
    {   // skip starts where the sound is after that time
        BounceSettings s; s.skip = 0.5; s.beats = 0.5; const auto late = bounceTable(riddim, s);
        const Sound second(x.begin() + (long) (0.5 * beat * 96000), x.end());
        const auto d = compare(second, play(player(late, 0.5 * beat), 96000, 29, 0.5 * beat), 96000); print("second half of the beat", d);
        for (size_t k = 2; k < kBands.size(); ++k) CHECK(d.rms[k] < 2.0, "skip: %.1f dB rms off around %.0f Hz", d.rms[k], kBands[k]);
    }

    struct Case { const char* name; std::string lines; int octave; bool sounds = true; };
    const std::string fm = "osc1.table = Init Shapes\nosc3.on = On\nosc3.table = Init Shapes\nosc3.level = 0\nosc3.octave = -1\nosc1.warp1 = FM C\n";
    const Case cases[] {
        { "one octave down", "osc1.octave = -1\n", -1 }, { "two octaves down", "osc1.octave = -2\n", -2 }, { "an octave up", "osc1.octave = 1\n", 0 },
        { "second oscillator below", "osc2.on = On\nosc2.octave = -1\n", -1 }, { "second oscillator below at -54 dB", "osc2.on = On\nosc2.octave = -1\nosc2.level = 0.0015\n", 0 },
        { "a fifth above", "osc2.on = On\nosc2.semi = 7\n", -1 }, { "FM from below", fm + "osc1.warp1amt = 0.3\n", -1 }, { "FM from below, amount only routed", fm + "mod = macro1 -> osc1.warp1amt : 0.5\n", 0 },
        { "FM from a sub below", "osc1.warp1 = FM Sub\nosc1.warp1amt = 0.2\nsub.on = On\nsub.octave = -1\n", -1 }, { "growl torn from below", std::string(kRiddim) + "osc3.octave = -1\n", -1 },
        { "a sub below, not part of the table", "sub.on = On\nsub.octave = -1\n", 0 }, { "only the sub", "sub.on = On\nosc1.on = Off\n", 0, false }, { "nothing on", "osc1.on = Off\n", 0, false } };
    for (const auto& c : cases) {
        octave = 9; const auto t = bounceTable(patch(c.lines), b, &octave);
        CHECK(t.valid() == c.sounds && octave == c.octave, "%s: octave %d, want %d; %s", c.name, octave, c.octave, t.valid() ? "sounds" : "nothing to resample");
    }
    for (const char* lines : { "osc1.octave = -1\n", "osc2.on = On\nosc2.semi = 7\n" }) {        // and there it sounds as before
        const auto p = patch(std::string("osc1.phase = 0\nosc1.rand = 0\nosc2.phase = 0\nosc2.rand = 0\nosc1.table = Growl 1\nlfo1.shape = sawup\nmod = lfo1 -> osc1.pos : 1\nglobal.velsens = 0\n") + lines);
        const auto t = bounceTable(p, b, &octave); const auto d = compare(play(p, 96000, 29, beat), play(player(t, beat, 0, octave), 96000, 29, beat), 96000);
        print(lines[3] == '1' ? "table an octave down" : "table of a fifth", d);
        for (size_t k = 1; k < kBands.size(); ++k) CHECK(d.rms[k] < 1.5, "octave %d: %.1f dB rms off around %.0f Hz", octave, d.rms[k], kBands[k]);
    }
    {   // The sub stays out unless asked for, but goes on modulating
        BounceSettings s; s.withSub = true; const auto with = bounceTable(patch("sub.on = On\nsub.level = 1\nosc1.table = Analog Square\nosc1.level = 0.2\n"), s), without = bounceTable(patch("sub.on = On\nsub.level = 1\nosc1.table = Analog Square\nosc1.level = 0.2\n"), b);
        CHECK(with.amp[2] + 20 < without.amp[2], "sub: third harmonic at %d with it, %d without", with.amp[2], without.amp[2]);
    }
    {   // Pitch movement stays out of the table: the same sound with a drop at its start gives nearly the same frames
        const std::string lines = "osc1.table = Growl 1\nosc1.phase = 0\nosc1.rand = 0\nlfo1.shape = sawup\nmod = lfo1 -> osc1.pos : 1\nenv2.attack = 0\nenv2.decay = 0.15\nenv2.sustain = 0\nglobal.velsens = 0\n";
        for (const char* drop : { "mod = env2 -> global.pitch : 0.125\n", "mod = env2 -> osc1.pitch : 0.125\n", "global.tune = 40\n", "osc1.fine = -30\n" }) {
            const auto p = play(player(bounceTable(patch(lines), b), beat), 96000, 29, beat), q = play(player(bounceTable(patch(lines + drop), b), beat), 96000, 29, beat);
            const auto d = compare(p, q, 96000); print(drop, d);
            for (size_t k = 1; k < 6; ++k) CHECK(d.rms[k] < 2, "%s around %.0f Hz: %.1f dB rms", drop, kBands[k], d.rms[k]);
        }
    }
    CHECK(bounceTable(patch("arp.on = On\n"), b) == bounceTable(patch(""), b), "the arp takes part");
    for (BounceSettings s : { BounceSettings { 0, 145, 1 }, BounceSettings { 127, 145, 1 }, BounceSettings { 29, 0, 0 }, BounceSettings { 60, 1e9, 1e-9, 0, 1 } }) (void) bounceTable(riddim, s);
}

// Largest value above 3 kHz: a click in a low, dull tone
static double clicks(const Sound& x, double sr) {
    const double a = std::exp(-TAU * 3000 / sr); double worst = 0; std::array<double, 4> lp {};
    for (size_t i = 0; i < x.size(); ++i) { double v = x[i]; for (auto& s : lp) { s += (1 - a) * (v - s); v -= s; } if (i > (size_t) (0.05 * sr)) worst = std::max(worst, std::abs(v)); }
    return worst;
}

static void testEngine() {
    const auto growlTable = std::make_shared<const TableData>(bounceTable(patch(kRiddim), {}));
    {   // A table that is not played changes nothing, bit for bit; neither does OWN without a table
        for (const char* lines : { "", kRiddim, "osc1.table = Vowels\nosc1.unison = 5\nmod = lfo1 -> osc1.pos : 1\nosc2.on = On\nosc2.table = Growl 2\n" }) {
            const auto plain = patch(lines); auto with = plain, empty = plain;
            for (size_t i = 0; i < 3; ++i) { with.tables[i] = growlTable; empty.values[(size_t) P::oscMore((int) i, P::OmOwn)] = 1; }
            const auto x = play(plain, 48000, 41, 0.6);
            CHECK(play(with, 48000, 41, 0.6) == x, "a table that is not switched on is heard"); CHECK(play(empty, 48000, 41, 0.6) == x, "OWN without a table is heard");
            with.values[(size_t) P::oscMore(0, P::OmOwn)] = 1; CHECK(play(with, 48000, 41, 0.6) != x, "OWN does nothing");
        }
    }
    // Swapping tables, OWN and patches under a held note. All tables hold the same soft tone, so any click is the swap's.
    Sound tone(48000); for (size_t i = 0; i < tone.size(); ++i) tone[i] = (float) (0.5 * std::sin(TAU * 100 * (double) i / 48000));
    SliceSettings one; one.hz = 100; one.frames = 1; auto soft = sliceTable(tone.data(), 48000, one);
    for (const double sr : { 44100., 48000., 96000., 192000. }) {
        auto p = patch("osc1.table = Init Shapes\nosc1.phase = 0\nosc1.rand = 0\nosc1.level = 1\nglobal.velsens = 0\nglobal.volume = 0\n");
        p.tables[0] = std::make_shared<const TableData>(soft);
        const auto quiet = clicks(play(p, sr, 40, 0.6), sr);
        for (const int what : { 0, 1, 2 }) {
            auto e = std::make_unique<Engine>(); e->prepare(sr); e->loadPatch(p);
            auto ev = std::make_unique<EventList>(); ev->push({ 0, NoteEvent::On, 40, 0.8f }); Transport t; Sound x; std::vector<float> l(700), r(700); Rng g; g.seed(5);
            const int own = P::oscMore(0, P::OmOwn);
            if (what > 0) e->setParamNorm(own, 1);
            for (int k = 0; (double) x.size() < 0.6 * sr; ++k) {
                if (k % 3 == 2) {
                    if (what == 0) e->setParamNorm(own, e->getParamNorm(own) > 0.5f ? 0.f : 1.f);                  // OWN on and off
                    else { auto other = soft; other.name = std::to_string(k); auto q = p; q.tables[0] = what == 1 || k % 2 ? std::make_shared<const TableData>(other) : nullptr; e->setStructure(q); }   // another table, or none
                }
                const int n = 1 + (int) (g.uni() * 699); e->process(l.data(), r.data(), n, *ev, t); ev->clear(); x.insert(x.end(), l.begin(), l.begin() + n);
            }
            const double c = clicks(x, sr), level = rms(x, (size_t) (0.1 * sr));
            SAY("%.0f Hz, swapping %s: %.1f dB above 3 kHz (%.1f without), level %.3f\n", sr, what == 0 ? "OWN" : (what == 1 ? "tables" : "a table and none"), 20 * std::log10(c), 20 * std::log10(quiet), level);
            CHECK(c < std::max(0.004, 2 * quiet), "%.0f Hz: swap %d clicks, %.4f against %.4f", sr, what, c, quiet); CHECK(level > 0.1, "swap %d silences the note", what);
        }
    }
    // Everything at once from two threads while notes sound: stays finite and in range, and (address sanitizer) reads nothing that was freed
    std::vector<std::shared_ptr<const TableData>> pool { growlTable, std::make_shared<const TableData>(soft), std::make_shared<const TableData>(randomTable(7, 64, 1023)), std::make_shared<const TableData>(randomTable(8, 1, 1)), std::make_shared<const TableData>(randomTable(9, 33, 200)), nullptr };
    std::vector<std::thread> threads; std::atomic<int> bad { 0 };
    for (const double sr : { 44100., 48000., 96000., 192000. }) threads.emplace_back([&, sr] {
        auto e = std::make_unique<Engine>(); e->prepare(sr);
        std::atomic<bool> stop { false };
        auto host = [&](uint32_t seed) { Rng u; u.seed(seed); while (! stop) {
            Patch p = patch(u.uni() < 0.5f ? kRiddim : "osc2.on = On\nosc3.on = On\nosc3.unison = 9\nosc2.warp1 = Sync\nosc2.warp1amt = 0.4\nmod = lfo1 -> osc2.pos : 1\nmod = lfo2 -> osc3.pos : 0.7\n");
            for (size_t i = 0; i < 3; ++i) { p.tables[i] = pool[u.next() % pool.size()]; if (p.tables[i] != nullptr && u.uni() < 0.5f) { auto copy = *p.tables[i]; copy.name += "'"; p.tables[i] = std::make_shared<const TableData>(copy); } p.values[(size_t) P::oscMore((int) i, P::OmOwn)] = u.uni() < 0.7f; }
            if (u.uni() < 0.3f) e->loadPatch(p); else { e->setStructure(p); for (int i = 0; i < 3; ++i) e->setParamNorm(P::oscMore(i, P::OmOwn), u.uni() < 0.7f); }
            std::this_thread::sleep_for(std::chrono::microseconds(500)); } };
        std::thread a(host, (uint32_t) sr), b(host, (uint32_t) sr + 1);
        auto ev = std::make_unique<EventList>(); Transport t; std::vector<float> l(900), r(900); Rng g; g.seed((uint32_t) sr + 2);
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        for (int k = 0; std::chrono::steady_clock::now() < until; ++k) {
            if (k % 7 == 0) { ev->push({ 0, NoteEvent::On, 24 + (int) (g.uni() * 60), 0.8f }); ev->push({ 3, NoteEvent::Off, 24 + (int) (g.uni() * 60), 0 }); }
            const int n = 1 + (int) (g.uni() * 899); e->process(l.data(), r.data(), n, *ev, t); ev->clear();
            for (int i = 0; i < n; ++i) if (! (std::abs(l[(size_t) i]) <= 1.f && std::abs(r[(size_t) i]) <= 1.f)) ++bad;
        }
        stop = true; a.join(); b.join();
    });
    for (auto& t : threads) t.join();
    CHECK(bad == 0, "%d samples out of range while tables were swapped", bad.load());
}

int main(int argc, char** argv) {
    verbose = argc > 1 && std::strcmp(argv[1], "--measure") == 0;
    testCodec();
    testTable();
    testSlicing();
    testPitch();
    testBounce();
    testEngine();
    std::printf("resample: %d failures\n", fails);
    return fails != 0;
}
