// Mouth: formants where the table says, equal loudness of the shapes, the order by position, hits, time and song, glide, body, clicks, block sizes, cost.
#include "FxBench.h"
#include "dsp/fx/Mouth.h"

static Values mouth(std::initializer_list<std::pair<int, float>> set) { auto v = defaults(P::FxMouth); for (auto [k, x] : set) v[(size_t) k] = x; return v; }
static Stereo render(Stereo s, const Values& p, double sr, int block = kCtl, const Edit& e = {}) { auto fx = makeMouth(); fx->prepare(sr); run(*fx, s, p, block, e); return s; }
static int shapeOf(const char* n) { for (int i = 0; i < kNumMouths; ++i) if (mouthNames()[(size_t) i] == n) return i; return -1; }

static void formants() {
    std::printf("Formants: gain measured with sines against the curve the display draws, dB\n");
    double worst = 0;
    for (double sr : kRates) for (int m = 0; m < kNumMouths; ++m) {
        const auto p = mouth({ { P::MouClock, 0 }, { P::MouCount, 1 }, { P::MouShape1, (float) m }, { P::MouDrive, 0 }, { P::MouSharp, 0.6f } });
        const auto n = (size_t) (sr * 0.5);
        for (double hz : { 90.0, 270.0, 730.0, 1090.0, 2290.0, 5000.0 }) {
            const Vec x = sine(hz, sr, n, 0.01f); const auto y = render({ x, x }, p, sr);
            const double got = db(part(y.l, hz, sr, n / 2, n / 2) / part(x, hz, sr, n / 2, n / 2)), want = mouthDb(p.data(), { 0, 0, 1 }, (float) hz, sr);
            if (want > -40) { worst = std::max(worst, std::abs(got - want)); CHECK(std::abs(got - want) < 0.3, "%s at %.0f Hz, rate %.0f: %.2f, curve %.2f", mouthNames()[(size_t) m].c_str(), hz, sr, got, want); }
        }
    }
    std::printf("  largest difference %.3f dB\n", worst);
    // A vowel is told by its first two formants: both stand out of their surroundings.
    struct Two { const char* n; float a, b, gap; };
    for (const auto& v : { Two { "AH", 730, 1090, 890 }, Two { "EE", 270, 2290, 900 }, Two { "EH", 530, 1840, 1000 }, Two { "OO", 300, 870, 520 }, Two { "ER", 490, 1350, 850 } }) {
        const auto p = mouth({ { P::MouClock, 0 }, { P::MouShape1, (float) shapeOf(v.n) }, { P::MouSharp, 0.7f }, { P::MouBody, 0 } });
        const float a = mouthDb(p.data(), { 0, 0, 1 }, v.a, 48000), b = mouthDb(p.data(), { 0, 0, 1 }, v.b, 48000), g = mouthDb(p.data(), { 0, 0, 1 }, v.gap, 48000);
        std::printf("  %-3s %4.0f Hz %+.1f, %4.0f Hz %+.1f, between them %+.1f dB\n", v.n, v.a, a, v.b, b, g); CHECK(a - g > 8 && b - g > 5, "%s does not stand out", v.n);
    }
}

static void loudnesses() {
    std::printf("Loudness against the input, mean of ten notes from F1 to F2, clipped sawtooth, LU:");
    for (int m = 0; m < kNumMouths; ++m) {
        double sum = 0; int c = 0;
        for (double hz : { 43.65, 46.25, 49.0, 51.9, 55.0, 58.3, 61.7, 65.4, 73.4, 87.3 }) {
            Stereo s; s.l = saw(hz, 48000, 36000, 0.9f); for (auto& x : s.l) x = std::clamp(x * 2, -0.35f, 0.35f);
            s.r = s.l; const double in = loudness(s.l, 48000, 12000);
            sum += loudness(render(s, mouth({ { P::MouClock, 0 }, { P::MouCount, 1 }, { P::MouShape1, (float) m }, { P::MouDrive, 0 }, { P::MouBody, 0 } }), 48000).l, 48000, 12000) - in; ++c;
        }
        const double want = m == 0 ? -5 : (m == kNumMouths - 1 ? -2 : -1); std::printf(" %s %.1f", mouthNames()[(size_t) m].c_str(), sum / c);
        CHECK(std::abs(sum / c - want) < 0.6, "%s is %.2f LU, should be %.0f", mouthNames()[(size_t) m].c_str(), sum / c, want);
    }
    std::printf("\n");
}

