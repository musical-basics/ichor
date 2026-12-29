// Factory wavetables. Each recipe below fills one frame's harmonic spectrum for a position p in 0..1,
// either directly or by drawing an oversampled cycle and analysing it. Frames are then loudness-matched
// and every mip is synthesised from the same spectrum, so all mips of a frame agree in level and phase.
#include "Wavetable.h"
#include <complex>
#include <cstring>
#include <initializer_list>
#include <iterator>

namespace ichor {
namespace {

using Cx = std::complex<double>;

constexpr int kTop = Wavetable::kFrameSize / 2 - 1;   // highest harmonic a 2048-sample cycle can hold with phase
constexpr int kDrawLog2 = 13, kDraw = 1 << kDrawLog2; // samples per cycle when drawing in the time domain
constexpr double PI = 3.14159265358979323846, TAU = 2.0 * PI;

// ------------------------------------------------------------------ FFT

struct FftTables {
    // twiddles for the stage with half-length L live at [L, 2L)
    std::vector<double> c, s;
    std::vector<uint16_t> rev;                        // bit reversal for kDraw; shift right for smaller sizes
    FftTables() : c((size_t) kDraw), s((size_t) kDraw), rev((size_t) kDraw) {
        for (int L = 1; L < kDraw; L *= 2)
            for (int k = 0; k < L; ++k) {
                c[(size_t) (L + k)] = std::cos(PI * k / L);
                s[(size_t) (L + k)] = -std::sin(PI * k / L);
            }
        for (int i = 0; i < kDraw; ++i) {
            int r = 0;
            for (int b = 0; b < kDrawLog2; ++b) r |= ((i >> b) & 1) << (kDrawLog2 - 1 - b);
            rev[(size_t) i] = (uint16_t) r;
        }
    }
};

// Forward transform in place, unnormalised. Swap re and im for the inverse.
void fft(double* re, double* im, int log2n) {
    static const FftTables tab;
    const int n = 1 << log2n;
    for (int i = 0; i < n; ++i) {
        const int j = tab.rev[(size_t) i] >> (kDrawLog2 - log2n);
        if (j > i) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); }
    }
    for (int L = 1; L < n; L *= 2) {
        const double* wc = tab.c.data() + L;
        const double* ws = tab.s.data() + L;
        for (int i = 0; i < n; i += 2 * L) {
            double* __restrict ar = re + i; double* __restrict ai = im + i;
            double* __restrict br = re + i + L; double* __restrict bi = im + i + L;
            for (int k = 0; k < L; ++k) {
                const double tr = br[k] * wc[k] - bi[k] * ws[k];
                const double ti = br[k] * ws[k] + bi[k] * wc[k];
                br[k] = ar[k] - tr; bi[k] = ai[k] - ti;
                ar[k] += tr;        ai[k] += ti;
            }
        }
    }
}

int log2i(int n) { int l = 0; while ((1 << l) < n) ++l; return l; }

// ------------------------------------------------------------------ frames

// Harmonic h contributes Im(c[h] * exp(i 2 pi h t)): a real positive c is a plain sine, and 1/h is a falling saw.
struct Spectrum {
    std::array<Cx, (size_t) kTop + 1> c {};
    Cx& operator[](int h) { return c[(size_t) h]; }
    const Cx& operator[](int h) const { return c[(size_t) h]; }
};

using Drawing = std::array<double, (size_t) kDraw>;

// Two real cycles for the price of one complex transform.
void synthesise(const Spectrum& a, const Spectrum& b, int maxHarm, int log2n, double* outA, double* outB) {
    const int n = 1 << log2n;
    std::fill(outA, outA + n, 0.0);
    std::fill(outB, outB + n, 0.0);
    const int top = std::min({ maxHarm, kTop, n / 2 - 1 });
    for (int h = 1; h <= top; ++h) {
        const Cx xa = a[h] * Cx(0, -0.5), xb = b[h] * Cx(0, -0.5);
        outA[h] = xa.real() - xb.imag();     outB[h] = xa.imag() + xb.real();
        outA[n - h] = xa.real() + xb.imag(); outB[n - h] = xb.real() - xa.imag();
    }
    fft(outB, outA, log2n);
}

void analyse(const Drawing& w, Spectrum& s) {
    Drawing re = w, im {};
    fft(re.data(), im.data(), kDrawLog2);
    s[0] = 0;
    for (int h = 1; h <= kTop; ++h) s[h] = Cx(re[(size_t) h], im[(size_t) h]) * Cx(0, 2.0 / kDraw);
}

// f(t) for t in 0..1
template <class F> void draw(Spectrum& s, F f) {
    Drawing w;
    for (int i = 0; i < kDraw; ++i) w[(size_t) i] = f(i * (1.0 / kDraw));
    analyse(w, s);
}

// Draws a waveform with hard edges from its running integral, i.e. box-averaged over each sample, so that
// edges move smoothly from frame to frame instead of snapping to the drawing grid.
template <class F> void drawIntegral(Spectrum& s, F integral) {
    Drawing w;
    double prev = integral(0.0);
    for (int i = 0; i < kDraw; ++i) {
        const double next = integral((i + 1) * (1.0 / kDraw));
        w[(size_t) i] = (next - prev) * kDraw;
        prev = next;
    }
    analyse(w, s);
}

// Runs the frame, scaled to unit RMS, through a nonlinearity.
template <class F> void waveshape(Spectrum& s, F f) {
    Drawing w, unused;
    synthesise(s, Spectrum {}, kTop, kDrawLog2, w.data(), unused.data());
    double e = 1e-20;
    for (double x : w) e += x * x;
    const double g = 1.0 / std::sqrt(e / kDraw);
    for (double& x : w) x = f(x * g);
    analyse(w, s);
}

template <class F> void filter(Spectrum& s, F response) { for (int h = 1; h <= kTop; ++h) s[h] *= response((double) h); }

// ------------------------------------------------------------------ helpers

double mix(double a, double b, double t) { return a + (b - a) * t; }
double sweep(double a, double b, double t) { return a * std::pow(b / a, t); }          // exponential a..b
double ramp(double a, double b, double x) { return std::clamp((x - a) / (b - a), 0.0, 1.0); }
double ease(double a, double b, double x) { const double t = ramp(a, b, x); return t * t * (3 - 2 * t); }
double frac(double x) { return x - std::floor(x); }
double tri(double t) { const double u = frac(t + 0.25); return u < 0.5 ? 4 * u - 1 : 3 - 4 * u; }

// Straight lines through equally spaced keys
double keys(double p, std::initializer_list<double> v) {
    const double x = std::clamp(p, 0.0, 1.0) * (double) (v.size() - 1);
    const size_t i = std::min((size_t) x, v.size() - 2);
    return mix(v.begin()[i], v.begin()[i + 1], x - (double) i);
}

// Deterministic hash to 0..1. Used for static phases, its four-digit seeds were picked for a low crest factor over the sweep.
double rnd(uint32_t seed, int i) {
    uint32_t x = seed * 0x9E3779B1u ^ ((uint32_t) i * 0x85EBCA77u + 0x6B43A9B5u);
    x ^= x >> 15; x *= 0x2C1B3C6Du; x ^= x >> 12; x *= 0x297A2D39u; x ^= x >> 15;
    return x * (1.0 / 4294967296.0);
}

