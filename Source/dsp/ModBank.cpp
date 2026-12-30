#include "ModBank.h"
#include <cstring>

namespace ichor {

void ModBank::prepare(double sampleRate) {
    sr = sampleRate;
    for (auto& e : env) e.prepare(sr);
    for (auto& l : lfo) l.prepare(sr);
    for (int i = 0; i < kNumParams; ++i) val[(size_t) i] = paramDef(i).def;
    src.fill(0); src[SrcConstant] = 1; lfoDepth.fill(0); numDest = 0;
}

void ModBank::noteOn(const ModContext& c, int note, float velocity, float random, bool alternate, bool fromZero, bool newHit) {
    src[SrcVelocity] = velocity;
    src[SrcRandom] = random;
    src[SrcAlternate] = alternate ? 1.f : 0.f;
    src[SrcConstant] = 1;
    retune(note);
    for (int i = 0; i < kNumEnv; ++i) env[(size_t) i].noteOn(fromZero);
    for (int i = 0; i < kNumLfo; ++i) {
        const float* p = &val[(size_t) P::lfo(i, 0)];
        if (fromZero) std::memcpy(&val[(size_t) P::lfo(i, 0)], c.basePlain + P::lfo(i, 0), sizeof(float) * P::kLfoCount);
        lfo[(size_t) i].noteOn(p);
        const bool fadesIn = p[P::LfoDelay] > 0 || p[P::LfoRise] > 0;
        float phase = lfo[(size_t) i].phase();
        if (asInt(p[P::LfoModeP]) == LfoFree) { phase = c.freePhase[(size_t) i] + p[P::LfoPhase]; phase -= std::floor(phase); }
        lfoDepth[(size_t) i] = fadesIn ? 0.f : 1.f;
        src[(size_t) (SrcLfo1 + i)] = fadesIn ? 0.f : c.st->lfo[(size_t) i].at(phase);
    }
    if (newHit) for (int i = 0; i < kNumStepLanes; ++i) {
        const auto k = (size_t) i; const float* p = &val[(size_t) P::step(i, 0)];
        if (fromZero) std::memcpy(&val[(size_t) P::step(i, 0)], c.basePlain + P::step(i, 0), sizeof(float) * P::kStepCount);
        steps[k].noteOn(p, c.t);
        src[(size_t) SrcStep1 + k] = steps[k].process(p, c.st->steps[k], c.t, sr, 0);
    }
    for (int i = 0; i < kNumEnv; ++i) src[(size_t) (SrcEnv1 + i)] = env[(size_t) i].value();
    evaluate(c);
}

void ModBank::process(const ModContext& c, float* ampOut, int n) {
    for (int i = 0; i < kNumEnv; ++i)
        src[(size_t) (SrcEnv1 + i)] = env[(size_t) i].process(&val[(size_t) P::env(i, 0)], i == 0 ? ampOut : nullptr, n);
    for (int i = 0; i < kNumLfo; ++i)
        src[(size_t) (SrcLfo1 + i)] = lfo[(size_t) i].process(&val[(size_t) P::lfo(i, 0)], c.st->lfo[(size_t) i], c.t, c.freePhase[(size_t) i], n);
    for (size_t i = 0; i < (size_t) kNumLfo; ++i) lfoDepth[i] = lfo[i].depth();
    for (int i = 0; i < kNumStepLanes; ++i)
        src[(size_t) (SrcStep1 + i)] = steps[(size_t) i].process(&val[(size_t) P::step(i, 0)], c.st->steps[(size_t) i], c.t, sr, n);
    evaluate(c);
}

void ModBank::evaluate(const ModContext& c) {
    src[SrcModWheel] = c.wheel;
    src[SrcPitchBend] = c.bend;
    src[SrcAftertouch] = c.aftertouch;

    std::memcpy(val.data(), c.basePlain, sizeof(float) * (size_t) kNumParams);
    numDest = 0;

    auto sourceValue = [this](int s, bool bipolar) {
        // Macros are parameters, so they can be modulated themselves; read the live value.
        const float v = s >= SrcMacro1 && s <= SrcMacro8 ? val[(size_t) P::macro(s - SrcMacro1)] : src[(size_t) s];
        if (! bipolar || modSourceInfo(s).bipolar) return v;
        return v * 2.f - (s >= SrcLfo1 && s <= SrcLfo8 ? lfoDepth[(size_t) (s - SrcLfo1)] : 1.f);
    };
    // Recomputes every wanted destination from the current sources and amounts. True if one of them changed.
    auto run = [&](auto&& wantsDest, bool skipIdle) {
        const int first = numDest;
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto& r = c.st->routes[(size_t) s];
            if (! r.active() || ! wantsDest(r.dest)) continue;
            const float amount = val[(size_t) P::amt(s)];
            if (skipIdle && amount == 0.f) { routed[(size_t) s] = 0; continue; }
            float o = amount * sourceValue(r.source, r.bipolar);
            if (r.aux != SrcNone) o *= sourceValue(r.aux, false);
            routed[(size_t) s] = o;
            int k = first;
            while (k < numDest && dest[(size_t) k] != r.dest) ++k;
            if (k == numDest) { dest[(size_t) k] = r.dest; offset[(size_t) k] = 0; ++numDest; }
            offset[(size_t) k] += o;
        }
        bool changed = false;
        for (int k = first; k < numDest; ++k) {
            const int d = dest[(size_t) k];
            const float v = toPlain(d, c.baseNorm[d] + offset[(size_t) k]);
            changed |= v != val[(size_t) d];
            val[(size_t) d] = v;
        }
        return changed;
    };
    // Macros and matrix amounts control other routes, including each other's, so they are repeated until they settle.
    // The limit stops routes that feed back into themselves. An amount that has been modulated down to 0 must still be
    // written (skipIdle off), or its destination would keep the value from the round before.
    auto isMacro = [](int d) { return d >= P::MacroBase && d < P::MacroBase + kNumMacro; };
    auto isAmount = [](int d) { return d >= P::AmtBase && d < P::AmtBase + kNumModSlots; };
    for (int round = 0; round < 4; ++round) {
        numDest = 0;
        bool changed = run(isMacro, false);
        changed |= run(isAmount, false);
        if (! changed) break;
    }
    run([&](int d) { return ! isMacro(d) && ! isAmount(d); }, true);
}

} // namespace ichor