static void order() {
    std::printf("The order\n");
    auto at = [](Values p, Transport t) { return mouthPlace(p.data(), t); };
    // by position: every shape once, in the order they stand in
    auto p = mouth({ { P::MouClock, 0 }, { P::MouCount, 5 }, { P::MouGlide, 0 } });
    for (int i = 0; i < 5; ++i) { p[P::MouPos] = (float) i / 4; const auto m = at(p, {}); CHECK((m.blend < 0.5f ? m.from : m.to) == i, "position %d", i); }
    p[P::MouGlide] = 1; p[P::MouPos] = 0.125f; CHECK(std::abs(at(p, {}).blend - 0.5f) < 1e-5f, "half way");
    // by hits: one further with each, round and round
    p = mouth({ { P::MouClock, 1 }, { P::MouCount, 3 }, { P::MouGlide, 0 } });
    for (int h = 0; h < 7; ++h) { Transport t; t.hits.fill(h); t.sinceHit = 0.3; CHECK(at(p, t).to == h % 3 && at(p, t).blend >= 1, "hit %d", h); }
    p[P::MouPos] = 0.5f; { Transport t; t.hits.fill(0); CHECK(at(p, t).to == 1, "turned order"); }
    // inside a note: 1/8 each, over and over, or once
    p = mouth({ { P::MouClock, 2 }, { P::MouCount, 4 }, { P::MouGlide, 0.5f }, { P::MouDiv, 12 } });
    for (int k = 0; k < 9; ++k) { Transport t; t.sinceHit = 0.5 * k + 0.4; CHECK(at(p, t).to == k % 4 && at(p, t).blend >= 1, "note step %d", k); t.sinceHit = 0.5 * k + 0.125; if (k > 0) CHECK(std::abs(at(p, t).blend - 0.5f) < 1e-4f && at(p, t).from == (k + 3) % 4, "glide %d", k); }
    p[P::MouClock] = 3; { Transport t; t.sinceHit = 7; CHECK(at(p, t).to == 3 && at(p, t).blend >= 1, "stays on the last"); }
    // by the song
    p[P::MouClock] = 4; { Transport t; t.playing = true; t.ppq = 17.2; t.sinceHit = 0; CHECK(at(p, t).to == 2, "song: %d", at(p, t).to); t.ppq = -0.3; CHECK(at(p, t).to == 3, "before the start: %d", at(p, t).to); }
}

static void clicksAndBlocks() {
    std::printf("Changes while it sounds\n");
    const double sr = 48000; const auto n = (size_t) sr; const Vec x = saw(55, sr, n, 0.35f, 1500);
    // a sound without anything above 1.5 kHz: what appears above 9 kHz is the change itself
    const auto still = render({ x, x }, mouth({ { P::MouClock, 0 }, { P::MouDrive, 0 } }), sr);
    const auto hop = render({ x, x }, mouth({ { P::MouClock, 2 }, { P::MouGlide, 0 }, { P::MouDrive, 0 }, { P::MouDiv, 18 } }), sr, kCtl, [&](size_t i, Values&, Transport& t) { t.sinceHit = (double) i / sr * 145 / 60; });
    const double level = db(rms(hop.l, 2000)), a = clickLevel(still.l, sr, 9000, 4800) - level, b = clickLevel(hop.l, sr, 9000, 4800) - level;
    std::printf("  shapes jump every 1/32: loudest millisecond above 9 kHz %.1f dB under the sound, standing still %.1f\n", -b, -a); CHECK(b < -42, "click %.1f", b);
    // Block sizes: with the shape standing still every size gives the same; a moving one is followed in steps of the block, as every modulation is.
    const auto p = mouth({ { P::MouClock, 0 }, { P::MouPos, 0.4f } }); const auto one = render({ x, x }, p, sr, 32), other = render({ x, x }, p, sr, 0);
    double off = 0; for (size_t i = 0; i < n; ++i) off = std::max(off, (double) std::abs(one.l[i] - other.l[i])); std::printf("  other block sizes: largest difference %.1f dBFS\n", db(off)); CHECK(off < 1e-4, "block sizes differ by %g", off);
    // left and right on their own
    const Vec quiet(n); const auto left = render({ x, quiet }, mouth({}), sr); CHECK(peak(left.r) == 0, "leaks to the right: %g", peak(left.r));
    // MIX 0 changes nothing, a tail ends
    const auto dry = render({ x, x }, mouth({ { P::MouMix, 0 } }), sr); CHECK(dry.l == x, "MIX 0");
    Vec burst = x; std::fill(burst.begin() + (long) n / 2, burst.end(), 0.f); const auto tail = render({ burst, burst }, mouth({ { P::MouSharp, 1 } }), sr);
    const double left_ = peak(tail.l, n / 2 + (size_t) (0.4 * sr)); std::printf("  sharpest mouth, 0.4 s after the sound: %.0f dBFS\n", db(left_)); CHECK(left_ < 1e-5, "tail %.1f dBFS", db(left_));
}

static void body() {
    const double sr = 48000; const Vec x = sine(87.3, sr, 48000, 0.2f); double was = -99;
    std::printf("BODY, 87 Hz through AH:");
    for (float b : { 0.f, 0.25f, 0.5f, 0.75f, 1.f }) { const double g = db(part(render({ x, x }, mouth({ { P::MouClock, 0 }, { P::MouShape1, 5 }, { P::MouBody, b }, { P::MouDrive, 0 } }), sr).l, 87.3, sr, 24000, 24000) / 0.2); std::printf(" %.1f", g); CHECK(g > was + 1, "not rising"); was = g; }
    std::printf(" dB\n"); CHECK(was > 3 && was < 9, "full body %.1f dB", was);
}

int main() {
    formants(); loudnesses(); order(); clicksAndBlocks(); body();
    std::printf("Random blocks\n"); abuse(makeMouth, P::FxMouth, 400);
    std::printf("Cost at 48 kHz: %.2f %% of a core\n", cost(makeMouth, defaults(P::FxMouth)));
    std::printf("%d failures\n", fails); return fails != 0;
}