// Slow aimless -1..1 motion along p, different for every i
double wander(uint32_t seed, int i, double p, double rate) {
    return 0.6 * std::sin(TAU * (rate * (0.6 + 0.6 * rnd(seed, i)) * p + rnd(seed + 1, i)))
         + 0.4 * std::sin(TAU * (rate * (1.1 + 0.9 * rnd(seed + 2, i)) * p + rnd(seed + 3, i)));
}

// std::polar is undefined for a negative magnitude, which here just means a flipped harmonic
Cx polar(double mag, double phase) { return { mag * std::cos(phase), mag * std::sin(phase) }; }

// Harmonic-dependent rotation for detune: proportional to h at the bottom like real detuned oscillators, levelling
// off so that no harmonic turns so far between two frames that interpolation would cancel it.
double turn(double h, double limit) { return h / (1 + h / limit); }

// Band-pass resonance, unity at its centre. Frequencies in any one unit.
Cx reson(double f, double centre, double bw) { const Cx d(0, f * bw); return d / (centre * centre - f * f + d); }
double resonMag(double f, double centre, double bw) { return std::abs(reson(f, centre, bw)); }
// A narrow moving resonance flips a harmonic's phase within a frame or two, and interpolating across that cancels it.
// Sweeps therefore take their magnitude from the real filter and their phase from a more damped one.
Cx phased(Cx magnitude, Cx phase) { return phase * (std::abs(magnitude) / std::max(1e-30, std::abs(phase))); }
Cx glideReson(double f, double centre, double bw) { return phased(reson(f, centre, bw), reson(f, centre, std::max(bw, 0.6 * centre))); }
// All-pole resonance, unity at DC
Cx pole2(double f, double centre, double bw) { return centre * centre / Cx(centre * centre - f * f, f * bw); }
Cx glidePole2(double f, double centre, double bw) { return phased(pole2(f, centre, bw), pole2(f, centre, std::max(bw, 0.9 * centre))); }
Cx lowpass2(double h, double cut, double q) { const double w = h / cut; return 1.0 / Cx(1 - w * w, w / q); }
Cx pulse(double h, double duty) { return (1.0 - polar(1.0, -TAU * h * duty)) / (PI * h); }
double db(double x) { return std::pow(10.0, x / 20); }

struct Vowel { double f[5], gain[5], bw[5]; };

// Tenor formants as tabulated in the Csound manual (after IRCAM's CHANT data)
constexpr Vowel kA { { 650, 1080, 2650, 2900, 3250 }, { 0, -6, -7, -8, -22 },     { 80, 90, 120, 130, 140 } };
constexpr Vowel kE { { 400, 1700, 2600, 3200, 3580 }, { 0, -14, -12, -14, -20 },  { 70, 80, 100, 120, 120 } };
constexpr Vowel kI { { 290, 1870, 2800, 3250, 3540 }, { 0, -15, -18, -20, -30 },  { 40, 90, 100, 120, 120 } };
constexpr Vowel kO { { 400, 800, 2600, 2800, 3000 },  { 0, -10, -12, -12, -26 },  { 40, 80, 100, 120, 120 } };
constexpr Vowel kU { { 350, 600, 2700, 2900, 3300 },  { 0, -20, -17, -14, -26 },  { 40, 60, 100, 120, 120 } };
// Alto and soprano "ah" from the same source
constexpr Vowel kAltoA { { 800, 1150, 2800, 3500, 4950 }, { 0, -4, -20, -36, -60 },  { 80, 90, 120, 130, 140 } };
constexpr Vowel kSopA  { { 800, 1150, 2900, 3900, 4950 }, { 0, -6, -32, -20, -50 },  { 80, 90, 120, 130, 140 } };

Vowel between(const Vowel& a, const Vowel& b, double t) {
    Vowel v {};
    for (int i = 0; i < 5; ++i) {
        v.f[i] = sweep(a.f[i], b.f[i], t);
        v.gain[i] = mix(a.gain[i], b.gain[i], t);
        v.bw[i] = mix(a.bw[i], b.bw[i], t);
    }
    return v;
}

// Parallel formant envelope at frequency f. widen keeps formants from falling between harmonics.
double envelope(const Vowel& v, double f, double widen) {
    double e = 0;
    for (int i = 0; i < 5; ++i) e += db(v.gain[i]) * resonMag(f, v.f[i], v.bw[i] + widen);
    return e;
}

// ------------------------------------------------------------------ analog

void initShapes(double p, Spectrum& s) {
    const double u = p * 3;
    for (int h = 1; h <= kTop; ++h) {
        const double odd = h & 1;
        if (u <= 1)      s[h] = h == 1 ? 1.0 : u * odd * (h % 4 == 1 ? 1.0 : -1.0) / ((double) h * h);
        else if (u < 2) {                                        // triangle leaning over into a saw
            const double r = 0.5 * std::pow(2 - u, 1.6);
            s[h] = r < 1e-6 ? 1.0 / h : std::sin(PI * h * r) / (PI * r * (1 - r) * h * h);
        }
        else             s[h] = (odd > 0 ? 1.0 : 3 - u) / h;
    }
}

void sineToSaw(double p, Spectrum& s) {
    const double cut = sweep(0.3, 1400, p);
    for (int h = 1; h <= kTop; ++h) s[h] = (h == 1 ? 1.0 : 1 / (1 + std::pow(h / cut, 3.0))) / h;
}

// Clean at 0, then a curved capacitor charge, AC coupling and a softly peaking output filter creep in.
void analogColour(double p, double closed, Spectrum& s) {
    const double cut = sweep(1800, closed, std::pow(p, 0.6)), q = mix(0.75, 1.25, p), couple = 0.01 + 0.12 * p;
    filter(s, [&](double h) { return lowpass2(h, cut, q) * (h / Cx(h, -couple)); });
}
void analogSaw(double p, Spectrum& s) {
    const double k = 0.05 + 1.3 * p;
    for (int h = 1; h <= kTop; ++h) s[h] = Cx(0, TAU) / Cx(k, TAU * h);
    analogColour(p, 34, s);
}
void analogSquare(double p, Spectrum& s) {
    const double duty = 0.5 - 0.09 * p;
    for (int h = 1; h <= kTop; ++h) s[h] = pulse(h, duty);
    analogColour(p, 40, s);
}

void pwm(double p, Spectrum& s) {
    // Centred on t = 1/4 so both edges share the motion
    const double duty = sweep(0.5, 0.05, p);
    for (int h = 1; h <= kTop; ++h) s[h] = polar(std::sin(PI * h * duty) / h, PI * 0.5 * (1 - h));
}

void triFold(double p, Spectrum& s) {
    const double g = sweep(1, 7.5, p), bias = 0.4 * p;
    draw(s, [&](double t) {
        const double x = tri(t), y = g * x + bias, m = y + 1 - 4 * std::floor((y + 1) * 0.25);
        return 1 - std::abs(m - 2) + 0.35 * ramp(0, 0.4, p) * x;
    });
}

