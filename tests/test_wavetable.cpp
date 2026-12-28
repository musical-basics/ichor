// Wavetable bank: levels, band limits, mip agreement, motion between frames, table identity, and concurrent building.
// "--threads" runs only the concurrency part, on a cold bank (use it with -fsanitize=thread).
#include "dsp/Wavetable.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <thread>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using Cx = std::complex<double>;
constexpr double TAU = 6.283185307179586;
#if defined(__has_feature)
 #if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
  #define ICHOR_SANITISED 1
 #endif
#endif
#ifdef ICHOR_SANITISED
constexpr bool kSanitised = true;
#else
constexpr bool kSanitised = false;
#endif

// Harmonic h of the result is the sine-convention amplitude: x = sum Im(c[h] e^{i 2 pi h t}); [0] is DC, [n/2] Nyquist.
static std::vector<Cx> harmonics(const float* x, int n) {
    std::vector<Cx> a((size_t) n);
    for (int i = 0, j = 0; i < n; ++i) {
        a[(size_t) j] = x[i];
        int bit = n >> 1;
        for (; bit > 0 && (j & bit) != 0; bit >>= 1) j ^= bit;
        j |= bit;
    }
    for (int len = 2; len <= n; len *= 2) {
        std::vector<Cx> w((size_t) len / 2);
        for (int k = 0; k < len / 2; ++k) w[(size_t) k] = std::polar(1.0, -TAU * k / len);
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < len / 2; ++k) {
                Cx& u = a[(size_t) (i + k)]; Cx& v = a[(size_t) (i + k + len / 2)];
                const Cx t = v * w[(size_t) k];
                v = u - t; u += t;
            }
    }
    std::vector<Cx> c((size_t) n / 2 + 1);
    c[0] = a[0] / (double) n;
    for (int h = 1; h <= n / 2; ++h) c[(size_t) h] = a[(size_t) h] * Cx(0, 2.0 / n);
    return c;
}
static double toDb(double x) { return 20 * std::log10(std::max(x, 1e-12)); }
static double rmsOf(const float* x, int n) { double e = 0; for (int i = 0; i < n; ++i) e += (double) x[i] * x[i]; return std::sqrt(e / n); }
static int indexOf(const char* name) {
    for (int i = 0; i < WavetableBank::count(); ++i) if (wavetableNames()[(size_t) i] == name) return i;
    CHECK(false, "no table called %s", name);
    return 0;
}
static double hermite(const float* t, double x) {
    const int i = (int) x;
    const double f = x - i, a = t[i - 1], b = t[i], c = t[i + 1], d = t[i + 2];
    return b + f * (0.5 * (c - a) + f * (a - 2.5 * b + 2 * c - 0.5 * d + f * (1.5 * (b - c) + 0.5 * (d - a))));
}

static void testMipFor() {
    for (double inc = 1e-6; inc < 0.4999; inc *= 1.0007) {
        const int m = Wavetable::mipFor((float) inc);
        CHECK(m >= 0 && m < Wavetable::kMips, "mip range at %g", inc);
        CHECK((1024 >> m) * (double) (float) inc < 0.5, "mip %d lets harmonic %d pass Nyquist at %g", m, 1024 >> m, inc);
        CHECK(m == 0 || (1024 >> (m - 1)) * (double) (float) inc >= 0.5, "mip %d is duller than needed at %g", m, inc);
    }
    for (int k = 1; k <= 11; ++k) CHECK(Wavetable::mipFor(std::ldexp(1.f, -k - 1)) == std::max(0, 11 - k), "exact boundary 2^-%d", k + 1);
    CHECK(Wavetable::mipFor(0) == 0, "zero");
    CHECK(Wavetable::mipFor(-0.01f) == Wavetable::mipFor(0.01f), "negative increments (through-zero FM)");
    for (float bad : { 0.5f, 3.f, 1e30f, INFINITY, NAN }) CHECK(Wavetable::mipFor(bad) == Wavetable::kMips - 1, "out of range %g", (double) bad);
}

