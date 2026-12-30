#include "Modulators.h"

namespace ichor {
namespace {

using namespace P;

constexpr double kMinRampSec = 0.0003;
constexpr double kSustainGlideSec = 0.002;
constexpr double kMaxBend = 8.0;             // same scale as the breakpoint curves in shapeEval

// These map NaN to the lower bound.
double unit(float v) { return v > 0.f ? (v < 1.f ? (double) v : 1.0) : 0.0; }
double seconds(float v) { return v > 0.f ? (v < 3600.f ? (double) v : 3600.0) : 0.0; }
double bendOf(float c) { return c > -1.f ? (c < 1.f ? (double) c * kMaxBend : kMaxBend) : -kMaxBend; }
double wrap(double x) { x -= std::floor(x); return x < 1.0 ? x : 0.0; }

// Almost every argument here is tiny (bend per sample), where the series is exact to 1e-15 and far cheaper.
double expMinus1(double x) {
    if (std::abs(x) > 0.1) return std::expm1(x);
    return x * (1.0 + x * (1.0 / 2 + x * (1.0 / 6 + x * (1.0 / 24 + x * (1.0 / 120 + x * (1.0 / 720 + x * (1.0 / 5040 + x / 40320)))))));
}

// The rest of a stage, seen from its current progress. With b = shapeEval's bend curve,
//   (b(t + d) - b(t)) / (1 - b(t)) == expm1(k d) / expm1(k (1 - t))
// so the current level and progress are all the state needed: changing the target, the curve or the time
// mid-stage re-aims the path from where it is, and with constant parameters the plain curve comes out.
struct Path {
    double k = 0, step = 0, scale = 1;       // bend per unit progress, progress per sample, 1 / raw(rest)
    bool straight = true;

    void set(double bend, double rest) {
        k = bend;
        straight = std::abs(k) < 1e-5;
        scale = 1.0 / (straight ? rest : expMinus1(k * rest));
    }
    double raw(double samples) const { return straight ? step * samples : expMinus1(k * step * samples); }
    double done(double samples) const { return raw(samples) * scale; }     // 0 = at the current level, 1 = at the target
};

// out[i] = from + span * path.done(first + i), clamped to 0..1
void fillPath(float* out, int n, double from, double span, const Path& path, double first) {
    constexpr int W = 8;
    const double a1 = path.raw(1.0), q1 = path.straight ? 1.0 : 1.0 + a1;
    const double a2 = a1 * q1 + a1, q2 = q1 * q1, a4 = a2 * q2 + a2, q4 = q2 * q2;
    const float a8 = (float) (a4 * q4 + a4), q8 = (float) (q4 * q4);
    double e[W];
    e[0] = first == 1.0 ? a1 : path.raw(first);
    e[1] = e[0] * q1 + a1;
    for (int j = 0; j < 2; ++j) e[2 + j] = e[j] * q2 + a2;
    for (int j = 0; j < 4; ++j) e[4 + j] = e[j] * q4 + a4;

    float x[W];
    for (int j = 0; j < W; ++j) x[j] = (float) e[j];
    const float base = (float) from, gain = (float) (span * path.scale);
    int i = 0;
    for (; i + W <= n; i += W) {
        for (int j = 0; j < W; ++j) {
            const float v = base + gain * x[j];
            out[i + j] = std::min(1.f, std::max(0.f, v));
            x[j] = x[j] * q8 + a8;
        }
    }
    for (int j = 0; i < n; ++i, ++j) out[i] = std::min(1.f, std::max(0.f, base + gain * x[j]));
}

double cyclesPerSample(const float* p, const Transport& t, double sr) {
    if (! asBool(p[LfoSync])) return std::clamp(p[LfoRate] > 0.f ? (double) p[LfoRate] : 0.0, 0.0, 1000.0) / sr;
    const double bpm = t.bpm >= 1.0 ? std::min(t.bpm, 2000.0) : 1.0;
    // Every division is a whole number of 48ths of a beat; the float table alone would drift on triplets.
    const double beats = std::round((double) divisionBeats(asInt(p[LfoDiv])) * 48.0) / 48.0;
    return bpm / 60.0 / beats / sr;
}

} // namespace

// ---------------------------------------------------------------- Envelope

void Envelope::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    minRamp = kMinRampSec * sr;
    invMinRamp = 1.0 / minRamp;
    susLog = -1.0 / (kSustainGlideSec * sr);
    kill();
}