void sineFold(double p, Spectrum& s) {
    const double g1 = 0.3 + 4.9 * p, g2 = mix(0.5, 3.4, std::pow(p, 0.6)), bias = 0.6 * ramp(0, 0.6, p);
    draw(s, [&](double t) {
        const double x = std::sin(TAU * t);
        return std::sin(g2 * std::sin(g1 * x + bias)) + 0.3 * p * x;
    });
}

void sawStack(double p, Spectrum& s) {
    static constexpr double detune[] { -1, -0.66, -0.29, 0, 0.27, 0.61, 0.95 }, level[] { 0.75, 0.9, 1, 1, 1, 0.9, 0.75 };
    for (int h = 1; h <= kTop; ++h) {
        // Once spread, the voices' harmonics start from scattered phases, as free-running oscillators do
        const double scatter = ease(0, 0.2, p) * std::min(1.0, (h - 1) / 5.0);
        Cx sum = 0;
        for (int v = 0; v < 7; ++v)
            sum += polar(level[v], TAU * (0.5 * p * detune[v] * turn(h, 9) * (0.5 + rnd(31u + (uint32_t) v, h)) + scatter * (rnd(21u + (uint32_t) v, h) - 0.5)));
        s[h] = sum * (1 + 0.7 * scatter) / (double) h;           // scattered voices add up to less than aligned ones
    }
}

struct Layer { int ratio; double gain, shift; };
void layeredSaws(std::initializer_list<Layer> layers, Spectrum& s) {
    for (const auto& l : layers)
        for (int h = l.ratio; h <= kTop; h += l.ratio)
            s[h] += polar(l.gain * l.ratio / h, -TAU * h * l.shift);
}
void octaveSaws(double p, Spectrum& s) {
    layeredSaws({ { 1, mix(1, 0.4, p), 0 }, { 2, 0.9 * ease(0, 0.3, p) * mix(1, 0.6, ramp(0.5, 1, p)), 0 },
                  { 4, 0.85 * ease(0.25, 0.6, p), 0 }, { 8, 0.7 * ease(0.5, 0.85, p), 0 }, { 16, 0.55 * ease(0.75, 1, p), 0 } }, s);
}
void fifthStack(double p, Spectrum& s) {
    layeredSaws({ { 1, mix(1, 0.6, p), 0 }, { 3, ease(0, 0.35, p), 0.11 / 3 }, { 2, 0.8 * ease(0.2, 0.5, p), 0.31 / 2 },
                  { 6, 0.75 * ease(0.45, 0.75, p), 0.17 / 6 }, { 9, 0.75 * ease(0.65, 1, p), 0.43 / 9 } }, s);
}

void hardSyncSaw(double p, Spectrum& s) {
    const double r = 1 + 7 * std::pow(p, 1.12);
    drawIntegral(s, [&](double t) { const double u = frac(r * t); return (u - u * u) / r + 0.15 * (t - t * t); });
}
void hardSyncSquare(double p, Spectrum& s) {
    const double r = 1 + 6 * std::pow(p, 1.1);
    drawIntegral(s, [&](double t) { const double u = frac(r * t); return std::min(u, 1 - u) / r + 0.15 * std::min(t, 1 - t); });
}
void softSyncSine(double p, Spectrum& s) {
    // The slave fades to nothing just before each reset, so there is a formant but no edge
    const double r = 1 + 10 * std::pow(p, 1.2), depth = ease(0, 0.09, p);
    draw(s, [&](double t) {
        const double w = std::cos(0.5 * PI * t);
        return std::sin(TAU * r * t) * mix(1, w * w, depth) + 0.3 * depth * std::sin(TAU * t);
    });
}

// ------------------------------------------------------------------ digital / fm

template <int C, int M> void fm(double p, double maxIndex, Spectrum& s) {
    const double index = maxIndex * std::pow(p, 1.25);
    draw(s, [&](double t) { return std::sin(TAU * C * t + index * std::sin(TAU * M * t)); });
}
void fm11(double p, Spectrum& s) { fm<1, 1>(p, 13, s); }
void fm21(double p, Spectrum& s) { fm<1, 2>(p, 9.5, s); }
void fm31(double p, Spectrum& s) { fm<1, 3>(p, 8, s); }
void fm72(double p, Spectrum& s) { fm<2, 7>(p, 5.5, s); }

void fmFeedback(double p, Spectrum& s) {
    // Averaging the last two outputs, as Yamaha does, holds off the hunting oscillation up to feedback 2
    const double fb = 1.25 * ramp(0, 0.5, p) + 0.35 * ramp(0.5, 1, p), second = ramp(0.4, 1, p);
    Drawing w;
    double y1 = 0, y2 = 0;
    for (int i = -kDraw / 2; i < kDraw; ++i) {
        const double th = TAU * i / kDraw, y = std::sin(th + fb * 0.5 * (y1 + y2));
        y2 = y1; y1 = y;
        if (i >= 0) w[(size_t) i] = y + second * std::sin(2 * th - 5.5 * second * y);
    }
    analyse(w, s);
}

void dxTine(double p, Spectrum& s) {
    const double body = 0.1 + 1.5 * p, tine = 2.6 * std::pow(p, 1.2), g = mix(0.3, 0.7, p);
    draw(s, [&](double t) {
        const double th = TAU * t;
        return 0.75 * std::sin(th + body * std::sin(th)) + g * std::sin(th + tine * std::sin(14 * th));
    });
}

struct Partial { int h; double gain, onset; };
void partials(std::initializer_list<Partial> list, uint32_t seed, double p, double rate, double shimmer, Spectrum& s) {
    int i = 0;
    for (const auto& q : list) {
        ++i;
        const double in = q.onset <= 0 ? 1.0 : ease(q.onset - 0.35, q.onset + 0.1, p);
        s[q.h] = polar(q.gain * in * (1 - shimmer + shimmer * wander(seed, i, p, rate)), TAU * rnd(seed + 9, i));
    }
}
void bellPartials(double p, Spectrum& s) {
    // 5:6 is the minor-third "tierce" that makes a bell a bell; above it the partials avoid each other's octaves
    partials({ { 1, 0.9, 0 }, { 2, 0.55, 0 }, { 3, 0.22, 0 }, { 5, 0.5, 0.1 }, { 6, 0.55, 0.2 }, { 9, 0.25, 0.3 }, { 11, 0.42, 0.35 },
               { 14, 0.36, 0.42 }, { 17, 0.36, 0.5 }, { 22, 0.32, 0.55 }, { 27, 0.3, 0.62 }, { 33, 0.26, 0.7 }, { 41, 0.23, 0.76 },
               { 50, 0.19, 0.83 }, { 61, 0.16, 0.9 } }, 71, p, 1.6, 0.35, s);
}

void phaseGrit(double p, Spectrum& s) {
    const double a = 0.62 * p, b = 0.3 * ease(0.35, 1, p);
    draw(s, [&](double t) { return std::sin(TAU * (t + a * (frac(7 * t) - 0.5) + b * (frac(17 * t) - 0.5))); });
}

