// Grinder: what each part does to a sound (dirt, bands, filter, the clean low), level, clicks, sample rates, block sizes, cost.
#include "FxBench.h"

static Values grind(std::initializer_list<std::pair<int, float>> set) { auto v = defaults(P::FxGrind); for (auto [k, x] : set) v[(size_t) k] = x; return v; }
static Stereo render(Stereo s, const Values& p, double sr, int block = kCtl, const Edit& e = {}) { auto fx = makeGrinder(); fx->prepare(sr); run(*fx, s, p, block, e); return s; }
static double partials(const Vec& y, double hz, double sr, int from, int to, size_t a, size_t n) { double e = 0; for (int h = from; h <= to; ++h) { const double q = part(y, h * hz, sr, a, n); e += q * q; } return std::sqrt(e); }

static void stages() {
    std::printf("Stages: overtones 2 to 40 of a 110 Hz sine against the fundamental, dB\n");
    const double sr = 48000, hz = 110; const auto n = (size_t) sr; const Vec x = sine(hz, sr, n, 0.3f);
    auto dirt = [&](const Values& p) { const auto y = render({ x, x }, p, sr); return db(partials(y.l, hz, sr, 2, 40, n / 2, n / 2) / part(y.l, hz, sr, n / 2, n / 2)); };
    const auto off = grind({ { P::GriType1, 0 }, { P::GriType2, 0 }, { P::GriType3, 0 } });
    const double none = dirt(off); std::printf("  all stages off %.1f\n", none); CHECK(none < -80, "dirt without a stage: %.1f", none);
    const double one = dirt(grind({ { P::GriType2, 0 }, { P::GriType3, 0 } })), three = dirt(grind({})); std::printf("  one stage %.1f, three stages %.1f\n", one, three);
    CHECK(three > one + 6, "three stages %.1f, one %.1f", three, one);
    for (int t = 1; t < (int) grindStageNames().size(); ++t) {
        const auto y = render({ x, x }, grind({ { P::GriType1, (float) t }, { P::GriDrive1, 0.7f }, { P::GriType2, 0 }, { P::GriType3, 0 } }), sr); const double l = loudness(y.l, sr, n / 2) - loudness(x, sr, n / 2);
        CHECK(std::abs(l) < 9, "%s: %.1f LU against the input", grindStageNames()[(size_t) t].c_str(), l);
    }
}

static void squash() {
    std::printf("Compressor between two stages: range of a sound that swells over 40 dB, dB\n");
    const double sr = 48000; const auto n = (size_t) (2 * sr); Vec x = saw(110, sr, n, 0.5f); for (size_t i = 0; i < n; ++i) x[i] *= (float) std::pow(10.0, -2.0 * std::abs(2.0 * (double) i / (double) n - 1));
    // both shapers all but clean, so that only the compressor shows
    auto range = [&](float up, float down) { const auto y = render({ x, x }, grind({ { P::GriType1, 2 }, { P::GriDrive1, 0 }, { P::GriType2, 2 }, { P::GriDrive2, 0 }, { P::GriType3, 0 }, { P::GriFilt, 0 }, { P::GriUp, up }, { P::GriDown, down } }), sr);
        return db(rms(y.l, n / 2 - 2400, n / 2 + 2400) / rms(y.l, 4800, 9600)); };
    const double a = range(0, 0), u = range(1, 0), d = range(0, 1), b = range(1, 1); std::printf("  neither %.1f, UP %.1f, DOWN %.1f, both %.1f\n", a, u, d, b);
    CHECK(u < a - 10 && d < a - 6 && b < u && b < d, "the range does not shrink");
    Vec s = saw(110, sr, n, 0.5f); std::fill(s.begin() + (long) n / 2, s.end(), 0.f); const auto y = render({ s, s }, grind({ { P::GriUp, 1 }, { P::GriTime, 1 } }), sr);
    const double tail = db(peak(y.l, n / 2 + (size_t) (0.4 * sr))); std::printf("  0.4 s after the sound: %.0f dBFS\n", tail); CHECK(tail < -100, "the tail does not end: %.1f", tail);
}

static void lows() {
    std::printf("KEEP LOW: a 45 Hz sine with a growl above it\n");
    const double sr = 48000; const auto n = (size_t) (2 * sr); const Vec low = sine(45, sr, n, 0.3f), high = saw(180, sr, n, 0.3f); Vec x = low; for (size_t i = 0; i < n; ++i) x[i] += high[i];
    for (float keep : { 80.f, 120.f }) {
        const auto y = render({ x, x }, grind({ { P::GriKeep, keep } }), sr); const double tone = db(part(y.l, 45, sr, n / 2, n / 2) / 0.3), second = db(part(y.l, 90, sr, n / 2, n / 2) / 0.3);
        std::printf("  below %.0f Hz: the sine keeps %.2f dB of its level, its first overtone lies at %.0f dB\n", keep, tone, second); CHECK(std::abs(tone) < 1 && second < -30, "the low end is not clean");
    }
    // a growl on its own makes no new lows: two partials 45 Hz apart
    Vec two = sine(315, sr, n, 0.25f); { const Vec b = sine(360, sr, n, 0.25f); for (size_t i = 0; i < n; ++i) two[i] += b[i]; }
    const double held = db(part(render({ two, two }, grind({ { P::GriKeep, 90 } }), sr).l, 45, sr, n / 2, n / 2)), open = db(part(render({ two, two }, grind({ { P::GriKeep, 20 } }), sr).l, 45, sr, n / 2, n / 2));
    std::printf("  the difference tone of 315 and 360 Hz: %.0f dBFS with KEEP LOW at 90 Hz, %.0f at 20 Hz\n", held, open); CHECK(held < open - 15, "difference tones in the clean lows");
}