void Envelope::noteOn(bool fromZero) {
    if (fromZero) { lv = 0; level = 0; }
    go(Delay);
}

void Envelope::noteOff() {
    if (st != Idle && st != Release) go(Release);
}

void Envelope::kill() {
    lv = 0; level = 0;
    go(Idle);
}

float Envelope::stageProgress() const {
    return st == Idle ? 0.f : (st == Sustain ? 1.f : (float) std::min(prog, 1.0));
}

float Envelope::process(const float* p, float* out, int n) {
    if (n <= 0) return level;

    // Sustain only matters from Decay on; before that it can be taken over without a glide.
    const double susGoal = unit(p[EnvSustain]);
    double susOff = 0;                                   // sus - susGoal at the start of the call
    if (st == Decay || st == Sustain) susOff = sus - susGoal;
    if (std::abs(susOff) < 1e-6) { susOff = 0; sus = susGoal; }

    double now = 0;                                      // position inside this call, in samples
    int done = 0;                                        // out[i] is the value at time i + 1
    while (done < n || now < (double) n) {
        if (st == Idle) {
            if (out) std::fill(out + done, out + n, 0.f);
            break;
        }
        if (st == Sustain) {
            if (susOff == 0) {
                lv = sus = susGoal;
                if (out) std::fill(out + done, out + n, (float) lv);
            } else {
                if (out) {
                    const double a = std::exp(susLog);
                    double d = susOff * std::exp(susLog * (double) (done + 1));
                    for (int i = done; i < n; ++i) { out[i] = (float) (susGoal + d); d *= a; }
                }
                lv = sus = susGoal + susOff * std::exp(susLog * n);
            }
            break;
        }
        if (st == Delay || st == Hold) {
            const double len = seconds(p[st == Delay ? EnvDelay : EnvHold]) * sr;
            const double end = now + (1.0 - prog) * len;
            const int last = end >= (double) n ? n : (int) end;
            if (out) std::fill(out + done, out + last, (float) lv);
            done = last;
            if (end > (double) n) { prog += ((double) n - now) / len; break; }
            now = end;
            if (st == Delay) go(Attack);
            else { go(Decay); sus = susGoal; }
            continue;
        }

        if (st == Release && lv <= 0) { kill(); continue; }
        const double dec = seconds(p[EnvDecay]);
        if (st == Decay && prog == 0 && dec <= 0 && std::abs(lv - sus) < 1e-6) { go(Sustain); continue; }

        const double target = st == Attack ? 1.0 : (st == Decay ? sus : 0.0);
        const double secs = st == Attack ? seconds(p[EnvAttack]) : (st == Decay ? dec : seconds(p[EnvRelease]));
        const double len = std::max(secs * sr, minRamp);
        // The steepest point of a full-scale bent ramp moves up to (1 + |k|) / len per sample. Straightening the
        // curve of very short stages keeps that below the minimum ramp's slope without changing their length.
        const double kMax = std::clamp(len * invMinRamp - 1.0, 0.0, kMaxBend);   // rounding can put it just below 0
        const double bend = std::clamp(bendOf(p[st == Attack ? EnvACurve : (st == Decay ? EnvDCurve : EnvRCurve)]), -kMax, kMax);

        const double rest = 1.0 - prog, span = target - lv;
        double left = rest * len;                        // samples until the stage completes
        Path path;
        if (rest > 1e-12) {
            path.set(bend, rest);
            path.step = 1.0 / len;
            // Same slope limit when a time is modulated down while most of the travel is still ahead. The first
            // test is a cheap upper bound that settles nearly every call.
            const double kr = std::abs(bend * rest), reach = std::abs(span) * minRamp;
            if (left < reach * (1.0 + kr)) {
                const double need = path.straight ? reach : reach * kr * (bend > 0 ? 1.0 + path.scale : -path.scale);
                if (left < need * 0.999) { left = need; path.step = rest / left; }
            }
        }
        const double end = now + left;
        const int last = end >= (double) n ? n : (int) end;
        const bool finishes = end <= (double) n;

        if (st == Decay && susOff != 0) {
            // A moving sustain level pulls the path along by b(progress): nothing at the peak, fully at the end.
            const double w0 = path.straight ? rest : std::expm1(-bend * rest) / std::expm1(-bend);
            const auto at = [&](double rho, double off) { return target + rho * (lv - target) + (1.0 - rho * w0) * (off - susOff); };
            if (out && last > done) {
                const double a = std::exp(susLog), add = path.raw(1.0), mul = path.straight ? 1.0 : 1.0 + add;
                double off = susOff, e = 0;
                for (int i = done; i < last; ++i) {
                    off *= a; e = e * mul + add;
                    out[i] = (float) std::clamp(at(1.0 - e * path.scale, off), 0.0, 1.0);
                }
            }
            if (! finishes) {
                const double off = susOff * std::exp(susLog * n);
                lv = std::clamp(at(1.0 - path.done((double) n), off), 0.0, 1.0);
                sus = susGoal + off;
            }
        } else {
            if (out && last > done) fillPath(out + done, last - done, lv, span, path, (double) (done + 1) - now);
            if (! finishes) lv = std::clamp(lv + span * path.done((double) n - now), 0.0, 1.0);
        }
        done = last;
        if (! finishes) { prog += path.step * ((double) n - now); break; }
        now = end;
        switch (st) {
            case Attack: lv = 1.0; go(Hold); break;
            case Decay:  lv = sus = susGoal + susOff * std::exp(susLog * now); go(Sustain); break;
            default:     kill(); break;
        }
    }
    level = (float) lv;
    if (out) out[n - 1] = level;
    return level;
}