void bitSteps(double p, Spectrum& s) {
    const double levels = sweep(9, 1, p);
    draw(s, [&](double t) {
        const double x = 0.8 * (std::sin(TAU * t) + 0.35 * std::sin(2 * TAU * t + 0.6));
        return std::floor(x * levels + 0.5) / levels;
    });
}
void sampleCrush(double p, Spectrum& s) {
    const double rate = sweep(110, 3.2, p);
    draw(s, [&](double t) {
        const double th = TAU * std::floor(t * rate) / rate;
        return std::sin(th) + 0.5 * std::sin(2 * th) + 0.33 * std::sin(3 * th) + 0.25 * std::sin(4 * th) + 0.2 * std::sin(5 * th);
    });
}

void binary(double p, Spectrum& s) {
    // One-bit 32-step patterns with equal numbers of ones and zeros, flipped a few steps at a time
    static constexpr uint32_t pat[] { 0xFFFF0000u, 0xFF0FF000u, 0xF0C30F3Cu, 0xC9A63659u, 0xDAD5252Au };
    const double x = p * 4;
    const int seg = std::min((int) x, 3);
    const double v = x - seg;
    for (int j = 0; j < 32; ++j) {
        const double a = (pat[seg] >> (31 - j)) & 1u, b = (pat[seg + 1] >> (31 - j)) & 1u;
        const double order = 0.75 * rnd(500u + (uint32_t) seg, j), level = 2 * mix(a, b, ramp(order, order + 0.25, v)) - 1;
        for (int h = 1; h <= kTop; ++h)
            if (h % 32 != 0) s[h] += level * polar(1.0, -TAU * ((h * j) % 32) / 32.0);
    }
    for (int h = 1; h <= kTop; ++h) s[h] *= pulse(h, 1.0 / 32);
}

void xorDigital(double p, Spectrum& s) {
    draw(s, [&](double t) {
        const int a = (int) (t * 256), b = (int) (p * 200 * (0.5 + 0.5 * tri(3 * t)));
        return ((a ^ b) & 255) / 127.5 - 1;
    });
}

// ------------------------------------------------------------------ vocal / aggressive

void vowels(double p, Spectrum& s) {
    static constexpr const Vowel* path[] { &kU, &kO, &kA, &kE, &kI };
    const double x = p * 4;
    const int i = std::min((int) x, 3);
    const Vowel v = between(*path[i], *path[i + 1], x - i);
    for (int h = 1; h <= kTop; ++h) {
        const double f = 110.0 * h;
        const double tilt = 1 / std::sqrt(1 + (f / 3000) * (f / 3000));
        s[h] = polar(envelope(v, f, 30) * tilt + 0.32 / h + 0.003 * std::exp(-f / 9000), -PI * h * h / 40.0);
    }
}

void choirAhh(double p, Spectrum& s) {
    const Vowel v = p < 0.5 ? between(kU, kAltoA, p * 2) : between(kAltoA, kSopA, p * 2 - 1);
    const double open = sweep(900, 7000, p);
    for (int h = 1; h <= kTop; ++h) {
        const double f = 220.0 * h, breath = 0.025 * p * std::exp(-f / 7000);
        s[h] = polar((envelope(v, f, 160) / (1 + std::pow(f / open, 1.5)) + 0.3 / h) * (1 + 0.45 * wander(31, h, p, 1.7)) + breath,
                          TAU * (rnd(1353, h) + 0.45 * wander(51, h, p, 1.2)));
    }
}

void talkBox(double p, Spectrum& s) {
    // Peterson & Barney's average male formants: who'd, hawed, hod, had, heed, heard
    const double f1 = keys(p, { 300, 570, 730, 660, 270, 490 }), f2 = keys(p, { 870, 840, 1090, 1720, 2290, 1350 }),
                 f3 = keys(p, { 2240, 2410, 2440, 2410, 3010, 1690 });
    for (int h = 1; h <= kTop; ++h) {
        const double f = 98.0 * h;
        const Cx tract = glidePole2(f, f1, 75) * glidePole2(f, f2, 100) * glidePole2(f, f3, 150) * pole2(f, 3600, 260) * pole2(f, 4700, 400);
        s[h] = (tract * std::pow(1 + f / 700, 1.3) + 0.05) / (double) h;     // lifted: a driver, not a larynx
    }
    waveshape(s, [](double x) { return std::tanh(1.1 * x); });
}

void throat(double p, Spectrum& s) {
    // Khoomei: a steady buzzing drone with one overtone whistled out of it
    const double whistle = sweep(5, 20, p);
    for (int h = 1; h <= kTop; ++h) {
        const double drone = std::pow(h, -1.1) * (0.45 + 1.3 * resonMag(h, 3.2, 1.6)) / (1 + std::pow(h / 26.0, 2.0));
        s[h] = polar(drone + 0.95 * std::pow(resonMag(h, whistle, 0.85), 1.5) + 0.22 * std::pow(resonMag(h, 2 * whistle, 1.6), 1.5),
                          -PI * h * h / 30.0);
    }
}

void growl1(double p, Spectrum& s) {
    const double i1 = keys(p, { 1.2, 2.6, 3.4, 2.4, 3.2 }), i2 = keys(p, { 0.4, 0.8, 1.6, 2.2, 1.2 });
    draw(s, [&](double t) {
        const double th = TAU * t;
        return std::tanh(3 * std::sin(th + i1 * std::sin(th) + i2 * std::sin(3 * th + 1)) + 0.5);
    });
    const double f1 = keys(p, { 260, 520, 860, 560, 300 }) / 55, f2 = keys(p, { 620, 950, 1450, 2100, 2700 }) / 55,
                 f3 = keys(p, { 2200, 2400, 2700, 3100, 3700 }) / 55;
    filter(s, [&](double h) {
        return 1.7 * glideReson(h, f1, 0.22 * f1) + 2.8 * glideReson(h, f2, 0.13 * f2) + 2.4 * glideReson(h, f3, 0.12 * f3) + 0.1 + 0.5 / h;
    });
    waveshape(s, [](double x) { return std::tanh(2.2 * x + 0.35 * x * x); });
    filter(s, [&](double h) { return (0.25 + 0.4 * resonMag(h, f1, 0.4 * f1) + resonMag(h, f2, 0.22 * f2)) / (1 + h * h / (170.0 * 170)); });
}

void growl2(double p, Spectrum& s) {
    const double i1 = mix(3.6, 2.2, p), i2 = mix(0.6, 1.4, p) + 1.3 * std::sin(PI * p);
    draw(s, [&](double t) {
        const double th = TAU * t, y = std::sin(th + i1 * std::sin(2 * th + 0.4) + i2 * std::sin(5 * th));
        return std::clamp(2.5 * y, -1.0, 1.0) + 0.35 * (1 - 2 * t);
    });
    const double f1 = sweep(5, 21, p), f2 = sweep(52, 24, p), n1 = sweep(34, 8, p);
    filter(s, [&](double h) {
        Cx r = 2.2 * glideReson(h, f1, 0.18 * f1) + 3.0 * glideReson(h, f2, 0.1 * f2) + 0.2 + 0.5 / h;
        for (double n : { n1, 2.3 * n1, 4.1 * n1 }) r *= 1.0 - 0.92 * resonMag(h, n, 0.35 * n);
        return r;
    });
    waveshape(s, [](double x) { return std::sin(1.9 * x) + 0.25 * x; });
    filter(s, [&](double h) { return (0.25 + 0.6 * resonMag(h, f1, 0.35 * f1) + 1.1 * resonMag(h, f2, 0.18 * f2) + 0.3 / h) / (1 + h * h / (220.0 * 220)); });
}