// Magnitude spectra at five positions, for telling tables apart by ear rather than by phase
struct Fingerprint { std::vector<double> v; };

static Fingerprint testTable(int index) {
    const char* name = wavetableNames()[(size_t) index].c_str();
    const auto t0 = std::chrono::steady_clock::now();
    const Wavetable* t = WavetableBank::instance().ensure(index);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const double mb = (double) (t->data.size() * sizeof(float)) / 1048576.0;
    CHECK(t->frames >= 2 && t->frames <= 64, "%s: %d frames", name, t->frames);
    CHECK(mb < 1.6, "%s: %.2f MB", name, mb);
    if (! kSanitised) CHECK(ms < 200, "%s: %.0f ms", name, ms);        // ~40 ms is the goal on an M-series core; the margin is for loaded machines

    const auto raw = generateWavetable(index);
    CHECK((int) raw.size() == t->frames, "%s: raw frame count", name);

    double rmsLo = 9, rmsHi = 0, peakHi = 0, dcHi = 0, leakHi = -200, blend = 9, mismatch = 0, readNoise = -200;
    std::vector<std::vector<Cx>> spectra;
    for (int f = 0; f < t->frames; ++f) {
        const float* x = t->frame(0, f);
        CHECK(raw[(size_t) f].size() == (size_t) Wavetable::kFrameSize, "%s: raw size", name);
        for (int i = 0; i < Wavetable::kFrameSize; ++i) mismatch = std::max(mismatch, (double) std::abs(x[i] - raw[(size_t) f][(size_t) i]));
        const double rms = rmsOf(x, Wavetable::kFrameSize);
        rmsLo = std::min(rmsLo, rms); rmsHi = std::max(rmsHi, rms);
        spectra.push_back(harmonics(x, Wavetable::kFrameSize));

        for (int m = 0; m < Wavetable::kMips; ++m) {
            const int n = t->mipSize(m), top = 1024 >> m;
            CHECK(n >= 2 * top && (n & (n - 1)) == 0, "%s: mip %d size %d", name, m, n);
            const float* y = t->frame(m, f);
            CHECK(y - 1 >= t->data.data() && y + n + 3 <= t->data.data() + t->data.size(), "%s: mip %d frame %d out of bounds", name, m, f);
            CHECK(y[-1] == y[n - 1] && y[n] == y[0] && y[n + 1] == y[1] && y[n + 2] == y[2], "%s: guards of mip %d frame %d", name, m, f);
            for (int i = 0; i < n; ++i) {
                CHECK(std::isfinite(y[i]), "%s: mip %d frame %d sample %d", name, m, f, i);
                peakHi = std::max(peakHi, (double) std::abs(y[i]));
            }
            const auto c = harmonics(y, n);
            dcHi = std::max(dcHi, std::abs(c[0]));
            for (int h = std::min(top + 1, n / 2); h <= n / 2; ++h) leakHi = std::max(leakHi, toDb(std::abs(c[(size_t) h]) / rms));
            for (int h = 1; h <= std::min(top, 1023); ++h) mismatch = std::max(mismatch, std::abs(c[(size_t) h] - spectra.back()[(size_t) h]));
        }
        if (f % 5 == 0) {                                            // what a Hermite oscillator adds when reading mip 2 (43-86 Hz at 44.1k)
            double err = 0;
            const float* y = t->frame(2, f);
            const auto& c = spectra.back();
            for (int k = 0; k < 64; ++k) {
                const double ph = (k + 0.37) / 64 + 0.0001 * k;
                Cx rot = std::polar(1.0, TAU * ph), z = 1;
                double exact = 0;
                for (int h = 1; h <= 256; ++h) { z *= rot; exact += (c[(size_t) h] * z).imag(); }
                const double d = hermite(y, ph * t->mipSize(2)) - exact;
                err += d * d;
            }
            readNoise = std::max(readNoise, toDb(std::sqrt(err / 64) / rms));
        }
    }

    // Halfway between two frames must be about as loud as the frames, or the sweep would pump
    double path = 0, slowest = 1e9;
    std::vector<double> speed;
    std::vector<float> mid((size_t) Wavetable::kFrameSize);
    for (int f = 0; f + 1 < t->frames; ++f) {
        const float* a = t->frame(0, f); const float* b = t->frame(0, f + 1);
        for (int i = 0; i < Wavetable::kFrameSize; ++i) mid[(size_t) i] = 0.5f * (a[i] + b[i]);
        const double ra = rmsOf(a, Wavetable::kFrameSize), rb = rmsOf(b, Wavetable::kFrameSize);
        blend = std::min(blend, rmsOf(mid.data(), Wavetable::kFrameSize) / std::sqrt(0.5 * (ra * ra + rb * rb)));
        double move = 0;
        for (int h = 1; h < 1024; ++h) {
            const double d = std::abs(spectra[(size_t) f + 1][(size_t) h]) - std::abs(spectra[(size_t) f][(size_t) h]);
            move += d * d * std::min(h, 8);
        }
        speed.push_back(std::sqrt(move));
        path += speed.back();
    }
    const size_t window = std::max<size_t>(2, speed.size() / 5);
    for (size_t i = 0; i + window <= speed.size(); ++i) {
        double sum = 0;
        for (size_t k = 0; k < window; ++k) sum += speed[i + k];
        slowest = std::min(slowest, sum / (double) window / (path / (double) speed.size()));
    }

    CHECK(rmsLo > 0.15 && rmsHi < 0.6, "%s: rms %.3f..%.3f", name, rmsLo, rmsHi);
    CHECK(peakHi <= 1, "%s: peak %.4f", name, peakHi);
    CHECK(dcHi < 1e-3, "%s: dc %.5f", name, dcHi);
    CHECK(leakHi < -90, "%s: harmonics above a mip's limit at %.1f dB", name, leakHi);
    CHECK(mismatch < 1e-4, "%s: mips or raw frames disagree by %.6f", name, mismatch);
    CHECK(blend > 0.8, "%s: interpolating frames loses %.1f dB", name, -toDb(blend));
    CHECK(readNoise < -48, "%s: Hermite read noise %.1f dB", name, readNoise);
    CHECK(slowest > 0.1, "%s: dead zone in the sweep (%.2f of the average speed)", name, slowest);
    CHECK(path > 0.12, "%s: position hardly does anything (%.3f)", name, path);

    std::vector<float> shown(300);
    t->display(0.5f, shown.data(), (int) shown.size());
    CHECK(rmsOf(shown.data(), 300) > 0.1 && *std::max_element(shown.begin(), shown.end()) <= 1.f, "%s: display", name);
    t->display(1.f, shown.data(), (int) shown.size());
    CHECK(std::abs(shown[150] - t->frame(0, t->frames - 1)[1024]) < 1e-5f, "%s: display end frame", name);

    std::printf("%-17s %2d frames %6.1f ms %5.2f MB  rms %.2f-%.2f  peak %.2f  leak %4.0f dB  blend %.2f  slowest %.2f  read %4.0f dB\n",
                name, t->frames, ms, mb, rmsLo, rmsHi, peakHi, leakHi, blend, slowest, readNoise);

    Fingerprint fp;
    for (int k = 0; k <= 4; ++k) {
        const auto& s = spectra[(size_t) std::lround(k * 0.25 * (t->frames - 1))];
        double e = 0;
        for (int h = 1; h < 1024; ++h) e += std::norm(s[(size_t) h]) * std::min(h, 8);
        for (int h = 1; h < 1024; ++h) fp.v.push_back(std::abs(s[(size_t) h]) * std::sqrt(std::min(h, 8) / e));
    }
    return fp;
}

