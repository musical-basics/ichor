// Slicing works in the sound's own time, counted in cycles of its fundamental. A frame is the sound around one moment seen
// through a Hann window two cycles long and folded onto one cycle. That window has two properties that matter here:
//  - its copies one cycle apart add up to 1, so a sound that does not change comes out exactly, partials of neighbouring
//    harmonics do not leak into each other, and nothing has to be crossfaded to make the cycle close;
//  - it is 1 at its centre and 0 one cycle away, so when all frames count their phase from the same moment, playing through
//    them at the old speed gives back the old waveform, however fast it moves, up to the distance between frames.
#include "Resample.h"
#include "Engine.h"
#include <complex>
#include <numeric>

namespace ichor {
namespace {

using Cx = std::complex<double>;
constexpr double TAU = 6.283185307179586;
constexpr double kTop = 20500;                      // Hz; nothing above is stored
constexpr int kMaxHarmonics = 1023;
constexpr double kStep = 1.0 / 3, kSilent = 1e-5;   // dB per amplitude step (see TableData.cpp); -100 dBFS

// ------------------------------------------------------------------ table bytes

double mix(double a, double b, double t) { return a + (b - a) * t; }
double amplitude(uint8_t a) { static const auto t = [] { std::array<double, 256> v {}; for (size_t i = 1; i < 256; ++i) v[i] = std::pow(10.0, ((double) i - 255) * kStep / 20); return v; }(); return t[a]; }

TableData pack(const std::vector<std::vector<Cx>>& frames) {
    double top = 0;
    for (const auto& f : frames) for (const Cx& c : f) top = std::max(top, std::abs(c));
    TableData t;
    if (! (top > kSilent) || ! std::isfinite(top)) return t;
    auto level = [&](const Cx& c) { const double a = std::abs(c) / top; return a > 0 ? std::max(0L, std::lround(255 + 20 * std::log10(a) / kStep)) : 0L; };
    size_t n = 1;
    for (const auto& f : frames) for (size_t h = n; h < f.size(); ++h) if (level(f[h]) > 0) n = h + 1;
    t.frames = (int) frames.size(); t.harmonics = (int) n;
    t.amp.assign(frames.size() * n, 0); t.phase = t.amp;
    for (size_t f = 0, at = 0; f < frames.size(); ++f)
        for (size_t h = 0; h < n; ++h, ++at) {
            const Cx c = frames[f][h];
            t.amp[at] = (uint8_t) level(c);
            if (t.amp[at] != 0) t.phase[at] = (uint8_t) (std::lround(std::arg(c) / TAU * 256) & 255);
        }
    return t;
}

// ------------------------------------------------------------------ slicing

// A stretch of sound and where each of its samples stands, in cycles since the first one. Phases rise, not always evenly.
struct Stretch {
    const float* x; std::vector<double> at; double end;       // end: the phase one sample after the last
    double step(size_t i) const { return (i + 1 < at.size() ? at[i + 1] : end) - at[i]; }
};

// The cycle around `centre`: amplitudes of harmonics first, first + 1, ... (in units of `unit` cycles) as Im(c exp(i 2 pi h phase)).
// Beyond the ends of the stretch its first and last cycle go on repeating, so the frames there are whole cycles made of
// nothing that lies outside.
void cycleAt(const Stretch& s, double centre, std::vector<Cx>& out) {
    const size_t harmonics = out.size(), lanes = 4, blocks = (harmonics + lanes - 1) / lanes;
    std::vector<double> re(blocks * lanes), im(blocks * lanes);
    auto window = [](double d) { return std::abs(d) < 1 ? 0.5 + 0.5 * std::cos(0.5 * TAU * d) : 0.0; };
    const auto from = std::lower_bound(s.at.begin(), s.at.end(), centre - 2) - s.at.begin();
    for (size_t i = (size_t) from; i < s.at.size() && s.at[i] < centre + 2; ++i) {
        const double p = s.at[i];
        double w = window(p - centre);
        if (p - 1 < 0) w += window(p - 1 - centre);
        if (p + 1 >= s.end) w += window(p + 1 - centre);
        w *= (double) s.x[i] * s.step(i);
        if (w == 0) continue;
        double zr[lanes], zi[lanes];
        for (size_t k = 0; k < lanes; ++k) { const double a = -TAU * std::remainder((double) (k + 1) * p, 1.0); zr[k] = w * std::cos(a); zi[k] = w * std::sin(a); }
        const double a = -TAU * std::remainder((double) lanes * p, 1.0), c = std::cos(a), d = std::sin(a);
        for (size_t b = 0; b < blocks; ++b) {
            double* r = re.data() + b * lanes; double* q = im.data() + b * lanes;
            for (size_t k = 0; k < lanes; ++k) {
                r[k] += zr[k]; q[k] += zi[k];
                const double t = zr[k] * c - zi[k] * d;
                zi[k] = zr[k] * d + zi[k] * c; zr[k] = t;
            }
        }
    }
    for (size_t h = 0; h < harmonics; ++h) out[h] = Cx(-2 * im[h], 2 * re[h]);
}

TableData slice(const Stretch& s, int frames, double lowestHz) {
    const auto harmonics = (size_t) std::clamp((int) (kTop / lowestHz), 1, kMaxHarmonics), count = (size_t) std::clamp(frames, 1, 64);
    std::vector<std::vector<Cx>> f(count, std::vector<Cx>(harmonics));
    for (size_t k = 0; k < count; ++k) {                                      // evenly spread in time, also when the pitch moves
        const double x = (count > 1 ? (double) k / (double) (count - 1) : 0.5) * (double) s.at.size();
        const auto i = std::min((size_t) x, s.at.size() - 1);
        cycleAt(s, s.at[i] + (x - (double) i) * s.step(i), f[k]);
    }
    // Cycles start where the stretch starts and are left that way. Turning them all to a nicer starting point would look harmless,
    // but the movement would then run ahead of the waveform: played at the old speed, two neighbouring cycles of the sound would
    // be heard mixed, and in a fast growl those are different enough to cancel.
    return pack(f);
}

// ------------------------------------------------------------------ finding the pitch

using Signal = std::vector<float>;

// Linear-phase low-pass that keeps every down-th sample
Signal lowpassed(const Signal& x, double cut, double rate, int down = 1) {
    const int half = (int) std::ceil(2.0 * rate / cut), n = (int) x.size();
    std::vector<float> fir((size_t) (2 * half + 1));
    float sum = 0;
    for (int i = -half; i <= half; ++i) {
        const double t = TAU * cut * i / rate, w = 0.5 + 0.5 * std::cos(0.5 * TAU * i / (half + 1));
        sum += fir[(size_t) (i + half)] = (float) (w * (i == 0 ? 1.0 : std::sin(t) / t));
    }
    Signal y((size_t) (n / down));
    for (int i = 0; i < (int) y.size(); ++i) {
        const int at = i * down - half, first = std::max(0, -at), last = std::min(2 * half, n - 1 - at);
        float v = 0;
        for (int k = first; k <= last; ++k) v += x[(size_t) (at + k)] * fir[(size_t) k];
        y[(size_t) i] = v / sum;
    }
    return y;
}
Signal minus(Signal a, const Signal& b) { for (size_t i = 0; i < a.size(); ++i) a[i] -= b[i]; return a; }

// Loudness inside the cycle, above the lowest partials. Growls that turn their phases so fast that no cycle looks like the one
// before still pulse once per cycle.
Signal pulse(const Signal& x, double rate) {
    Signal y = minus(x, lowpassed(x, 300, rate));
    for (float& v : y) v = std::abs(v);
    y = lowpassed(y, 500, rate);
    return minus(y, lowpassed(y, 25, rate));
}

// Formants removed by linear prediction, block by block
Signal whitened(const Signal& x) {
    constexpr int order = 16, block = 1024;
    const int n = (int) x.size();
    Signal y(x.size());
    for (int from = 0; from < n; from += block) {
        const int first = std::max(0, from - block / 2), last = std::min(n, from + block + block / 2);
        std::array<double, order + 1> r {}, a {}, old {};
        for (int k = 0; k <= order; ++k) for (int i = first + k; i < last; ++i) r[(size_t) k] += (double) x[(size_t) i] * (double) x[(size_t) (i - k)];
        double e = r[0] = r[0] * 1.000001 + 1e-12;
        a[0] = 1;
        for (size_t k = 1; k <= order; ++k) {                                // Levinson-Durbin
            double sum = r[k];
            for (size_t j = 1; j < k; ++j) sum += a[j] * r[k - j];
            const double c = -sum / e;
            old = a;
            for (size_t j = 1; j < k; ++j) a[j] = old[j] + c * old[k - j];
            a[k] = c;
            e *= 1 - c * c;
        }
        for (int i = from; i < std::min(n, from + block); ++i) for (int k = 0; k <= std::min(i, order); ++k) y[(size_t) i] += (float) a[(size_t) k] * x[(size_t) (i - k)];
    }
    return y;
}

// How alike the signal is to itself, -1..1, when moved by 0, 1, 2, ... samples; moments where a likeness shows count most.
// present: 0..1, whether there is anything in it at all, that is, clearly more than `floor` times the power of the whole sound.
std::vector<double> likeness(const Signal& s, const Signal& whole, double floor, int shortest, int lags, double& present) {
    const int window = std::max(3 * lags / 2, 800), n = (int) s.size();
    std::vector<double> total((size_t) lags), now((size_t) lags);
    double weight = 0;
    present = 0;
    for (int from = 0; from + 5 * lags / 4 <= n; from += window / 2) {
        const int len = std::min(window, n - from - lags);
        const float* p = s.data() + from;
        double energy = 1e-20, here = 0;
        for (int i = 0; i < len; ++i) { energy += (double) whole[(size_t) (from + i)] * (double) whole[(size_t) (from + i)]; here += (double) p[i] * (double) p[i]; }
        const double share = here / (here + floor * energy);
        here += floor * energy;
        double there = here, top = 0;
        for (int l = 0; l < lags; ++l) {
            float dot = 0;
            for (int i = 0; i < len; ++i) dot += p[i] * p[i + l];
            now[(size_t) l] = dot / std::sqrt(here * std::max(there, 1e-3 * here));
            if (l >= shortest) top = std::max(top, now[(size_t) l]);
            there += (double) p[len + l] * (double) p[len + l] - (double) p[l] * (double) p[l];
        }
        const double w = energy / len * std::pow(top, 4);
        for (int l = 0; l < lags; ++l) total[(size_t) l] += w * now[(size_t) l];
        weight += w; present += w * share;
        if (from + window + lags > n) break;
    }
    if (! (weight > 1e-14)) weight = 1e30;                                    // silence
    for (double& t : total) t /= weight;
    present /= weight;
    return total;
}

// Sharpens a period (in samples) that is right to within `error` of itself. If it is off, every harmonic turns from cycle to cycle
// in proportion to its number. Which turn fits most harmonics is asked without regard to their strength, because the strong ones
// sit in formants, whose movement turns them as well. First with few harmonics and neighbouring cycles, then with more and
// further apart.
double refine(const Signal& x, double rate, double period, double error) {
    for (int pass = 0; pass < 5; ++pass) {
        Stretch s { x.data(), std::vector<double>(x.size()), (double) x.size() / period };
        for (size_t i = 0; i < s.at.size(); ++i) s.at[i] = (double) i / period;
        const int top = std::clamp((int) (std::min(kTop, 0.45 * rate) * period / rate), 1, kMaxHarmonics), use = std::clamp((int) (0.3 / error), std::min(4, top), top);
        const int cycles = std::min(100, (int) s.end - 1);
        if (cycles < 2) return period;
        std::vector<std::vector<Cx>> c((size_t) cycles, std::vector<Cx>((size_t) use));
        for (size_t k = 0; k < c.size(); ++k) {
            cycleAt(s, (double) k + 1, c[k]);
            double loudest = 1e-9;
            for (const Cx& v : c[k]) loudest = std::max(loudest, std::abs(v));
            for (Cx& v : c[k]) v = std::abs(v) > 1e-3 * loudest ? v / std::abs(v) : 0.0;
        }
        double off = 0, within = error;
        for (int apart = 1; apart < cycles && apart * 4 <= cycles * 3; apart *= 2) {
            std::vector<Cx> turn((size_t) use);
            double total = 0;
            for (size_t h = 0; h < turn.size(); ++h) {
                double count = 0;
                for (size_t k = 0; k + (size_t) apart < c.size(); ++k) { const Cx v = c[k + (size_t) apart][h] * std::conj(c[k][h]); turn[h] += v; count += std::norm(v); }
                const double steady = std::abs(turn[h]) / std::max(1.0, count);             // harmonics that turn evenly know best
                turn[h] *= steady;
                total += std::abs(turn[h]);
            }
            auto fit = [&](double t) { double v = 0; const Cx one = std::polar(1.0, -TAU * t); Cx z = one; for (const Cx& q : turn) { v += q.real() * z.real() - q.imag() * z.imag(); z *= one; } return v; };
            const double step = 1.0 / (12 * use), reach = std::ceil(apart * within / step) + 1;
            double best = -1e9, at = 0;
            for (double k = -reach; k <= reach; ++k) if (const double v = fit(apart * off + k * step); v > best) { best = v; at = apart * off + k * step; }
            if (best < 0.35 * total || best < 2.5 * std::sqrt((double) use)) break;                   // no better than chance
            const double l = fit(at - step), r = fit(at + step), bend = l - 2 * best + r;
            off = (at + (bend < 0 ? 0.5 * (l - r) / bend * step : 0)) / apart;
            within = 0.4 / (use * apart);
        }
        if (within >= error) return period;
        period /= 1 + off;
        error = within;
        if (use == top && pass > 0 && std::abs(off) < 0.2 / (top * s.end)) break;
    }
    return period;
}

// How much the cycles of a sound change from each third of a cycle to the next if it is cut with this period: least with the right one
double unrest(const Signal& x, double rate, double period) {
    Stretch s { x.data(), std::vector<double>(x.size()), (double) x.size() / period };
    for (size_t i = 0; i < s.at.size(); ++i) s.at[i] = (double) i / period;
    const auto harmonics = (size_t) std::clamp((int) (std::min(kTop, 0.45 * rate) * period / rate), 1, kMaxHarmonics);
    std::vector<Cx> before(harmonics), now(harmonics);
    double moved = 0, all = 1e-20;
    const int steps = std::min(60, (int) (3 * s.end));
    for (int k = 0; k <= steps; ++k) {
        cycleAt(s, k / 3.0, now);
        if (k > 0) for (size_t h = 0; h < harmonics; ++h) { moved += std::abs(now[h] - before[h]); all += std::abs(now[h]) + std::abs(before[h]); }
        std::swap(now, before);
    }
    return moved / all;
}

// ------------------------------------------------------------------ playing the patch

constexpr double kRate = 96000;                     // twice the usual rate: the oscillators keep every harmonic up to 20 kHz there

double plainNow(const Engine& e, int i) { return toPlain(i, e.getParamNorm(i) + e.ui.modOffset[(size_t) i].load(std::memory_order_relaxed)); }
double semitones(const Engine& e, int osc) {
    return 12 * plainNow(e, P::osc(osc, P::OscOctave)) + plainNow(e, P::osc(osc, P::OscSemi)) + plainNow(e, P::osc(osc, P::OscPitch)) + 0.01 * plainNow(e, P::osc(osc, P::OscFine));
}

// Which sources shape the sound: oscillators that are heard, and whatever modulates those.
struct Sources { std::array<bool, kNumOsc> osc {}; bool sub = false; int lead = -1; };
Sources sourcesOf(const Patch& p, bool withSub) {
    Sources s;
    auto value = [&](int i) { return p.values[(size_t) i]; };
    auto moved = [&](int i) { return std::any_of(p.routes.begin(), p.routes.end(), [&](const ModRoute& r) { return r.active() && r.dest == i; }); };
    auto open = [&](int i) { return value(i) > 0 || moved(i); };
    auto on = [&](int i) { return asBool(value(P::osc(i, P::OscOn))) || moved(P::osc(i, P::OscOn)); };
    double loudest = 0;
    for (int i = 0; i < kNumOsc; ++i) {
        const int level = P::osc(i, P::OscLevel);
        if (! on(i) || ! open(level)) continue;
        s.osc[(size_t) i] = true;
        const double l = std::max(value(level), moved(level) ? 0.3f : 0.f);
        if (l > loudest) { loudest = l; s.lead = i; }
    }
    const bool subOn = asBool(value(P::sub(P::SubOn))) || moved(P::sub(P::SubOn));
    s.sub = withSub && subOn && open(P::sub(P::SubLevel));
    for (int round = 0; round < kNumOsc; ++round)
        for (int i = 0; i < kNumOsc; ++i) if (s.osc[(size_t) i])
            for (const auto& [mode, amount] : { std::pair(P::OscWarp1, P::OscWarp1Amt), std::pair(P::OscWarp2, P::OscWarp2Amt) }) {
                const int m = asInt(value(P::osc(i, mode)));
                if (! open(P::osc(i, amount))) continue;
                if (m == WarpFmSub) s.sub |= subOn;
                const int by = m >= WarpFmA && m <= WarpFmC ? m - WarpFmA : (m >= WarpAmA && m <= WarpAmC ? m - WarpAmA : (m >= WarpRmA && m <= WarpRmC ? m - WarpRmA : -1));
                if (by >= 0 && on(by)) s.osc[(size_t) by] = true;
            }
    return s;
}

// How many times the cycle of a source `semis` above the note may have to be doubled until the note's cycle holds it: 0..2
int doublings(double semis) {
    const double ratio = std::exp2(semis / 12);
    for (int k = 0; k <= 2; ++k) { const double r = ratio * (1 << k), whole = std::round(r); if (whole >= 1 && std::abs(r - whole) < 0.004 * r) return k; }
    return std::clamp((int) -std::floor(semis / 12), 0, 2);
}

// One long note from the start of the song. The pitch is known, whatever moves it: the engine says after every block how far the
// modulation has taken it.
struct Take { std::vector<float> mono; std::vector<double> global, own; };    // semitones after every block: of the note, of the leading oscillator against it
Take play(const Patch& p, const BounceSettings& set, int samples, double perBeat, int lead) {
    auto e = std::make_unique<Engine>();
    e->prepare(kRate);
    e->loadPatch(p);
    auto events = std::make_unique<EventList>();
    const int note = std::clamp(set.note, 0, 127);
    events->push({ 0, NoteEvent::ModWheel, 0, std::clamp(set.wheel, 0.f, 1.f) });
    events->push({ 0, NoteEvent::On, note, std::clamp(set.velocity, 0.01f, 1.f) });
    Transport t; t.bpm = 60 * kRate / perBeat; t.playing = true;
    Take out;
    out.mono.resize((size_t) samples);
    alignas(64) float l[kCtl], r[kCtl];
    for (int pos = 0; pos < samples; pos += kCtl) {
        const int n = std::min(kCtl, samples - pos);
        t.ppq = pos / perBeat;
        e->process(l, r, n, *events, t);
        events->clear();
        for (int i = 0; i < n; ++i) out.mono[(size_t) (pos + i)] = 0.5f * (l[i] + r[i]);
        out.global.push_back(note + plainNow(*e, P::glo(P::GloTranspose)) + plainNow(*e, P::glo(P::GloPitch)) + 0.01 * plainNow(*e, P::glo(P::GloTune)));
        out.own.push_back(lead >= 0 ? semitones(*e, lead) : 0.0);
    }
    return out;
}

} // namespace

// ------------------------------------------------------------------ public

std::shared_ptr<const Wavetable> buildTable(const TableData& d) {
    if (! d.valid()) return nullptr;
    static const auto turn = [] { std::array<std::complex<float>, 256> v; for (size_t i = 0; i < 256; ++i) v[i] = std::polar(1.f, (float) i * kTwoPi / 256); return v; }();
    std::vector<std::complex<float>> c(d.amp.size());
    for (size_t i = 0; i < c.size(); ++i) c[i] = (float) amplitude(d.amp[i]) * turn[d.phase[i]];
    return tableFromHarmonics(c, d.frames);
}

std::shared_ptr<const Wavetable> sharedTable(const std::shared_ptr<const TableData>& d) {
    struct Built { std::weak_ptr<const TableData> data; std::weak_ptr<const Wavetable> table; };
    static std::mutex lock; static std::vector<Built> all;
    const std::lock_guard<std::mutex> oneAtATime(lock);
    std::erase_if(all, [](const Built& b) { return b.data.expired() || b.table.expired(); });
    for (const auto& b : all) if (b.data.lock() == d) if (auto t = b.table.lock()) return t;
    auto t = buildTable(*d);
    if (t != nullptr) all.push_back({ d, t });
    return t;
}

double findPitch(const float* mono, int n, double sampleRate, double near) {
    if (mono == nullptr || n < 1 || ! (sampleRate >= 8000)) return 0;
    n = std::min(n, (int) (4 * sampleRate));
    Signal x(mono, mono + n);
    for (float& v : x) v = std::isfinite(v) ? std::clamp(v, -8.f, 8.f) : 0.f;

    const int down = std::max(1, (int) (sampleRate / 22000));
    const double rate = sampleRate / down, lowest = near > 0 ? near / 1.0595 : 19.9, highest = near > 0 ? near * 1.0595 : 1010;
    const Signal coarse = lowpassed(x, 4000, sampleRate, down);
    const int shortest = std::max(2, (int) (rate / highest) - 1), lags = (int) std::ceil(rate / lowest) + 3;
    std::vector<double> sum((size_t) lags);
    double views = 0;
    for (const auto& [s, floor] : { std::pair(coarse, 1e-9), std::pair(whitened(coarse), 1e-5), std::pair(lowpassed(coarse, 300, rate), 3e-3), std::pair(pulse(coarse, rate), 3e-3) }) {
        double present = 0;
        const auto one = likeness(s, coarse, floor, shortest, lags, present);
        for (size_t l = 0; l < sum.size(); ++l) sum[l] += one[l];
        views += present;
    }
    for (double& v : sum) v /= std::max(1.0, views);
    struct Peak { double lag, height; };
    std::vector<Peak> peaks;
    double best = 0, period = 0;
    for (int l = shortest; l + 1 < lags; ++l) {
        const double a = sum[(size_t) l - 1], b = sum[(size_t) l], c = sum[(size_t) l + 1], bend = a - 2 * b + c;
        if (b < a || b < c || bend >= 0) continue;
        const double at = 0.5 * (a - c) / bend;
        peaks.push_back({ l + at, b - 0.25 * (a - c) * at });
        best = std::max(best, peaks.back().height);
    }
    if (best < 0.45) return 0;
    for (const auto& q : peaks) if (period == 0 && q.height > 0.92 * best) period = q.lag * down;      // of equally good ones the shortest is the true one

    period = refine(x, sampleRate, period, 0.012);
    double hz = sampleRate / period;
    // Growls can turn their partials so much that the figure is some cents out. Most were played on a tuned instrument: if the
    // cycles fit better when cut at the nearest note, that is what it was.
    const double tuned = noteToHz(std::round(69 + 12 * std::log2(hz / 440)));
    if (std::abs(tuned / hz - 1) > 1e-6 && unrest(x, sampleRate, sampleRate / tuned) < unrest(x, sampleRate, period)) hz = tuned;
    return hz >= lowest * 0.999 && hz <= highest * 1.001 ? hz : 0;
}

TableData sliceTable(const float* mono, int n, const SliceSettings& set) {
    if (mono == nullptr || n < 1 || ! (set.sampleRate >= 1000)) return {};
    const double rate = set.sampleRate;
    const int from = (int) std::clamp(set.from * rate, 0.0, (double) n);
    int to = set.to > 0 ? (int) std::clamp(set.to * rate, 0.0, (double) n) : n;
    const double hz = set.hz > 0 ? set.hz : findPitch(mono + from, std::max(0, to - from), rate);
    if (! (hz >= 5 && hz < 0.45 * rate)) return {};
    to = std::min(n, std::max(to, from + (int) std::ceil(rate / hz)));               // never less than one cycle
    if ((double) (to - from) * hz / rate < 0.999) return {};
    Stretch s { mono + from, std::vector<double>((size_t) (to - from)), (double) (to - from) * hz / rate };
    for (size_t i = 0; i < s.at.size(); ++i) s.at[i] = (double) i * hz / rate;
    return slice(s, set.frames, std::max(hz, hz * kTop / (0.49 * rate)));
}

TableData bounceTable(const Patch& source, const BounceSettings& set, int* octave) {
    if (octave != nullptr) *octave = 0;
    Patch p = source;
    auto value = [&](int i) { return p.values[(size_t) i]; };
    auto force = [](Patch& q, int i, float v) { q.values[(size_t) i] = v; for (auto& r : q.routes) if (r.dest == i) r = {}; };
    force(p, P::glo(P::GloVoiceMode), VmMono);
    force(p, P::arp(P::ArpOn), 0);                                            // its steps would change the pitch
    if (! set.withSub) force(p, P::sub(P::SubLevel), 0);                      // silent, but still there for oscillators that use it for FM
    const Sources used = sourcesOf(p, set.withSub);
    const double perBeat = 60 * kRate / std::clamp(set.bpm, 20.0, 999.0);
    const int from = (int) (std::clamp(set.skip, 0.0, 64.0) * perBeat), wanted = (int) (std::clamp(set.beats, 0.0, 64.0) * perBeat);
    const int total = from + std::max(wanted, (int) (4.2 * kRate / noteToHz((float) std::clamp(set.note, 12, 127))));
    const Take take = play(p, set, total, perBeat, used.lead);

    // The strongest oscillator leads. Its whole semitones against the note belong to the sound, the rest is movement and tuning.
    std::vector<double> sorted(take.own.begin() + from / kCtl, take.own.end());
    std::nth_element(sorted.begin(), sorted.begin() + (ptrdiff_t) (sorted.size() / 2), sorted.end());
    const double interval = std::round(sorted[sorted.size() / 2]);
    const bool tracks = used.lead < 0 || asBool(value(P::osc(used.lead, P::OscKeytrack)));
    auto hz = [&](size_t block) { return 440 * std::exp2(((tracks ? take.global[block] : 60 + interval) + take.own[block] - interval - 69) / 12); };

    // Whatever sounds or modulates below the note makes the cycle longer, but only if it can be heard: is there a difference of
    // more than -40 dB without it?
    std::array<int, kNumOsc + 1> need {};
    for (int i = 0; i < kNumOsc; ++i)
        if (used.osc[(size_t) i] && asBool(value(P::osc(i, P::OscKeytrack))))
            need[(size_t) i] = doublings(i == used.lead ? interval : 12 * value(P::osc(i, P::OscOctave)) + value(P::osc(i, P::OscSemi)) + value(P::osc(i, P::OscPitch)));
    if (used.sub) need[kNumOsc] = doublings(12 * value(P::sub(P::SubOctave)) + value(P::sub(P::SubSemi)));
    int down = 0;
    for (int k = *std::max_element(need.begin(), need.end()); k > 0 && down == 0; --k) {
        Patch without = p;
        for (int i = 0; i < kNumOsc; ++i) if (need[(size_t) i] >= k) force(without, P::osc(i, P::OscOn), 0);
        if (need[kNumOsc] >= k) force(without, P::sub(P::SubOn), 0);
        const Take rest = play(without, set, total, perBeat, -1);
        double all = 0, missing = 0;
        for (size_t i = (size_t) from; i < take.mono.size(); ++i) { const double a = take.mono[i], b = a - rest.mono[i]; all += a * a; missing += b * b; }
        if (missing > 1e-4 * all) down = k;
    }

    Stretch s { take.mono.data() + from, {}, 0 };
    const double cycle = 1 << down;                                           // in note periods
    double phase = 0, lowest = 1e9;
    for (int i = from; i < total && (i - from < wanted || phase < 1); ++i) {
        const auto b = (size_t) (i / kCtl);
        const double f = mix(hz(b > 0 ? b - 1 : 0), hz(b), (i % kCtl + 1.0) / kCtl) / cycle;      // oscillators glide from block to block
        s.at.push_back(phase);
        phase += f / kRate;
        lowest = std::min(lowest, f);
    }
    s.end = phase;
    if (octave != nullptr) *octave = -down;
    TableData table = slice(s, set.frames, lowest);
    table.name = source.name;
    return table;
}

} // namespace ichor