void screech(double p, Spectrum& s) {
    const double index = mix(2, 5.2, p), wobble = 0.8 + 0.7 * std::sin(TAU * 0.5 * p);
    draw(s, [&](double t) {
        const double th = TAU * t;
        return std::tanh(2.5 * std::sin(th + index * std::sin(3 * th + wobble * std::sin(th)))) + 0.4 * (1 - 2 * t);
    });
    const double f1 = sweep(13, 34, p), f2 = 1.62 * f1, f3 = sweep(75, 58, p);
    filter(s, [&](double h) {
        return 3.0 * glideReson(h, f1, 0.08 * f1) + 3.0 * glideReson(h, f2, 0.07 * f2) + 2.0 * glideReson(h, f3, 0.12 * f3) + 0.12 + 0.8 / h;
    });
    waveshape(s, [](double x) { return std::tanh(3 * x) + 0.3 * std::sin(4 * x); });
    filter(s, [&](double h) {
        return (0.22 + 1.2 * resonMag(h, f1, 0.12 * f1) + 1.2 * resonMag(h, f2, 0.12 * f2) + 0.5 / h) / (1 + std::pow(h / 260, 3.0));
    });
}

void reeseMotion(double p, Spectrum& s) {
    // Every harmonic turns a whole number of times over the table, so a saw LFO loops it without a seam
    for (int h = 1; h <= kTop; ++h) {
        const double n = std::round(turn(h, 6.5)), depth = h == 1 ? 0.45 : 0.95;
        const Cx beat = 1.0 + polar(depth, TAU * (n * p + 0.23 * (h - 1) / (1 + 0.05 * h)))
                            + polar(0.5 * depth, -TAU * (std::max(1.0, n - 1) * p + rnd(61, h)));
        s[h] = beat / (double) h * std::abs(lowpass2(h, 42, 0.9)) * polar(1, TAU * rnd(1103, h));
    }
}

void acidRes(double p, Spectrum& s) {
    const double cut = sweep(1.4, 75, p);
    for (int h = 1; h <= kTop; ++h) {
        const Cx pole(1, h / cut), twice = pole * pole, ladder = twice * twice;
        s[h] = phased(1.0 / (ladder + 3.45), 1.0 / ladder) / (double) h;
    }
    waveshape(s, [](double x) { return std::tanh(0.9 * x + 0.15); });
}

void resSquare(double p, Spectrum& s) {
    const double cut = sweep(1.6, 95, p), q = mix(5, 13, p);
    for (int h = 1; h <= kTop; h += 2) s[h] = phased(lowpass2(h, cut, q), lowpass2(h, cut, 0.8)) / (double) h;
    waveshape(s, [](double x) { return x / std::sqrt(1 + 0.35 * x * x); });
}

void combSweep(double p, Spectrum& s) {
    const double delay = sweep(0.5, 1.0 / 44, p);
    for (int h = 1; h <= kTop; ++h) {
        const double fb = 0.88 / std::sqrt(1 + (h / 90.0) * (h / 90.0));
        const Cx echo = polar(1, -TAU * h * delay);
        s[h] = phased(1.0 / (1.0 + fb * echo), 1.0 / (1.0 + 0.4 * fb * echo)) * polar(std::pow(h, -0.95), TAU * rnd(1105, h));
    }
}

// ------------------------------------------------------------------ organic

void drawbarOrgan(double p, Spectrum& s) {
    // 16' is the played pitch. Registrations: 808000000, 888000000, 888640000, 878645433, 888888888
    static constexpr int harm[] { 1, 3, 2, 4, 6, 8, 10, 12, 16 };
    static constexpr int reg[5][9] { { 8, 0, 8, 0, 0, 0, 0, 0, 0 }, { 8, 8, 8, 0, 0, 0, 0, 0, 0 }, { 8, 8, 8, 6, 4, 0, 0, 0, 0 },
                                     { 8, 7, 8, 6, 4, 5, 4, 3, 3 }, { 8, 8, 8, 8, 8, 8, 8, 8, 8 } };
    const double x = p * 4;
    const int seg = std::min((int) x, 3);
    auto level = [](int d) { return d == 0 ? 0.0 : db(-3.0 * (8 - d)); };       // each drawbar step is 3 dB
    for (int i = 0; i < 9; ++i)
        s[harm[i]] = polar(mix(level(reg[seg][i]), level(reg[seg + 1][i]), x - seg), TAU * rnd(77, i));
    waveshape(s, [&](double y) { return std::tanh((0.35 + 0.4 * p) * (y + 0.2)); });
}

void reed(double p, Spectrum& s) {
    // Clarinet (closed pipe, odd harmonics) opening into something between oboe and sax
    const double even = mix(0.04, 1, std::pow(p, 0.8)), cut = mix(9, 24, p), nasal = 0.3 + 2.6 * p;
    for (int h = 1; h <= kTop; ++h) {
        const double f = 220.0 * h, tail = 1 / (1 + std::pow(h / cut, 3.0));
        const double body = 0.6 + nasal * resonMag(f, 1300, 600) + 0.8 * nasal * resonMag(f, 3000, 900);
        s[h] = polar((h & 1 ? 1.0 : even) * std::pow(h, -1.05) * tail * body, h & 1 ? 0.0 : 1.1);
    }
}

void stringBow(double p, Spectrum& s) {
    // Bow travels from over the fingerboard to the bridge; body modes from published violin measurements (A0, B1-, B1+, bridge hill)
    const double bow = sweep(0.24, 0.035, p), cut = sweep(7, 70, p);
    for (int h = 1; h <= kTop; ++h) {
        const double f = 196.0 * h;
        const double body = 0.35 + 0.8 * resonMag(f, 275, 60) + 0.9 * resonMag(f, 460, 70) + 0.9 * resonMag(f, 550, 80)
                          + 0.5 * resonMag(f, 1100, 300) + (0.6 + 1.2 * p) * resonMag(f, 2600, 1300);
        const double grip = std::min(1.0, 0.12 + std::abs(std::sin(PI * h * bow)));
        s[h] = polar(grip * body / h / (1 + std::pow(h / cut, 2.0)), 0.8 * p * wander(91, h, p, 1.0) + TAU * rnd(1322, h));
    }
}

void brassSwell(double p, Spectrum& s) {
    // Blowing harder steepens the wave: upper harmonics grow faster than the fundamental
    const double cut = sweep(1.1, 30, p);
    for (int h = 1; h <= kTop; ++h) {
        const double f = 175.0 * h;
        const double bell = 0.55 + 0.7 * resonMag(f, 520, 380) + 1.3 * p * resonMag(f, 1250, 700) + 0.9 * p * resonMag(f, 2400, 900);
        s[h] = polar(bell / std::pow(h, 0.85) / (1 + std::pow(h / cut, 2.6)), TAU * rnd(1331, h));
    }
}