static std::vector<Cx> at(const char* name, double pos) {
    const auto* t = WavetableBank::instance().ensure(indexOf(name));
    return harmonics(t->frame(0, (int) std::lround(pos * (t->frames - 1))), Wavetable::kFrameSize);
}

static void testIdentity() {
    auto rel = [](const std::vector<Cx>& c, int h) { return std::abs(c[(size_t) h]) / std::abs(c[1]); };
    const auto sine = at("Init Shapes", 0), triangle = at("Init Shapes", 1.0 / 3), saw = at("Init Shapes", 2.0 / 3), square = at("Init Shapes", 1);
    for (int h = 2; h <= 200; ++h) {
        const double odd = h & 1;
        CHECK(rel(sine, h) < 1e-5, "sine harmonic %d", h);
        CHECK(std::abs(rel(triangle, h) - odd / (h * h)) < 1e-4, "triangle harmonic %d", h);
        CHECK(std::abs(rel(saw, h) - 1.0 / h) < 1e-4, "saw harmonic %d", h);
        CHECK(std::abs(rel(square, h) - odd / h) < 1e-4, "square harmonic %d", h);
    }
    const auto as = at("Analog Saw", 0), aq = at("Analog Square", 0), ss = at("Sine to Saw", 0);
    for (int h = 2; h <= 60; ++h) {
        CHECK(std::abs(rel(as, h) * h - 1) < 0.03, "Analog Saw is not a saw at 0: harmonic %d", h);
        CHECK(std::abs(rel(aq, h) * h - (h & 1)) < 0.03, "Analog Square is not a square at 0: harmonic %d", h);
        CHECK(rel(ss, h) < 0.01, "Sine to Saw is not a sine at 0: harmonic %d", h);
    }
    // FM sidebands sit only where carrier +- n * modulator can put them
    struct Fm { const char* name; int c, m; };
    for (const Fm& q : { Fm { "FM 2-1", 1, 2 }, Fm { "FM 3-1", 1, 3 }, Fm { "FM 7-2", 2, 7 } }) {
        const auto s = at(q.name, 0.7);
        int lines = 0;
        for (int h = 1; h < 100; ++h) {
            const bool allowed = (h - q.c) % q.m == 0 || (h + q.c) % q.m == 0;
            const double level = toDb(std::abs(s[(size_t) h]));
            if (allowed) lines += level > -50;
            else CHECK(level < -90, "%s: stray harmonic %d at %.0f dB", q.name, h, level);
        }
        CHECK(lines >= 6, "%s: only %d sidebands", q.name, lines);
    }
    // Vowels at 110 Hz: the strongest harmonic from h = 3 up must sit at F1 (Csound tenor U O A E I)
    const double f1[] { 350, 400, 650, 400, 290 };
    for (int v = 0; v < 5; ++v) {
        const auto s = at("Vowels", v * 0.25);
        int best = 2;
        for (int h = 2; h < 12; ++h) if (std::abs(s[(size_t) h]) > std::abs(s[(size_t) best])) best = h;
        CHECK(std::abs(best * 110.0 - f1[v]) < 100, "vowel %d: F1 at %d Hz", v, best * 110);
    }
    // These two are built to be looped by a saw LFO
    for (const char* name : { "Reese Motion", "Shepard" }) {
        const auto a = at(name, 0), b = at(name, 1);
        double d = 0;
        for (int h = 1; h < 1024; ++h) d = std::max(d, std::abs(a[(size_t) h] - b[(size_t) h]));
        CHECK(d < 1e-5, "%s does not loop: %.6f", name, d);
    }
    for (const char* name : { "Hard Sync Saw", "Hard Sync Square", "Soft Sync Sine", "PWM", "Harmonic Series" })
        for (double pos : { 0.25, 0.5, 0.75, 1.0 }) CHECK(std::abs(at(name, pos)[1]) > 0.02, "%s loses its fundamental at %.2f", name, pos);
}

