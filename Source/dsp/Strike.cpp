#include "Strike.h"

namespace ichor {
namespace {

// What a key is like is the same at every blow: its strings are tuned and its soundboard grown once.
float ofKey(int key, int what) { return (float) (hash32((uint32_t) key * 131u + 7u, (uint32_t) what * 2654435761u + 11u) >> 8) * (2.f / 16777216.f) - 1.f; }          // -1..1

// How far the partials of a string lie above whole multiples: f(n) = n f sqrt(1 + B n^2). Falls through the wound strings, then doubles about every seven and a half keys.
float stiffness(float key) { return std::exp(-0.100f * key - 5.65f) + std::exp(0.092f * key - 13.70f); }

// The first seconds of the lowest partial, dB a second: 8 around 311 Hz, some 3 in the bass, 80 at the very top.
float stringLoss(float key) { return 3.f * std::exp2((key - 36.f) / 18.f) + std::exp2((key - 72.f) / 7.f); }

// What the wood makes of a partial: hardly any fundamental in the low bass, less and less above 3 kHz, and no two neighbours alike.
float soundboard(float hz) {
    const float low = hz / 85.f, l2 = low * low, x = std::log2(hz / 55.f);
    const float uneven = 1.6f * std::sin(x * 9.1f + 0.7f) + 1.3f * std::sin(x * 15.7f + 2.1f) + 1.0f * std::sin(x * 27.3f + 4.f);       // dB
    return l2 / (1 + l2) / std::sqrt(1 + (hz / 3200.f) * (hz / 3200.f)) * dbToGain(uneven);
}

struct Mode { float ratio, amount, fast; };
// A beam held at one end. Tine: 7.11 and 20.25, as measured on a Rhodes. Reed: a little solder at its tip lifts 6.27 and 17.55 to these.
constexpr Mode kTine[3] { { 1, 1, 1 }, { 7.11f, 1.1f, 12.f }, { 20.25f, 0.6f, 60.f } }, kReed[3] { { 1, 1, 1 }, { 6.7f, 0.28f, 11.f }, { 18.6f, 0.16f, 45.f } };
// Wood and key bed under the blow: Hz, dB, seconds to -60 dB
constexpr float kKnock[StrikeOsc::kKnocks][3] { { 88, 0, .24f }, { 131, 1, .21f }, { 187, 0, .18f }, { 262, -2, .15f }, { 371, -3, .12f }, { 545, -6, .09f }, { 830, -9, .06f }, { 1270, -13, .045f }, { 2150, -18, .03f }, { 3600, -24, .02f } };

constexpr float kNepers = 0.1151293f;                    // a decibel

float sum(const float* x) { return ((x[0] + x[4]) + (x[2] + x[6])) + ((x[1] + x[5]) + (x[3] + x[7])); }

} // namespace

void StrikeOsc::prepare(double sampleRate) { sr = sampleRate; fresh = true; used = 0; }

float StrikeOsc::loss(const float* p, float hz) const {
    const float decay = std::max(p[P::StrDecay], 0.01f), damp = std::exp2((p[P::StrDamp] - 0.5f) * 8.f);
    const float k = (float) key;
    if (type == SkTine) return 0.26f * std::exp2((k - 39.f) / 16.f) / decay;                 // Q from 950 at 78 Hz to about 1800 at 1245 Hz
    if (type == SkReed) return kPi * std::min(hz, 4000.f) / 1636.f / decay;                  // the same Q all over the keyboard
    const float base = stringLoss(k) * kNepers * (type == SkPluck ? 2.1f : 1.f);
    const float first = tunedHz > 0 ? tunedHz : hz, high = (type == SkPluck ? 2.2e-7f : 1.0e-7f) * (1 + std::exp2((k - 84.f) / 6.f));
    return (base + high * damp * std::max(0.f, hz * hz - first * first)) / decay;
}

void StrikeOsc::noteOn(const float* p, int newKey, float hz, uint32_t seed, bool stillRinging) {
    const int newType = std::clamp(asInt(p[P::StrType]), 0, 3), before = partials;
    stillRinging = stillRinging && newType == type; type = newType; key = newKey; grains = seed * 2654435761u + 5u; rng.seed(grains);
    down = true; age = 0;
    if (stillRinging) {                                                // from where they are now, which may be half way from the note before
        const float left = (float) turn / (float) turnLength; for (size_t i = 0; i < (size_t) kBank; ++i) wideWas[i] = lerp(wide[i], wideWas[i], left);
        reachWas = lerp(reach, reachWas, left); aimWas = lerp(aim, aimWas, left); turn = turnLength = std::max(1, (int) (0.008 * sr));
    } else turn = 0;
    drive.fill(0); wide.fill(0);
    if (! stillRinging) { gone.fill(false); fresh = true; answering = false; re.fill(0); im.fill(0); ansRe.fill(0); ansIm.fill(0); }
    const float k = (float) key, hard = std::clamp(p[P::StrHard], 0.f, 1.f), pos = std::clamp(p[P::StrPos], 0.01f, 0.5f), beat = p[P::StrBeat] * p[P::StrBeat] * 8.f;      // cents
    const int strings = std::clamp(asInt(p[P::StrStrings]), 1, 3);
    const bool beam = type == SkTine || type == SkReed;
    const float B = beam ? 0.f : stiffness(k) * (type == SkPluck ? 0.25f : 1.f) * 4.f * p[P::StrStretch] * p[P::StrStretch];

    // The hammer rests on the string for 4 ms in the bass and less than 1 ms at the top; soft felt longer, a hard one shorter. A finger lets go faster than that, and the rubber tip that hits a tine leaves it sooner.
    const float touch = (type == SkReed ? 0.75f / std::max(hz, 20.f) : 0.004f * std::exp2(-(k - 36.f) / 24.f) * (type == SkPluck ? 0.3f : (type == SkTine ? 0.42f : 1.f))) * std::exp2((0.5f - hard) * 3.6f);
    // Never longer than one and a half swings: past that it would only push the string aside and let it back. It comes near that gently, so that a harder blow is always a shorter one.
    const float longest = 1.5f / std::max(hz, 20.f);
    pushLen = std::max(4.f, std::max(0.0001f, touch / std::sqrt(1 + (touch / longest) * (touch / longest))) * (float) sr);
    pushA = lerp(2.f, 1.f, hard); pushB = lerp(3.f, 2.f, hard);
    // How much of the push reaches a partial at hz: a long one is over too late for the high ones.
    std::array<float, 32> shape {}; float all = 0;
    for (size_t i = 0; i < 32; ++i) { const float x = ((float) i + 0.5f) / 32.f; all += shape[i] = std::pow(x, pushA) * std::pow(1 - x, pushB); }
    pushGain = 32.f / (all * pushLen);
    const auto reaches = [&](float f) {
        const float swings = f * pushLen / (float) sr, w = kTwoPi * swings / 32.f; if (w > 2.f) return 0.3f / (swings * swings);
        float c = 0, s = 0; for (size_t i = 0; i < 32; ++i) { c += shape[i] * std::cos(w * (float) i); s += shape[i] * std::sin(w * (float) i); }
        return std::sqrt(c * c + s * s) / all;
    };

    partials = 0;
    const float top = (float) std::min(0.45 * sr, 17000.0), first = std::sqrt(1 + B);
    std::array<float, kPartials> r {}, a {}, fast {};
    if (beam) {
        const Mode* m = type == SkTine ? kTine : kReed; const float bell = type == SkTine ? (1 - 1.5f * pos) : 1.f;       // hit nearer to its middle, a tine rings less in its short waves
        for (; partials < 3; ++partials) { const auto z = (size_t) partials; r[z] = m[z].ratio; a[z] = m[z].amount / m[z].ratio * (z > 0 ? bell : 1.f); fast[z] = m[z].fast; }
    }
    else for (int n = 1; n <= kPartials; ++n) {
        const float ratioN = (float) n * std::sqrt(1 + B * (float) (n * n)) / first, f = ratioN * hz;
        if (f > top) break;
        // A blow gives every partial the same push, a pluck gives the high ones less. Nothing sounds that has a node where it is hit.
        const float s = std::sin((float) n * kPi * pos), node = std::sqrt(s * s + 0.0016f);
        r[(size_t) partials] = ratioN; fast[(size_t) partials] = 1;
        a[(size_t) partials++] = node * soundboard(f) * (type == SkPluck ? 1.f / (float) n : 1.f);
    }

    // The same strength in every register and at every hardness: HARD is a colour. What the pickup sees is the swing of the lowest partial, what a string gives is all of them.
    std::array<float, kPartials> strong {}; float power = 0, most = 0;
    for (size_t z = 0; z < (size_t) partials; ++z) { strong[z] = a[z] * reaches(r[z] * hz); if (z == 0 || ! beam) { power += strong[z] * strong[z]; most += a[z] * a[z]; } }
    power = std::max({ power, most * 0.001f, 1e-12f });                                 // a push that never reaches the note stays weak
    const float even = (beam ? 0.8f : 0.4f) / std::sqrt(power);
    while (partials > 8 && strong[(size_t) partials - 1] * strong[(size_t) partials - 1] < power * 2e-8f) --partials;       // 77 dB below the note: nobody hears it
    if (stillRinging) partials = std::max(partials, before);                           // what still rings from the blow before stays in its place

    // Three strings start together and lose their sound quickly; what they keep against each other rings on, quieter and four times as long.
    constexpr float kShare[3][3] { { 1, 0, .07f }, { .62f, .38f, .11f }, { .58f, .42f, .16f } };
    used = 0; const float fade = std::exp(-1.f / (0.003f * (float) sr));
    for (int n = 0; n < partials; ++n) for (int s = 0; s < 3; ++s) {
        const auto i = (size_t) used++, z = (size_t) n;
        float share = kShare[strings - 1][s], cents = beat * (s == 0 ? -0.5f : (s == 1 ? 0.5f : 0.2f)), slower = s == 2 ? 0.23f : 1.f;
        if (beam) { share = s == 0 ? 1.f : (s == 1 && n == 0 && strings > 1 ? 0.22f : 0.f); slower = s == 1 ? 0.8f : 1.f; }       // the tone bar swings along with the tine and gives back what it took
        else cents *= 1 + 0.35f * ofKey(key, 100 + n * 3 + s);
        wide[i] = beam ? 0.f : 0.75f * ofKey(key, 900 + n);
        // A partial of the note before that this key does not have goes on as it was and is gone in a few milliseconds.
        const bool leaves = stillRinging && (r[z] <= 0 || r[z] * hz > 0.47f * (float) sr);
        if (leaves && ! gone[i]) { rotC[i] *= fade; rotS[i] *= fade; if (s == 0) { ansC[z] *= fade; ansS[z] *= fade; } }
        gone[i] = leaves; if (leaves) continue;
        ratio[i] = r[z] * std::exp2(cents / 1200.f); drive[i] = a[z] * share * even; slow[i] = slower * fast[z];
    }
    for (auto i = (size_t) used; i < (size_t) kKnockAt; ++i) { ratio[i] = 0; slow[i] = 1; re[i] = im[i] = 0; }
    used = (used + kLanes - 1) / kLanes * kLanes;
    const float shift = std::exp2((k - 60.f) / 40.f) * (type == SkString ? 1.f : (type == SkPluck ? 1.7f : 2.2f));
    for (int j = 0; j < kKnocks; ++j) {
        const auto i = (size_t) (kKnockAt + j); const float f = kKnock[j][0] * shift * std::exp2(ofKey(key, 40 + j) * 0.12f);
        const float ring = std::exp(-6.9078f / (kKnock[j][2] * (float) sr)), w = std::min(kTwoPi * f / (float) sr, 2.8f);
        rotC[i] = ring * std::cos(w); rotS[i] = ring * std::sin(w); ratio[i] = -1; slow[i] = 0;
        drive[i] = dbToGain(kKnock[j][1] + 2.f * ofKey(key, 60 + j)); wide[i] = 0.5f * ofKey(key, 80 + j);
    }
    for (auto i = (size_t) (kKnockAt + kKnocks); i < (size_t) kBank; ++i) { ratio[i] = -1; rotC[i] = rotS[i] = 0; }
    float wood = 0, whole = 0;                                       // KNOCK 100 % is as strong as the note itself; a push too slow for the wood stays weak
    for (int j = 0; j < kKnocks; ++j) { const float d = drive[(size_t) (kKnockAt + j)], x = d * reaches(kKnock[j][0] * shift); wood += x * x; whole += d * d; }
    for (int j = 0; j < kKnocks; ++j) drive[(size_t) (kKnockAt + j)] *= 0.4f / std::sqrt(std::max(wood, whole * 0.01f));
    noiseGain = 1.f; grain = 0.05f * (float) std::sqrt(48000.0 / sr); noiseFall = std::exp(-1.f / (float) (std::max(0.0015, 0.6 * (double) pushLen / sr) * sr));

    const float bite = std::clamp(p[P::StrBite], 0.f, 1.f);
    reach = 4.f * bite * bite; aim = p[P::StrAim] * (type == SkTine ? 0.9f : 1.f);
    tunedHz = 0; struckHz = std::max(hz, 1.f); tune(p, hz, false);
}

void StrikeOsc::tune(const float* p, float hz, bool damped) {
    const float decay = p[P::StrDecay], damp = p[P::StrDamp], release = p[P::StrRelease];
    if (hz == tunedHz && decay == tunedDecay && damp == tunedDamp && release == tunedRelease && damped == tunedDown) return;
    tunedHz = hz; tunedDecay = decay; tunedDamp = damp; tunedRelease = release; tunedDown = damped;
    // The damper: felt that takes the high partials first and the low ones slowly, half a second in the bass. The top strings of a piano have none.
    float felt = 0;
    if (damped) {
        const float k = (float) key, sec = 0.10f + 0.42f * std::exp2(-(k - 36.f) / 14.f);
        felt = 6.9078f / std::max(0.01f, sec * std::max(release, 0.01f)) * (type == SkString ? std::clamp((91.f - k) / 3.f, 0.f, 1.f) : 1.f);
    }
    const float w = kTwoPi / (float) sr;
    for (int i = 0; i < used; ++i) {
        const auto z = (size_t) i; if (gone[z]) continue;
        const float f = ratio[z] * hz;
        if (f <= 0 || f > 0.47f * (float) sr) { rotC[z] = rotS[z] = 0; continue; }
        const float r = std::exp(-(loss(p, f) * slow[z] + felt * (0.7f + 0.3f * std::sqrt(f / hz))) / (float) sr);
        rotC[z] = r * std::cos(w * f); rotS[z] = r * std::sin(w * f);
    }
    if (type == SkString || type == SkPluck) for (int n = 0; n < partials; ++n) {
        const auto z = (size_t) n; if (gone[3 * z]) continue;
        const float f = ratio[3 * z] * std::exp2(ofKey(key, 500 + n) * 1.2f / 1200.f) * hz;
        if (f > 0.47f * (float) sr) { ansC[z] = ansS[z] = 0; continue; }
        const float r = std::exp(-(loss(p, f) * 0.5f + felt) / (float) sr);
        ansC[z] = r * std::cos(w * f); ansS[z] = r * std::sin(w * f);
    }
}

// Eight resonators side by side, sample after sample. Sums stay in their lanes until the end, so that the order of adding is the same everywhere. Adds to mid, side and speed.
// A pickup needs to know where the tine is and how fast it moves. Of a string only the speed is heard: that the hammer holds it aside for a moment makes no sound.
template <bool Turning> void StrikeOsc::ring(int from, int to, const float* push, float* mid, float* side, float* speed, const float* before, int n) {
    alignas(64) float m[kCtl][kLanes] {}, s[kCtl][kLanes] {};
    for (int g = from; g < to; g += kLanes) {
        float *a = re.data() + g, *b = im.data() + g; const float *c = rotC.data() + g, *d = rotS.data() + g, *e = drive.data() + g, *w = (speed != nullptr ? ratio : wide).data() + g, *v = (speed != nullptr ? ratio : wideWas).data() + g;
        for (int i = 0; i < n; ++i) {
            alignas(64) float x[kLanes], y[kLanes];
            for (int l = 0; l < kLanes; ++l) { const float r = a[l] + e[l] * push[i]; x[l] = r * c[l] - b[l] * d[l]; y[l] = r * d[l] + b[l] * c[l]; }
            const float* z = speed != nullptr ? y : x;
            for (int l = 0; l < kLanes; ++l) { a[l] = x[l]; b[l] = y[l]; m[i][l] += z[l]; if constexpr (Turning) s[i][l] += (w[l] + (v[l] - w[l]) * before[i]) * x[l]; else s[i][l] += w[l] * x[l]; }
        }
    }
    float* other = speed != nullptr ? speed : side;
    for (int i = 0; i < n; ++i) { mid[i] += sum(m[i]); other[i] += sum(s[i]); }
}

// Strings that nobody has struck: every partial of the note finds one that shares it, a hair out of tune, and pushes it a little at every swing.
template <bool Turning> void StrikeOsc::answer(float push, float* mid, float* side, const float* before, int n) {
    alignas(64) float m[kCtl][kLanes] {}, s[kCtl][kLanes] {}; float left = 0;
    for (int k = 0; k < partials; k += kLanes) {
        alignas(64) float px[kLanes] {}, py[kLanes] {}, qc[kLanes] {}, qs[kLanes] {}, w[kLanes] {}, v[kLanes] {};
        for (int l = 0; l < kLanes && k + l < partials; ++l) { const auto own = (size_t) (3 * (k + l)); px[l] = re[own] * push; py[l] = im[own] * push; qc[l] = rotC[own]; qs[l] = rotS[own]; w[l] = -wide[own]; v[l] = -wideWas[own]; }
        float *a = ansRe.data() + k, *b = ansIm.data() + k; const float *c = ansC.data() + k, *d = ansS.data() + k;
        for (int i = 0; i < n; ++i) for (int l = 0; l < kLanes; ++l) {
            const float ar = a[l] + px[l], br = b[l] + py[l]; a[l] = ar * c[l] - br * d[l]; b[l] = ar * d[l] + br * c[l];
            const float t = px[l] * qc[l] - py[l] * qs[l]; py[l] = px[l] * qs[l] + py[l] * qc[l]; px[l] = t;
            m[i][l] += a[l]; if constexpr (Turning) s[i][l] += (w[l] + (v[l] - w[l]) * before[i]) * a[l]; else s[i][l] += w[l] * a[l];
        }
        for (int l = 0; l < kLanes; ++l) left = std::max(left, std::abs(a[l]) + std::abs(b[l]));
    }
    for (int i = 0; i < n; ++i) { mid[i] += sum(m[i]); side[i] += sum(s[i]); }
    if (push <= 0 && left < 1e-6f) answering = false;
}

// What it gives is how fast the tine moves times how steep the field is where it moves.
float StrikeOsc::pickup(float x, float speed, float steep, float centre) const {
    const float u = centre + steep * x;
    if (type == SkTine) { const float q = 1 + u * u; return u / (q * q * std::sqrt(q)) * (1.f / 0.286f) * speed; }
    const float c = std::cosh(std::min(std::abs(u), 20.f)); return speed / (c * c) * (1.f + 0.35f * steep);
}

int StrikeOsc::lines(float seconds, std::array<Line, 64>& out) const {
    const auto at = [&](int i) {                                        // one resonator, so many seconds from now
        const auto z = (size_t) i; const float r = std::sqrt(rotC[z] * rotC[z] + rotS[z] * rotS[z]);
        return r > 0 ? std::sqrt(re[z] * re[z] + im[z] * im[z]) * std::exp(std::log(r) * (float) sr * seconds) : 0.f;
    };
    if (type == SkString || type == SkPluck) { for (int n = 0; n < partials; ++n) out[(size_t) n] = { ratio[(size_t) (3 * n)], at(3 * n) + at(3 * n + 1) + at(3 * n + 2) }; return partials; }
    constexpr int kHarmonics = 8, kPoints = 64; const float swing = at(0) + at(1); std::array<float, kPoints> wave;
    for (int i = 0; i < kPoints; ++i) { const float x = kTwoPi * (float) i / (float) kPoints; wave[(size_t) i] = pickup(swing * std::sin(x), swing * std::cos(x), reach, aim); }
    for (int h = 1; h <= kHarmonics; ++h) { float c = 0, s = 0; for (int i = 0; i < kPoints; ++i) { const float x = kTwoPi * (float) (i * h % kPoints) / (float) kPoints; c += wave[(size_t) i] * std::cos(x); s += wave[(size_t) i] * std::sin(x); } out[(size_t) (h - 1)] = { (float) h, std::sqrt(c * c + s * s) * 2.f / (float) kPoints }; }
    for (int n = 1; n < partials; ++n) out[(size_t) (kHarmonics + n - 1)] = { ratio[(size_t) (3 * n)], std::abs(pickup(0, ratio[(size_t) (3 * n)] * at(3 * n), reach, aim)) };
    return kHarmonics + partials - 1;
}

void StrikeOsc::render(const float* p, float hz, bool damped, bool pedal, float* outL, float* outR, int n) {
    alignas(64) float push[kCtl] {}, knock[kCtl] {}, mid[kCtl] {}, side[kCtl] {}, speed[kCtl] {};
    tune(p, hz, damped);

    const float noise = p[P::StrKnock] * p[P::StrKnock];
    const float gain = pushGain * std::min(1.f, hz / struckHz);         // the pitch falls while the hammer still pushes: the slower swing gets no more out of it
    for (int i = 0; i < n && age + i < (int) pushLen; ++i) { const float x = ((float) (age + i) + 0.5f) / pushLen; push[i] = gain * std::pow(x, pushA) * std::pow(1 - x, pushB); }
    if (damped && down) { noiseGain = std::max(noiseGain, 0.4f); rng.seed(grains ^ 0x5bd1e995u); }         // the damper falls back
    down = ! damped;
    if (noiseGain > 1e-5f) for (int i = 0; i < n; ++i) { knock[i] = noise * (push[i] + noiseGain * grain * rng.bi()); noiseGain *= noiseFall; }
    age = std::min(age + n, 1 << 24);

    const bool beam = type == SkTine || type == SkReed;
    // Before ring() moves them on: where the strings stand is where the answer starts from.
    const float halo = pedal && ! beam ? p[P::StrHalo] * p[P::StrHalo] / (float) sr : 0.f;
    if (halo > 0) answering = true;
    alignas(64) float before[kCtl] {}; const bool turning = turn > 0;       // how much of the note before is left in where things stand
    if (turning) { for (int i = 0; i < n; ++i) before[i] = (float) std::max(0, turn - i) / (float) turnLength; turn = std::max(0, turn - n); }
    float* const sp = beam ? speed : nullptr;
    if (answering) { if (turning) answer<true>(halo, mid, side, before, n); else answer<false>(halo, mid, side, before, n); }
    if (turning) ring<true>(0, used, push, mid, side, sp, before, n); else ring<false>(0, used, push, mid, side, sp, before, n);
    const auto bent = [](float x, float steep) { const float u = steep * x; return (u + 0.25f * u * u) / (1 + std::abs(u)) / steep * (1 + 0.5f * steep); };
    if (beam && turning) for (int i = 0; i < n; ++i) mid[i] = pickup(mid[i], speed[i], lerp(reach, reachWas, before[i]), lerp(aim, aimWas, before[i]));
    else if (beam) for (int i = 0; i < n; ++i) mid[i] = pickup(mid[i], speed[i], reach, aim);
    else if (turning) { for (int i = 0; i < n; ++i) if (const float steep = lerp(reach, reachWas, before[i]); steep > 1e-4f) mid[i] = bent(mid[i], steep); }
    else if (reach > 0) for (int i = 0; i < n; ++i) mid[i] = bent(mid[i], reach);
    if (turning) ring<true>(kKnockAt, kBank, knock, mid, side, nullptr, before, n); else ring<false>(kKnockAt, kBank, knock, mid, side, nullptr, before, n);      // wood is heard past the pickup

    const float pan = p[P::StrPan], angle = (pan + 1) * kPi * 0.25f, w = p[P::StrWidth];
    const float toLevel = p[P::StrLevel], toL = std::cos(angle) * 1.41421356f, toR = std::sin(angle) * 1.41421356f;
    if (fresh) { level = toLevel; panL = toL; panR = toR; fresh = false; }
    const float dl = (toLevel - level) / (float) n, dL = (toL - panL) / (float) n, dR = (toR - panR) / (float) n;
    // A reed close to its pickup makes peaks faster than the limiter of the synth can catch. Only the highest of them are bent, and none leaves here above 1.75.
    const auto held = [this](float x) { const float a = std::abs(x); return type != SkReed || a <= 1.55f ? x : std::copysign(1.55f + 0.2f * std::tanh((a - 1.55f) / 0.2f), x); };
    for (int i = 0; i < n; ++i) {
        level += dl; panL += dL; panR += dR;
        outL[i] = held((mid[i] + w * side[i]) * level * panL); outR[i] = held((mid[i] - w * side[i]) * level * panR);
    }
    level = toLevel; panL = toL; panR = toR;
}

} // namespace ichor