void fluteBreath(double p, Spectrum& s) {
    const double air = 0.012 + 0.16 * std::pow(p, 1.3);
    const double tone[] { 0, 1, mix(0.16, 0.75, p), mix(0.1, 0.3, p), mix(0.03, 0.2, p), mix(0.015, 0.08, p), 0.02, 0.01 };
    for (int h = 1; h <= kTop; ++h) {
        const double f = 440.0 * h, band = std::min(1.0, f / 1500) / (1 + std::pow(f / 7500, 2.0));
        const Cx noise = polar(air * band * (0.35 + rnd(101, h)) * (1 + 0.6 * wander(102, h, p, 3)),
                                    TAU * (rnd(103, h) + (rnd(104, h) - 0.5) * 5 * p));
        s[h] = (h < 8 ? polar(tone[h], 0.1 * (h - 1.0)) : Cx(0)) + noise;
    }
}

void ePiano(double p, Spectrum& s) {
    // A tine swinging past an off-centre magnetic pickup: velocity times the slope of the field it moves through
    const double swing = sweep(0.22, 1.9, p), offset = mix(0.62, 0.42, p), strike = 0.01 + 0.05 * p;
    draw(s, [&](double t) {
        const double th = TAU * t, y = (swing * std::sin(th) + offset) / 0.75, d = 1 + y * y;
        return swing * (std::cos(th) + strike * 7 * std::cos(7 * th)) * y / (d * d);
    });
}

void glass(double p, Spectrum& s) {
    // Wine-glass modes (1 : 2.32 : 4.25 : 6.63 : 9.38 : 12.2) rounded onto harmonics of the octave, with close neighbours
    partials({ { 1, 0.45, 0 }, { 2, 0.95, 0 }, { 5, 0.45, 0.12 }, { 9, 0.5, 0.28 }, { 10, 0.2, 0.35 }, { 13, 0.45, 0.42 }, { 14, 0.18, 0.5 },
               { 19, 0.4, 0.55 }, { 24, 0.34, 0.63 }, { 25, 0.18, 0.68 }, { 31, 0.3, 0.72 }, { 39, 0.26, 0.8 }, { 40, 0.14, 0.84 },
               { 52, 0.22, 0.86 }, { 67, 0.18, 0.9 }, { 85, 0.14, 0.9 } }, 211, p, 3.2, 0.45, s);
}

void pluckedHarm(double p, Spectrum& s) {
    // An open pluck, then the finger touches the string's nodes: 2nd, 3rd, 4th, 5th and 7th harmonics in turn
    static constexpr int node[] { 1, 2, 3, 4, 5, 7 };
    const double x = p * 5;
    const int seg = std::min((int) x, 4);
    auto rings = [](int h, int n) { return h % n == 0 ? std::sqrt((double) n) : (h == 1 ? 0.4 : 0.09); };
    for (int h = 1; h <= kTop; ++h) {
        const double touch = mix(rings(h, node[seg]), rings(h, node[seg + 1]), x - seg);
        s[h] = polar(touch * (0.15 + std::abs(std::sin(PI * h * 0.137))) * std::pow(h, -0.95) * std::exp(-h / 55.0), TAU * rnd(121, h));
    }
}

// ------------------------------------------------------------------ spectral

void harmonicSeries(double p, Spectrum& s) {
    const double centre = 1 + 23 * std::pow(p, 1.15);
    for (int h = 1; h <= 64; ++h) {
        const double d = (h - centre) / 0.62;
        s[h] = std::exp(-0.5 * d * d);
    }
    s[1] += 0.3 * ease(0, 0.12, p);
}

void oddEven(double p, Spectrum& s) {
    const double even = ease(0, 0.55, p), odd = 1 - ease(0.45, 1, p);
    for (int h = 1; h <= kTop; ++h)
        s[h] = polar((h & 1 ? (h == 1 ? mix(0.35, 1, odd) : odd) : 1.2 * even) * std::pow(h, -0.9) / (1 + std::pow(h / 300.0, 2.0)),
                          TAU * rnd(1380, h));
}

void spectralTilt(double p, Spectrum& s) {
    const double slope = mix(3, 0.4, std::pow(p, 0.75));
    for (int h = 1; h <= kTop; ++h) s[h] = polar(std::pow(h, -slope), -PI * h * (h - 1.0) / kTop);
}

void randomSpectra(double p, Spectrum& s) {
    constexpr int spectra = 7;
    const double x = p * (spectra - 1);
    const int a = std::min((int) x, spectra - 2);
    const double t = ease(0, 1, x - a);
    auto level = [](int k, int h) {
        double v = -26 * rnd(300u + (uint32_t) k, h) - 5.0 * std::log2((double) h);
        for (int b = 0; b < 3; ++b) {                            // each spectrum also gets three broad peaks of its own
            const double d = (std::log2((double) h) - 0.5 - 6.5 * rnd(330u + (uint32_t) k, b)) / 0.45;
            v += 17 * std::exp(-d * d);
        }
        return v;
    };
    for (int h = 1; h <= kTop; ++h)
        s[h] = polar(db(h == 1 ? -4.0 : mix(level(a, h), level(a + 1, h), t)), TAU * rnd(350, h));
}

void shepard(double p, Spectrum& s) {
    // Octave-spaced partials m * 2^k under a fixed bell. m climbs 8..16 and 16 is 8 again, so the last frame equals the first
    const double x = p * 8;
    const int step = std::min((int) x, 7);
    for (int k = 0; k < 2; ++k) {
        const double g = std::sin(0.5 * PI * (k ? x - step : 1 - (x - step)));
        int m = 8 + step + k;
        while (m % 2 == 0) m /= 2;
        for (int h = m; h <= kTop; h *= 2) {
            const double d = (std::log2((double) h) - 3.6) / 1.7;
            s[h] = polar(g * std::exp(-d * d), TAU * rnd(360, h));
        }
    }
    s[1] += 0.35;
}

void noiseCycle(double p, Spectrum& s) {
    const double slope = mix(0.95, 0.15, p);
    for (int h = 1; h <= kTop; ++h)
        s[h] = polar(std::pow(h, -slope) * std::sqrt(-std::log(1 - 0.98 * rnd(401, h))) * (1 + 0.5 * wander(402, h, p, 2)),
                          TAU * (rnd(1178, h) + (rnd(404, h) - 0.5) * 4 * p));
}

void chaos(double p, Spectrum& s) {
    // Repeatedly folding a lopsided sine through the logistic map: position deepens the folding and pushes r towards 4
    const double depth = 5 * p, r = mix(3.3, 3.97, p);
    const int whole = std::min((int) depth, 4);
    draw(s, [&](double t) {
        const double th = TAU * t;
        double v = 0.5 + 0.47 * std::sin(th + 0.7 * std::sin(th + 0.9));
        const double dry = v;
        for (int i = 0; i < whole; ++i) v = r * v * (1 - v);
        return mix(v, r * v * (1 - v), depth - whole) + 0.45 * p * dry;
    });
}