static void testThreads() {
    auto& bank = WavetableBank::instance();
    const int n = WavetableBank::count();
    for (int i = 0; i < n; ++i) CHECK(bank.get(i) == nullptr, "table %d ready before anyone built it", i);
    CHECK(bank.get(-5) == nullptr && bank.get(9999) == nullptr, "out-of-range index on a cold bank");

    std::atomic<bool> stop { false };
    std::atomic<int> bad { 0 }, built { 0 };
    std::vector<std::vector<const Wavetable*>> seen(8, std::vector<const Wavetable*>((size_t) n));
    std::vector<std::thread> threads, readers;
    for (int r = 0; r < 2; ++r) readers.emplace_back([&] {           // audio threads: a pointer, once seen, stays and stays readable
        std::vector<const Wavetable*> first((size_t) n);
        while (! stop) for (int i = 0; i < n; ++i) if (const auto* t = bank.get(i)) {
            if (first[(size_t) i] == nullptr) first[(size_t) i] = t;
            if (first[(size_t) i] != t || ! std::isfinite(t->frame(3, t->frames - 1)[7])) ++bad;
        }
    });
    for (int k = 0; k < 8; ++k) threads.emplace_back([&, k] {
        for (int j = 0; j < n; ++j) {
            const int i = k < 4 ? j : (j * 7 + k * 11) % n;          // half the threads collide on every table, half roam
            seen[(size_t) k][(size_t) i] = bank.ensure(i);
            if (j % 8 == 0) built += bank.buildWanted();
        }
    });
    for (auto& t : threads) t.join();
    stop = true;
    for (auto& t : readers) t.join();
    CHECK(bad == 0, "%d bad reads", bad.load());
    std::set<const Wavetable*> unique;
    for (int i = 0; i < n; ++i) {
        for (const auto& s : seen) CHECK(s[(size_t) i] != nullptr && s[(size_t) i] == bank.get(i), "table %d differs between threads", i);
        unique.insert(bank.get(i));
    }
    CHECK((int) unique.size() == n, "%d different tables", (int) unique.size());
    CHECK(built <= n, "%d builds reported", built.load());
    CHECK(bank.buildWanted() == 0, "nothing should be left to build");
    std::printf("threads: %d tables, %d built through buildWanted, %s\n", n, built.load(), fails == 0 ? "ok" : "FAILED");
}

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--threads") == 0) { testThreads(); return fails == 0 ? 0 : 1; }

    CHECK(WavetableBank::instance().get(3) == nullptr && WavetableBank::instance().buildWanted() == 1
              && WavetableBank::instance().get(3) != nullptr, "get() flags, buildWanted() builds");
    testMipFor();
    const int n = WavetableBank::count();
    CHECK(n == 52, "%d tables", n);
    std::vector<Fingerprint> prints;
    for (int i = 0; i < n; ++i) prints.push_back(testTable(i));

    double closest = 9;
    int ca = 0, cb = 0;
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < a; ++b) {
            double d = 0;
            for (size_t k = 0; k < prints[(size_t) a].v.size(); ++k) { const double e = prints[(size_t) a].v[k] - prints[(size_t) b].v[k]; d += e * e; }
            d = std::sqrt(d / 5);
            if (d < closest) { closest = d; ca = a; cb = b; }
        }
    std::printf("closest pair: %s / %s, distance %.3f\n", wavetableNames()[(size_t) ca].c_str(), wavetableNames()[(size_t) cb].c_str(), closest);
    CHECK(closest > 0.12, "two tables sound alike");
    testIdentity();

    std::fflush(stdout);
    const std::string again = std::string("\"") + argv[0] + "\" --threads";
    CHECK(std::system(again.c_str()) == 0, "concurrency test on a cold bank");
    std::printf(fails == 0 ? "all wavetable tests passed\n" : "%d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