static void filters() {
    std::printf("Filter between the stages, moving\n");
    const double sr = 48000; const auto n = (size_t) sr; const Vec x = saw(55, sr, n, 0.35f);
    auto top = [&](const Vec& y) { return db(partials(y, 55, sr, 28, 60, n / 2, n / 2) / partials(y, 55, sr, 2, 10, n / 2, n / 2)); };          // 1.5 to 3.3 kHz against 110 to 550 Hz
    for (int kind = 1; kind < kNumGrindFilters; ++kind) {
        auto p = grind({ { P::GriFilt, (float) kind }, { P::GriRes, 0.7f }, { P::GriSpread, 0 }, { P::GriUp, 0 }, { P::GriDown, 0 }, { P::GriDrive2, 0 }, { P::GriDrive3, 0 }, { P::GriType2, 2 }, { P::GriType3, 0 } });
        p[P::GriFreq] = 400; const double a = top(render({ x, x }, p, sr).l); p[P::GriFreq] = 2500; const double b = top(render({ x, x }, p, sr).l);
        std::printf("  %-5s at 400 Hz: 1.5 to 3.3 kHz lie %5.1f dB against 110 to 550 Hz, at 2500 Hz %5.1f\n", grindFilterNames()[(size_t) kind].c_str(), a, b);
        CHECK(kind == GfNotch ? b < a - 3 : b > a + 6, "%s does not move the sound", grindFilterNames()[(size_t) kind].c_str());
    }
    // fast moves of the frequency: no clicks
    const Vec soft = saw(55, sr, n, 0.2f, 1200); auto clean = grind({ { P::GriType1, 2 }, { P::GriDrive1, 0 }, { P::GriType2, 2 }, { P::GriDrive2, 0 }, { P::GriType3, 0 }, { P::GriUp, 0 }, { P::GriDown, 0 } });
    const auto y = render({ soft, soft }, clean, sr, kCtl, [&](size_t i, Values& v, Transport&) { v[P::GriFreq] = (i / 1600) % 2 ? 300.f : 3000.f; });
    const double c = clickLevel(y.l, sr, 11000, 4800) - db(rms(y.l, 4800)); std::printf("  jumps between 300 and 3000 Hz: loudest millisecond above 11 kHz %.0f dB under the sound\n", -c); CHECK(c < -36, "click %.1f", c);
}

static void ratesAndBlocks() {
    std::printf("Sample rates and block sizes\n");
    double ref = 0;
    for (double sr : kRates) { const Vec x = saw(55, sr, (size_t) sr, 0.35f, 12000); const double l = loudness(render({ x, x }, grind({}), sr).l, sr, (size_t) sr / 2); if (ref == 0) ref = l; std::printf("  %.0f Hz %.2f LUFS\n", sr, l); CHECK(std::abs(l - ref) < 1, "level depends on the rate"); }
    const double sr = 48000; const Vec x = saw(55, sr, 48000, 0.35f); const auto a = render({ x, x }, grind({}), sr, 32), b = render({ x, x }, grind({}), sr, 0);
    double off = 0; for (size_t i = 0; i < x.size(); ++i) off = std::max(off, (double) std::abs(a.l[i] - b.l[i])); std::printf("  other block sizes: largest difference %.1f dBFS\n", db(off)); CHECK(off < 0.02, "block sizes differ by %g", off);
    const auto dry = render({ x, x }, grind({ { P::GriMix, 0 } }), sr); CHECK(dry.l == x, "MIX 0 changes the sound");
    // switching a stage while it sounds
    const Vec s = saw(55, sr, 48000, 0.2f, 1200); const auto y = render({ s, s }, grind({ { P::GriType1, 2 }, { P::GriDrive1, 0 }, { P::GriType2, 2 }, { P::GriDrive2, 0 }, { P::GriUp, 0 }, { P::GriDown, 0 }, { P::GriType3, 0 }, { P::GriFilt, 0 } }), sr, kCtl, [&](size_t i, Values& v, Transport&) { v[P::GriType2] = (i / 4800) % 2 ? 2.f : 0.f; });
    const double c = clickLevel(y.l, sr, 11000, 4800) - db(rms(y.l, 4800)); std::printf("  a stage switched on and off: loudest millisecond above 11 kHz %.0f dB under the sound\n", -c); CHECK(c < -45, "click %.1f", c);
}

int main() {
    stages(); squash(); lows(); filters(); ratesAndBlocks();
    std::printf("Random blocks\n"); abuse(makeGrinder, P::FxGrind, 60);
    std::printf("Cost at 48 kHz: %.2f %% of a core\n", cost(makeGrinder, defaults(P::FxGrind)));
    std::printf("%d failures\n", fails); return fails != 0;
}