void dustGrid(double p, Spectrum& s) {
    // Struck resonant grains landing on a 32-step grid; position fills the grid
    Drawing w {};
    const double filled = mix(5, 32, p);
    for (int j = 0; j < 32; ++j) {
        const int slot = (j * 13 + 5) % 32;                      // visits every slot, never neighbours in a row
        const double g = std::clamp(filled - j, 0.0, 1.0) * mix(0.45, 1, rnd(501, j)) * (rnd(502, j) < 0.5 ? -1 : 1);
        if (g == 0) continue;
        const Cx step = std::exp(Cx(-(20 + 40 * rnd(504, j)), TAU * sweep(5, 70, rnd(503, j))) / (double) kDraw);
        Cx z = g;
        for (int i = 0; i < kDraw / 3; ++i, z *= step) w[(size_t) ((slot * (kDraw / 32) + i) & (kDraw - 1))] += z.imag() + 0.3 * z.real();
    }
    analyse(w, s);
}

// ------------------------------------------------------------------ table list

struct Recipe { const char* name; int frames; void (*fill)(double p, Spectrum& s); };

constexpr Recipe kRecipes[] {
    { "Init Shapes", 25, initShapes }, { "Sine to Saw", 28, sineToSaw }, { "Analog Saw", 20, analogSaw }, { "Analog Square", 20, analogSquare },
    { "PWM", 40, pwm }, { "Tri Fold", 36, triFold }, { "Sine Fold", 32, sineFold }, { "Saw Stack", 40, sawStack },
    { "Octave Saws", 21, octaveSaws }, { "Fifth Stack", 21, fifthStack }, { "Hard Sync Saw", 40, hardSyncSaw },
    { "Hard Sync Square", 40, hardSyncSquare }, { "Soft Sync Sine", 36, softSyncSine },
    { "FM 1-1", 28, fm11 }, { "FM 2-1", 28, fm21 }, { "FM 3-1", 28, fm31 }, { "FM 7-2", 28, fm72 }, { "FM Feedback", 28, fmFeedback },
    { "DX Tine", 24, dxTine }, { "Bell Partials", 28, bellPartials }, { "Phase Grit", 32, phaseGrit }, { "Bit Steps", 36, bitSteps },
    { "Sample Crush", 40, sampleCrush }, { "Binary", 33, binary }, { "XOR Digital", 36, xorDigital },
    { "Vowels", 29, vowels }, { "Choir Ahh", 28, choirAhh }, { "Talk Box", 36, talkBox }, { "Throat", 29, throat },
    { "Growl 1", 36, growl1 }, { "Growl 2", 36, growl2 }, { "Screech", 36, screech }, { "Reese Motion", 40, reeseMotion },
    { "Acid Res", 40, acidRes }, { "Res Square", 32, resSquare }, { "Comb Sweep", 40, combSweep },
    { "Drawbar Organ", 17, drawbarOrgan }, { "Reed", 20, reed }, { "String Bow", 28, stringBow }, { "Brass Swell", 24, brassSwell },
    { "Flute Breath", 28, fluteBreath }, { "E-Piano", 24, ePiano }, { "Glass", 28, glass }, { "Plucked Harm", 26, pluckedHarm },
    { "Harmonic Series", 40, harmonicSeries }, { "Odd Even", 21, oddEven }, { "Spectral Tilt", 24, spectralTilt },
    { "Random Spectra", 25, randomSpectra }, { "Shepard", 33, shepard }, { "Noise Cycle", 28, noiseCycle }, { "Chaos", 40, chaos },
    { "Dust Grid", 28, dustGrid },
};

const Recipe& recipeFor(int index) {
    const auto& name = wavetableNames()[(size_t) std::clamp(index, 0, WavetableBank::count() - 1)];
    for (const auto& r : kRecipes) if (name == r.name) return r;
    return kRecipes[0];
}

// ------------------------------------------------------------------ levels

// How loud a harmonic sounds relative to its amplitude, for a note around A2: less at the bottom, more around 3 kHz.
double earWeight(int h) {
    const double f = 110.0 * h, d = std::log2(f / 3000) / 1.3;
    return 0.5 + 0.5 * f * f / (f * f + 300.0 * 300) + 0.35 * std::exp(-d * d);
}

constexpr double kLoudness = 0.30, kPeak = 0.97;

struct Level { double loud, peak; };                                     // of one frame; the peak is the highest of all mips

std::vector<Level> measure(const std::vector<Spectrum>& frames) {
    std::array<double, (size_t) kTop + 1> weight {};
    for (int h = 1; h <= kTop; ++h) weight[(size_t) h] = earWeight(h);
    std::vector<double> a(2 * Wavetable::kFrameSize), b(a.size());       // 2x oversampled to catch inter-sample peaks
    const Spectrum silence;
    std::vector<Level> out(frames.size());
    for (size_t f = 0; f < frames.size(); f += 2) {
        const bool pair = f + 1 < frames.size();
        double peaks[2] { 1e-10, 1e-10 };
        for (int m = 0; m < Wavetable::kMips; ++m) {                     // losing upper harmonics can raise the peak, so ask every mip
            const int n = std::clamp(8192 >> m, 256, (int) a.size());
            synthesise(frames[f], pair ? frames[f + 1] : silence, 1024 >> m, log2i(n), a.data(), b.data());
            for (int i = 0; i < n; ++i) {
                peaks[0] = std::max(peaks[0], std::abs(a[(size_t) i]));
                peaks[1] = std::max(peaks[1], std::abs(b[(size_t) i]));
            }
        }
        for (size_t k = 0; k < (pair ? 2u : 1u); ++k) {
            const auto& s = frames[f + k];
            double loud = 1e-20;
            for (int h = 1; h <= kTop; ++h) loud += 0.5 * std::norm(s[h]) * weight[(size_t) h] * weight[(size_t) h];
            out[f + k] = { std::sqrt(loud), peaks[k] };
        }
    }
    return out;
}

std::vector<Spectrum> makeSpectra(int index) {
    const auto& r = recipeFor(index);
    std::vector<Spectrum> out((size_t) r.frames);
    for (int f = 0; f < r.frames; ++f) r.fill(r.frames > 1 ? (double) f / (r.frames - 1) : 0.0, out[(size_t) f]);
    const auto levels = measure(out);
    for (size_t f = 0; f < out.size(); ++f) {
        const double g = std::min(kLoudness / levels[f].loud, kPeak / levels[f].peak);
        for (auto& c : out[f].c) c *= g;
    }
    return out;
}

// ------------------------------------------------------------------ mip layout

// Sizes trade memory against Hermite interpolation noise, which falls about 20 dB per doubling. Factory tables with many
// frames use the first row, the others the second. Mip 1 may exceed mip 0: it serves 20-45 Hz notes, mip 0 only what lies below.
// Own tables use the third: they are read at 96 kHz when they are resampled again, where mip 0 plays those notes too.
constexpr int kGuard = 4;                                                // one before, three after
constexpr int kRichFrames = 29;
constexpr int kSizes[3][Wavetable::kMips] {
    { 2048, 2048, 2048, 1024, 1024, 512, 256, 256, 128, 128, 64 },
    { 2048, 4096, 2048, 2048, 1024, 512, 512, 256, 128, 128, 64 },
    { 4096, 4096, 2048, 2048, 1024, 512, 512, 256, 128, 128, 64 },
};
constexpr auto kOffsets = [] {
    std::array<std::array<int, Wavetable::kMips + 1>, 3> o {};
    for (size_t l = 0; l < 3; ++l)
        for (size_t m = 0; m < (size_t) Wavetable::kMips; ++m) o[l][m + 1] = o[l][m] + kSizes[l][m] + kGuard;
    return o;
}();