// ---------------------------------------------------------------- Lfo

void Lfo::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    ph = 0; run = delayPos = risePos = 0; nextFree = -1;
    y = 0; gap = 0; coefGap = -1; fresh = true;
}

void Lfo::noteOn(const float* p) {
    run = delayPos = risePos = 0;
    fresh = true;
    if (asInt(p[LfoModeP]) != LfoFree) ph = (float) unit(p[LfoPhase]);
}

// The result is the value at the start of the n samples, so the first call after noteOn reads exactly PHASE
// and a synced Free LFO reads exactly the song position it was given.
float Lfo::process(const float* p, const LfoTable& shape, const Transport& t, float freePhase, int n) {
    const int mode = asInt(p[LfoModeP]);
    const double offset = unit(p[LfoPhase]), delay = seconds(p[LfoDelay]) * sr, rise = seconds(p[LfoRise]) * sr;
    const double inc = cyclesPerSample(p, t, sr);
    const double freeNow = std::isfinite(freePhase) ? (double) freePhase : 0.0;

    if (delay <= 0) delayPos = 1;
    if (delayPos >= 1 && rise <= 0) risePos = 1;

    ph = (float) (mode == LfoOneShot ? std::min(1.0, run + offset) : wrap((mode == LfoFree ? freeNow : run) + offset));
    const float fadeNow = delayPos < 1 ? 0.f : (float) risePos;
    const float x = shape.at(ph) * fadeNow;

    // A new voice must not slew from whatever its previous note left behind. A mono voice retriggered under a
    // Free LFO has nothing to restart though; there the free phase simply carries on where it was expected.
    if (fresh) {
        const double d = std::abs(wrap(freeNow - nextFree + 0.5) - 0.5);
        if (! (mode == LfoFree && risePos >= 1 && nextFree >= 0 && d < 1e-3)) { y = x; fade = fadeNow; }
        fresh = false;
    }
    const float smooth = (float) unit(p[LfoSmooth]);
    if (smooth <= 0) { y = x; fade = fadeNow; }
    else {
        if (smooth != coefSmooth || gap != coefGap) {
            const double tau = 0.001 * (std::exp(6.2146081 * (double) smooth) - 1.0);        // 0..500 ms
            coef = (float) std::exp(-(double) gap / std::max(tau * sr, 1e-3));
            coefSmooth = smooth; coefGap = gap;
        }
        y = x + (y - x) * coef;
        fade = fadeNow + (fade - fadeNow) * coef;
        if (std::abs(y - x) < 1e-7f) y = x;
    }

    // Advance: DELAY first, then the shape and RISE run on whatever is left of the call.
    double left = n;
    if (delayPos < 1) {
        const double need = (1.0 - delayPos) * delay;
        if (need > left) { delayPos += left / delay; left = 0; }
        else { delayPos = 1; left -= need; }
    }
    if (left > 0) {
        run += inc * left;
        run = mode == LfoOneShot ? std::min(run, 1.0) : wrap(run);
        risePos = rise > 0 ? std::min(1.0, risePos + left / rise) : 1.0;
    }
    nextFree = wrap(freeNow + inc * n);
    gap = n;
    return y;
}

