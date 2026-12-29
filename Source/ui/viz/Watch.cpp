#include "Watch.h"
#include <Accelerate/Accelerate.h>

namespace ui::viz {

namespace {
int decimation(double sr) { return juce::jmax(1, juce::roundToInt(sr / 48000.0)); }
}

// Three window lengths: long for the bass, where notes are close together in Hz, short for the treble, where time matters.
struct Watch::Fft {
    static constexpr int kSizes = 3, kOrder[kSizes] { 13, 12, 10 };
    struct Size { int n; std::vector<float> window, re, im, power; float scale; };
    Size sizes[kSizes];
    FFTSetup setup;
    std::vector<float> l, r;
    Fft() : setup(vDSP_create_fftsetup(13, kFFTRadix2)) {
        for (int s = 0; s < kSizes; ++s) {
            auto& z = sizes[s]; z.n = 1 << kOrder[s];
            z.window.resize((size_t) z.n); z.re.resize((size_t) z.n); z.im.resize((size_t) z.n); z.power.resize((size_t) z.n / 2);
            const int rise = z.n * 4 / 5;              // leans towards now, so that long windows do not lag behind short ones
            float sum = 0;
            for (int i = 0; i < z.n; ++i) {
                const float x = i < rise ? ((float) i + 0.5f) / (float) rise : ((float) (z.n - i) - 0.5f) / (float) (z.n - rise);
                const float w = std::sin(x * juce::MathConstants<float>::halfPi);
                z.window[(size_t) i] = w * w; sum += w * w;
            }
            z.scale = 2.f / (sum * sum);               // |X|^2 -> squared amplitude: (2 / sum)^2, and / 2 for the mean of left and right
        }
    }
    ~Fft() { vDSP_destroy_fftsetup(setup); }
    // Reads the audio that ends at `end`, brought to about 48 kHz.
    bool load(const Probe& p, int tap, uint64_t end, int n, int by) {
        l.resize((size_t) (n * by)); r.resize((size_t) (n * by));
        const bool ok = p.read(tap, end, n * by, l.data(), r.data());
        if (by > 1) for (int i = 0; i < n; ++i) {
            float a = 0, b = 0; for (int k = 0; k < by; ++k) { a += l[(size_t) (i * by + k)]; b += r[(size_t) (i * by + k)]; }
            l[(size_t) i] = a / (float) by; r[(size_t) i] = b / (float) by;
        }
        l.resize((size_t) n); r.resize((size_t) n);
        return ok;
    }
    // Left and right go through one complex transform and come out as their mean power.
    void run(int s) {
        auto& z = sizes[s];
        const size_t skip = l.size() - (size_t) z.n;
        vDSP_vmul(l.data() + skip, 1, z.window.data(), 1, z.re.data(), 1, (vDSP_Length) z.n);
        vDSP_vmul(r.data() + skip, 1, z.window.data(), 1, z.im.data(), 1, (vDSP_Length) z.n);
        DSPSplitComplex c { z.re.data(), z.im.data() };
        vDSP_fft_zip(setup, &c, 1, (vDSP_Length) kOrder[s], FFT_FORWARD);
        const int half = z.n / 2;
        z.power[0] = 0;
        for (int k = 1; k < half; ++k) {
            const auto a = (size_t) k, b = (size_t) (z.n - k);
            z.power[a] = z.scale * 0.5f * (z.re[a] * z.re[a] + z.im[a] * z.im[a] + z.re[b] * z.re[b] + z.im[b] * z.im[b]) ;
        }
    }
    float band(int s, float hz, float rate) const {
        const auto& z = sizes[s];
        const float perBin = rate / (float) z.n, at = hz / perBin, span = 1.0293022f;      // half a semitone
        const int top = z.n / 2 - 1, lo = (int) std::ceil(at / span), hi = juce::jmin(top, (int) std::floor(at * span));
        if (hi - lo >= 1) { float m = 0; for (int i = lo; i <= hi; ++i) m = juce::jmax(m, z.power[(size_t) i]); return m; }
        // fewer than two bins per band: between the neighbours, as amplitudes
        auto amp = [&](int i) { return std::sqrt(z.power[(size_t) juce::jlimit(1, top, i)]); };
        const int i = (int) at; const float x = at - (float) i, a = amp(i - 1), b = amp(i), d = amp(i + 1), e = amp(i + 2);
        const float v = juce::jmax(0.f, b + 0.5f * x * (d - a + x * (2 * a - 5 * b + 4 * d - e + x * (3 * (b - d) + e - a))));
        return v * v;
    }
    void bands(const Probe& p, int tap, uint64_t end, Bands& out) {
        const int by = decimation(p.sampleRate());
        const float rate = (float) p.sampleRate() / (float) by;
        out.fill(kSilence);
        load(p, tap, end, sizes[0].n, by);
        float peak = 0; vDSP_maxmgv(l.data(), 1, &peak, l.size()); float other = 0; vDSP_maxmgv(r.data(), 1, &other, r.size());
        if (juce::jmax(peak, other) < 1e-6f) return;
        for (int s = 0; s < kSizes; ++s) run(s);
        for (int i = 0; i < kBands; ++i) {
            const float hz = bandHz((float) i);
            if (hz > rate * 0.48f) break;
            // long below 150 Hz, medium to 800 Hz, short above, each handing over within half an octave
            const float x = std::log2(hz / 150.f) * 2.f + 0.5f, y = std::log2(hz / 800.f) * 2.f + 0.5f;
            float power;
            if (y > 0) { const float m = juce::jmin(1.f, y); power = m * band(2, hz, rate) + (m < 1 ? (1 - m) * band(1, hz, rate) : 0.f); }
            else { const float m = juce::jlimit(0.f, 1.f, x); power = (m > 0 ? m * band(1, hz, rate) : 0.f) + (m < 1 ? (1 - m) * band(0, hz, rate) : 0.f); }
            out[(size_t) i] = juce::jmax(kSilence, 10.f * std::log10(power + 1e-12f));
        }
    }
};

Watch::Watch(Ctx& c) : ctx(c), fft(std::make_unique<Fft>()) { for (auto& e : cache) e.bands.fill(kSilence); }
Watch::~Watch() { setActive(false); }

void Watch::setActive(bool on) {
    if (on == active) return;
    active = on;
    if (! on) { ctx.proc.synth().unwatch(); return; }
    ctx.proc.synth().watch();
    const auto* p = ctx.proc.synth().probe();
    nextFrame = p->frames.count(); nextEvent = p->events.count(); clock = p->clock();
    store.clear(); last = {}; alive = false; ++tick;
}

double Watch::sampleRate() const { const auto* p = ctx.proc.synth().probe(); return p != nullptr ? p->sampleRate() : 44100.0; }

void Watch::update() {
    newFrames.clear(); newEvents.clear();
    const auto* p = ctx.proc.synth().probe();
    if (! active || p == nullptr) return;
    ++tick;
    const uint64_t to = p->clock();
    alive = to != clock;
    step = alive ? (double) (to - clock) / p->sampleRate() : 1.0 / 30;
    clock = to; clockNow = seconds(to);

    const uint64_t frames = p->frames.count(), events = p->events.count();
    nextFrame = juce::jmax(nextFrame, frames > (uint64_t) p->frames.size() - 64 ? frames - ((uint64_t) p->frames.size() - 64) : 0);
    nextEvent = juce::jmax(nextEvent, events > (uint64_t) p->events.size() - 8 ? events - ((uint64_t) p->events.size() - 8) : 0);
    newFrames.resize((size_t) (frames - nextFrame));
    size_t n = 0;
    for (; nextFrame < frames; ++nextFrame) if (p->frames.read(nextFrame, newFrames[n]) && newFrames[n].end <= to) ++n;
    newFrames.resize(n);
    Probe::Event e;
    for (; nextEvent < events; ++nextEvent) if (p->events.read(nextEvent, e)) newEvents.push_back(e);
    if (store.size() + n > 2 * kKeep) store.erase(store.begin(), store.end() - (std::ptrdiff_t) juce::jmin(store.size(), kKeep));
    store.insert(store.end(), newFrames.begin(), newFrames.end());
    if (n > 0) last = newFrames.back();
}

const Bands& Watch::bands(int tap) {
    auto& c = cache[(size_t) tap];
    if (c.bandsAt != tick) { c.bandsAt = tick; if (const auto* p = ctx.proc.synth().probe()) fft->bands(*p, tap, clock, c.bands); }
    return c.bands;
}
void Watch::bandsAt(int tap, double time, Bands& out) {
    if (const auto* p = ctx.proc.synth().probe()) fft->bands(*p, tap, (uint64_t) juce::jmax(0.0, time * p->sampleRate() + 0.5), out); else out.fill(kSilence);
}
float Watch::level(int tap) {
    auto& c = cache[(size_t) tap];
    if (c.levelAt == tick) return c.level;
    c.levelAt = tick; c.level = kSilence;
    if (const auto* p = ctx.proc.synth().probe()) {
        const int n = juce::roundToInt(p->sampleRate() * 0.03);
        fft->l.resize((size_t) n); fft->r.resize((size_t) n);
        p->read(tap, clock, n, fft->l.data(), fft->r.data());
        float a = 0, b = 0; vDSP_measqv(fft->l.data(), 1, &a, (vDSP_Length) n); vDSP_measqv(fft->r.data(), 1, &b, (vDSP_Length) n);
        c.level = juce::jmax(kSilence, 10.f * std::log10((a + b) * 0.5f + 1e-12f));
    }
    return c.level;
}
const std::vector<float>& Watch::partials(int tap, float& hzPerBin) {
    auto& c = cache[(size_t) tap];
    const auto* p = ctx.proc.synth().probe();
    const int by = decimation(sampleRate());
    hzPerBin = (float) (sampleRate() / by / 8192.0);
    if (c.partialsAt != tick && p != nullptr) {
        c.partialsAt = tick;
        fft->load(*p, tap, clock, 8192, by); fft->run(0);
        c.partials.resize(4096);
        for (size_t i = 0; i < c.partials.size(); ++i) c.partials[i] = std::sqrt(fft->sizes[0].power[i]);
    }
    if (c.partials.empty()) c.partials.assign(4096, 0.f);
    return c.partials;
}
bool Watch::audio(int tap, double end, int n, float* L, float* R) const {
    const auto* p = ctx.proc.synth().probe();
    if (p == nullptr) { std::fill(L, L + n, 0.f); std::fill(R, R + n, 0.f); return false; }
    return p->read(tap, (uint64_t) juce::jmax(0.0, end * p->sampleRate() + 0.5), n, L, R);
}

} // namespace ui::viz