std::unique_ptr<Wavetable> assemble(const std::vector<Spectrum>& spectra, int sizes) {
    auto t = std::make_unique<Wavetable>();
    t->frames = (int) spectra.size();
    t->sizes = sizes;
    const auto layout = (size_t) sizes;
    t->data.resize((size_t) t->frames * (size_t) kOffsets[layout][Wavetable::kMips]);

    std::vector<double> a(4096), b(4096);
    const Spectrum silence;
    for (int m = 0; m < Wavetable::kMips; ++m) {
        const int n = kSizes[layout][m];
        for (int f = 0; f < t->frames; f += 2) {
            const bool pair = f + 1 < t->frames;
            synthesise(spectra[(size_t) f], pair ? spectra[(size_t) f + 1] : silence, 1024 >> m, log2i(n), a.data(), b.data());
            for (int k = 0; k < (pair ? 2 : 1); ++k) {
                const double* src = k ? b.data() : a.data();
                float* dst = const_cast<float*>(t->frame(m, f + k));
                for (int i = -1; i < n + 3; ++i) dst[i] = (float) src[(i + n) & (n - 1)];
            }
        }
    }
    return t;
}

} // namespace

// ------------------------------------------------------------------ public

int Wavetable::mipSize(int m) const { return kSizes[sizes][m]; }

const float* Wavetable::frame(int m, int f) const {
    const auto& off = kOffsets[(size_t) sizes];
    return data.data() + (ptrdiff_t) off[(size_t) m] * frames + (ptrdiff_t) f * (mipSize(m) + kGuard) + 1;
}

int Wavetable::mipFor(float cyclesPerSample) {
    // Mip m is safe while (1024 >> m) * inc < 1/2, that is inc * 2048 < 2^m
    const float x = std::abs(cyclesPerSample) * 2048.f;
    if (x < 1.f) return 0;
    if (! (x < 1024.f)) return kMips - 1;                                // also catches NaN
    int e = 0;
    std::frexp(x, &e);
    return std::min(e, kMips - 1);
}

void Wavetable::display(float pos, float* out, int n) const {
    const float x = std::clamp(pos, 0.f, 1.f) * (float) (frames - 1);
    const int f0 = std::clamp((int) x, 0, frames - 1), f1 = std::min(f0 + 1, frames - 1);
    const float mixF = x - (float) f0;
    const float* a = frame(0, f0);
    const float* b = frame(0, f1);
    const int size = mipSize(0);
    for (int i = 0; i < n; ++i) {
        const float ph = (float) i * (float) size / (float) n;
        const int k = std::min((int) ph, size - 1);
        const float t = ph - (float) k;
        out[i] = lerp(lerp(a[k], a[k + 1], t), lerp(b[k], b[k + 1], t), mixF);
    }
}

WavetableBank& WavetableBank::instance() { static WavetableBank bank; return bank; }

const Wavetable* WavetableBank::get(int index) {
    const auto i = (size_t) std::clamp(index, 0, count() - 1);
    const auto* t = ready[i].load(std::memory_order_acquire);
    if (t == nullptr && ! wanted[i].load(std::memory_order_relaxed)) wanted[i].store(true, std::memory_order_relaxed);
    return t;
}

const Wavetable* WavetableBank::ensure(int index) {
    const auto i = (size_t) std::clamp(index, 0, count() - 1);
    if (const auto* t = ready[i].load(std::memory_order_acquire)) return t;
    build(i);
    return ready[i].load(std::memory_order_acquire);
}

// Returns false if another thread got there first.
bool WavetableBank::build(size_t i) {
    // Built outside the lock so different tables build in parallel; a second caller for the same one waits for it.
    std::unique_lock<std::mutex> lock(mutex);
    builtSignal.wait(lock, [&] { return ! building[i]; });
    if (ready[i].load(std::memory_order_relaxed) != nullptr) return false;
    building[i] = true;
    lock.unlock();
    std::unique_ptr<Wavetable> made;
    try { const auto spectra = makeSpectra((int) i); made = assemble(spectra, (int) spectra.size() <= kRichFrames ? 1 : 0); }
    catch (...) { lock.lock(); building[i] = false; builtSignal.notify_all(); throw; }
    lock.lock();
    owned[i] = std::move(made);
    ready[i].store(owned[i].get(), std::memory_order_release);
    building[i] = false;
    builtSignal.notify_all();
    return true;
}

int WavetableBank::buildWanted() {
    int built = 0;
    for (size_t i = 0; i < (size_t) count(); ++i)
        if (wanted[i].exchange(false, std::memory_order_relaxed) && ready[i].load(std::memory_order_acquire) == nullptr && build(i)) ++built;
    return built;
}

std::unique_ptr<Wavetable> tableFromHarmonics(const std::vector<std::complex<float>>& c, int frames) {
    if (frames < 1 || c.size() < (size_t) frames) return nullptr;
    const size_t harmonics = c.size() / (size_t) frames;
    std::vector<Spectrum> s((size_t) frames);
    for (size_t f = 0; f < s.size(); ++f)
        for (size_t h = 1; h <= std::min(harmonics, (size_t) kTop); ++h) s[f].c[h] = c[f * harmonics + h - 1];

    // Loudness counts where the table is loud: frames within 10 dB of the average, as loudness meters do it
    const auto levels = measure(s);
    double power = 0, peak = 0;
    for (const bool gated : { false, true }) {
        double sum = 0; int n = 0;
        for (const auto& l : levels) if (! gated || l.loud * l.loud >= 0.1 * power) { sum += l.loud * l.loud; ++n; }
        power = sum / std::max(1, n);
    }
    for (const auto& l : levels) peak = std::max(peak, l.peak);
    // Spiky frames may cost the whole table 3 dB; what still sticks out after that is turned down frame by frame.
    double g = kLoudness / std::sqrt(power);
    g /= std::clamp(g * peak / kPeak, 1.0, 1.413);
    if (peak > 1e-9)
        for (size_t f = 0; f < s.size(); ++f) for (auto& x : s[f].c) x *= std::min(g, kPeak / levels[f].peak);
    return assemble(s, 2);
}

std::vector<std::vector<float>> generateWavetable(int index) {
    const auto spectra = makeSpectra(index);
    std::vector<std::vector<float>> out;
    std::vector<double> a(Wavetable::kFrameSize), b(Wavetable::kFrameSize);
    for (const auto& s : spectra) {
        synthesise(s, Spectrum {}, kTop, log2i(Wavetable::kFrameSize), a.data(), b.data());
        out.emplace_back(a.begin(), a.end());
    }
    return out;
}

} // namespace ichor