// ---------------------------------------------------------------- GlobalLfoPhase

void GlobalLfoPhase::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    ph = 0; lastPpq = -1e300;
}

// Phase at the start of the n samples, without the PHASE offset (Lfo adds that).
float GlobalLfoPhase::process(const float* p, const Transport& t, int n) {
    const double inc = cyclesPerSample(p, t, sr);
    // A host that says "playing" but never moves ppq would freeze the LFO; run at the tempo instead.
    if (t.playing && asBool(p[LfoSync]) && std::isfinite(t.ppq) && t.ppq != lastPpq) {
        const double beats = std::round((double) divisionBeats(asInt(p[LfoDiv])) * 48.0) / 48.0;
        ph = wrap(t.ppq / beats);
    }
    lastPpq = t.playing ? t.ppq : -1e300;
    const float now = (float) ph;
    ph = wrap(ph + inc * n);
    return now < 1.f ? now : 0.f;
}

// ---------------------------------------------------------------- step patterns

StepPlace stepPlace(int clock, int length, int division, float glide, int hit, double beats, const Transport& t) {
    const int len = std::clamp(length, 1, kLaneSteps);
    const double one = std::round((double) divisionBeats(division) * 48.0) / 48.0;       // as in cyclesPerSample
    const bool song = clock == ScSong && t.playing && std::isfinite(t.ppq) && std::abs(t.ppq) < 1e9;
    const double at = (song ? t.ppq : std::clamp(beats, 0.0, 1e9)) / one + 1e-9;
    double which = clock == ScHits ? (double) std::max(0, hit) : std::floor(at), inside = clock == ScHits ? at : at - which;
    if (clock == ScOnce && which >= len) { which = len - 1; inside = 1; }

    StepPlace s;
    const auto n = (int64_t) which;
    s.step = (int) ((n % len + len) % len);
    s.before = (s.step + len - 1) % len;
    if (n == 0 && ! song) s.before = clock == ScHits ? s.before : s.step;                // nothing comes before the first step of a note
    const double g = unit(glide);
    s.blend = g > 0 ? (float) std::min(1.0, inside / g) : 1.f;
    return s;
}

void StepRunner::noteOn(const float* p, const Transport& t) {
    hit = t.hits[(size_t) std::clamp(asInt(p[StRestart]), 0, kNumRestarts - 1)];
    beats = 0;
}

float StepRunner::process(const float* p, const StepLane& lane, const Transport& t, double sr, int n) {
    const auto s = stepPlace(asInt(p[StClock]), asInt(p[StLength]), asInt(p[StDiv]), p[StGlide], hit, beats, t);
    now = s.step;
    beats += (double) n * std::max(1.0, t.bpm) / (60.0 * sr);
    const float y = lane.v[(size_t) s.step];
    return lane.slide[(size_t) s.step] ? lerp(lane.v[(size_t) s.before], y, s.blend) : y;
}

} // namespace ichor
