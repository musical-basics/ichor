#include "Engine.h"
#include <cfenv>
#include <cstring>

namespace ichor {
namespace {

struct ScopedFlushDenormals {
    std::fenv_t old {};
    ScopedFlushDenormals() {
        std::fegetenv(&old);
       #if defined(__APPLE__) && defined(__arm64__)
        std::fesetenv(FE_DFL_DISABLE_DENORMS_ENV);
       #elif defined(__APPLE__)
        std::fesetenv(FE_DFL_DISABLE_SSE_DENORMS_ENV);
       #endif
    }
    ~ScopedFlushDenormals() { std::fesetenv(&old); }
};

} // namespace

Engine::Engine() {
    for (int i = 0; i < kNumParams; ++i) stepped[(size_t) i] = paramDef(i).stepped();
    loadPatch(Patch());
}

void Engine::prepare(double sampleRate) {
    sr = sampleRate;
    for (auto& v : voices) v.prepare(sr);
    global.prepare(sr);
    for (auto& l : freeLfo) l.prepare(sr);
    arp.prepare(sr);
    fx.prepare(sr);
    reset();
}

void Engine::reset() {
    for (auto& v : voices) v.kill();
    global.kill();
    arp.reset();
    fx.reset();
    numHeld = 0; sustain = false; newest = -1;
    volume = -1; limEnv = 0; dcL = dcR = dcxL = dcxR = 0;
    ctx.bend = bendTarget;
    snap = true;
}

void Engine::setStructure(const Patch& p) {
    auto s = std::make_unique<Structure>();
    s->routes = p.routes; s->arp = p.arpSteps; s->fxOrder = p.fxOrder;
    for (size_t i = 0; i < (size_t) kNumLfo; ++i) s->lfo[i].bake(p.lfoShapes[i]);
    while (pendingLock.test_and_set(std::memory_order_acquire)) {}     // audio thread only ever try-locks
    pending = *s;
    hasPending.store(true, std::memory_order_release);
    pendingLock.clear(std::memory_order_release);
}

void Engine::loadPatch(const Patch& p) {
    for (int i = 0; i < kNumOsc; ++i) WavetableBank::instance().ensure(asInt(p.values[(size_t) P::osc(i, P::OscTable)]));
    setStructure(p);
    for (int i = 0; i < kNumParams; ++i) setParamNorm(i, toNorm(i, p.values[(size_t) i]));
    snap = true;
    flush = true;
}

void Engine::pullStructure() {
    if (! hasPending.load(std::memory_order_acquire) || pendingLock.test_and_set(std::memory_order_acquire)) return;
    st = pending;
    hasPending.store(false, std::memory_order_relaxed);
    pendingLock.clear(std::memory_order_release);
}

void Engine::smoothParams(int n) {
    const bool jump = snap.exchange(false, std::memory_order_relaxed);
    const float a = 1.f - std::exp(-(float) n / (float) (0.006 * sr));
    for (size_t i = 0; i < (size_t) kNumParams; ++i) {
        const float target = base[i].load(std::memory_order_relaxed);
        if (target == norm[i] && ! jump) continue;
        float next = target;
        if (! jump && ! stepped[i]) { const float d = target - norm[i]; if (std::abs(d) > 2e-5f) next = norm[i] + d * a; }
        norm[i] = next;
        plain[i] = toPlain((int) i, next);
    }
}

Voice& Engine::allocate() {
    const int poly = std::clamp(asInt(plain[(size_t) P::glo(P::GloPolyphony)]), 1, kMaxVoices);
    int playing = 0;
    for (auto& v : voices) playing += v.active() && ! v.fading;
    auto oldest = [this](auto&& eligible) {
        Voice* best = nullptr;
        for (auto& v : voices) if (v.active() && eligible(v) && (best == nullptr || v.age < best->age)) best = &v;
        return best;
    };
    if (playing >= poly) {
        Voice* v = oldest([](const Voice& x) { return ! x.fading && ! x.gate; });
        if (v == nullptr) v = oldest([](const Voice& x) { return ! x.fading; });
        if (v != nullptr) v->fadeOut();
    }
    for (auto& v : voices) if (! v.active()) return v;
    Voice* v = oldest([](const Voice& x) { return x.fading; });
    if (v == nullptr) v = &voices[0];
    v->kill();
    return *v;
}

void Engine::noteOn(int note, float velocity) {
    const int mode = asInt(plain[(size_t) P::glo(P::GloVoiceMode)]);
    const bool overlapping = numHeld > 0;
    const bool glide = plain[(size_t) P::glo(P::GloGlide)] > 1e-3f && noteCount > 0
                       && (asInt(plain[(size_t) P::glo(P::GloGlideMode)]) == 0 || overlapping);
    for (int i = 0; i < numHeld; ++i)
        if (held[(size_t) i].note == note) { std::copy(held.begin() + i + 1, held.begin() + numHeld, held.begin() + i); --numHeld; break; }
    if (numHeld < 128) held[(size_t) numHeld++] = { note, velocity };

    ++noteCount; alternate = ! alternate;
    global.noteOn(ctx, note, velocity, (float) ((noteCount * 2654435761u) >> 8) / 16777216.f, alternate, false);

    if (mode != VmPoly) {
        Voice* cur = nullptr;
        for (auto& v : voices) if (v.active() && ! v.fading) { if (cur == nullptr || v.age > cur->age) { if (cur) cur->fadeOut(); cur = &v; } else v.fadeOut(); }
        if (cur != nullptr) {
            const bool retrigger = mode == VmMono || ! overlapping;
            cur->change(ctx, note, velocity, glide, retrigger, noteCount, alternate);
            lastPitch = (float) note;
            return;
        }
    }
    float from = lastPitch;
    if (newest >= 0 && voices[(size_t) newest].active()) from = voices[(size_t) newest].currentPitch();
    Voice& v = allocate();
    v.start(ctx, note, velocity, from, glide, noteCount, alternate, ++age);
    newest = (int) (&v - voices.data());
    lastPitch = (float) note;
}

void Engine::noteOff(int note) {
    const bool wasTop = numHeld > 0 && held[(size_t) numHeld - 1].note == note;
    for (int i = 0; i < numHeld; ++i)
        if (held[(size_t) i].note == note) { std::copy(held.begin() + i + 1, held.begin() + numHeld, held.begin() + i); --numHeld; break; }

    if (asInt(plain[(size_t) P::glo(P::GloVoiceMode)]) != VmPoly && numHeld > 0) {
        if (! wasTop) return;
        const auto back = held[(size_t) numHeld - 1];         // fall back to the previous held key
        const bool glide = plain[(size_t) P::glo(P::GloGlide)] > 1e-3f;
        for (auto& v : voices) if (v.active() && ! v.fading && v.gate)
            v.change(ctx, back.note, back.vel, glide, asInt(plain[(size_t) P::glo(P::GloVoiceMode)]) == VmMono, noteCount, alternate);
        lastPitch = (float) back.note;
        return;
    }
    // With the arp running the pedal would pile up every step, so it only holds notes played directly.
    const bool hold = sustain && ! asBool(plain[(size_t) P::arp(P::ArpOn)]);
    for (auto& v : voices)
        if (v.active() && v.gate && v.note == note) { if (hold) { v.pedal = true; v.gate = false; } else v.release(); }
    if (numHeld == 0 && ! hold) global.noteOff();
}

void Engine::releaseAll() {
    numHeld = 0; sustain = false;
    for (auto& v : voices) if (v.active() && (v.gate || v.pedal)) v.release();
    global.noteOff();
}

void Engine::handle(const NoteEvent& e) {
    switch (e.type) {
        case NoteEvent::On: noteOn(e.note, e.value); break;
        case NoteEvent::Off: noteOff(e.note); break;
        case NoteEvent::AllOff: releaseAll(); break;
        case NoteEvent::PitchBend: bendTarget = std::clamp(e.value, -1.f, 1.f); break;
        case NoteEvent::ModWheel: ctx.wheel = e.value; break;
        case NoteEvent::Aftertouch: ctx.aftertouch = e.value; break;
        case NoteEvent::Sustain:
            sustain = e.value >= 0.5f;
            if (! sustain) {
                for (auto& v : voices) if (v.active() && v.pedal) v.release();
                if (numHeld == 0) global.noteOff();
            }
            break;
    }
}

void Engine::process(float* L, float* R, int numSamples, const EventList& midi, const Transport& t) {
    const ScopedFlushDenormals noDenormals;
    pullStructure();
    if (flush.exchange(false)) {
        for (auto& v : voices) if (v.active()) v.fadeOut();
        numHeld = 0;
        fx.reset();
    }
    ctx.baseNorm = norm.data(); ctx.basePlain = plain.data(); ctx.st = &st; ctx.t = t;
    if (snap.load(std::memory_order_relaxed)) smoothParams(1);

    // The arp sees modulated values (e.g. an LFO on GATE), one update per host block.
    std::array<float, P::kArpCount> arpVals;
    for (int i = 0; i < P::kArpCount; ++i) arpVals[(size_t) i] = plain[(size_t) P::arp(i)];
    for (int k = 0; k < global.numDest; ++k) {
        const int d = global.dest[(size_t) k] - P::ArpBase;
        if (d >= 0 && d < P::kArpCount) arpVals[(size_t) d] = global.val[(size_t) (d + P::ArpBase)];
    }
    // With the host stopped the arp's clock starts at the first key. Synced Free LFOs start with it, so patterns built
    // on the two staying in step sound the same as when the song is playing.
    int alignAt = -1;
    if (numSamples > 0 && ! t.playing && asBool(arpVals[P::ArpOn]) && arp.currentStep() < 0)
        for (int i = 0; i < midi.n && alignAt < 0; ++i) if (midi.e[(size_t) i].type == NoteEvent::On) alignAt = std::clamp(midi.e[(size_t) i].offset, 0, numSamples - 1);
    events.clear();
    arp.process(midi, numSamples, arpVals.data(), st.arp, t, events);

    lowestGain = 1;
    int pos = 0, next = 0;
    while (pos < numSamples) {
        if (pos == alignAt)
            for (int i = 0; i < kNumLfo; ++i) if (asBool(global.val[(size_t) P::lfo(i, P::LfoSync)])) { freeLfo[(size_t) i].restart(); ctx.freePhase[(size_t) i] = 0; }
        while (next < events.n && events.e[(size_t) next].offset <= pos) handle(events.e[(size_t) next++]);
        int n = std::min(kCtl, numSamples - pos);
        if (next < events.n) n = std::min(n, events.e[(size_t) next].offset - pos);
        if (alignAt > pos) n = std::min(n, alignAt - pos);
        ctx.t.ppq = t.ppq + (double) pos * t.bpm / (60.0 * sr);
        renderBlock(L + pos, R + pos, n);
        pos += n;
    }
    while (next < events.n) handle(events.e[(size_t) next++]);
    publish();
}

void Engine::renderBlock(float* L, float* R, int n) {
    smoothParams(n);
    ctx.bend += (bendTarget - ctx.bend) * (1.f - std::exp(-(float) n / (float) (0.003 * sr)));
    for (int i = 0; i < kNumLfo; ++i)
        ctx.freePhase[(size_t) i] = freeLfo[(size_t) i].process(&global.val[(size_t) P::lfo(i, 0)], ctx.t, n);
    for (int i = 0; i < kNumOsc; ++i) {
        const auto* w = WavetableBank::instance().get(asInt(plain[(size_t) P::osc(i, P::OscTable)]));
        if (w != nullptr) tables[(size_t) i] = w;              // keep the old table until the new one is built
        else if (tables[(size_t) i] == nullptr) tables[(size_t) i] = WavetableBank::instance().get(2);
    }

    alignas(64) float fxL[kCtl] {}, fxR[kCtl] {}, dirL[kCtl] {}, dirR[kCtl] {};
    const VoiceBuses buses { fxL, fxR, dirL, dirR };
    global.process(ctx, nullptr, n);
    for (auto& v : voices) if (v.active()) v.render(ctx, tables, buses, n);

    const float* g = global.val.data();
    fx.process(fxL, fxR, n, g, st.fxOrder, ctx.t);

    const float target = g[P::glo(P::GloVolume)] <= -59.9f ? 0.f : dbToGain(g[P::glo(P::GloVolume)]);
    if (volume < 0) volume = target;
    const float step = (target - volume) / (float) n;
    const bool limit = asBool(g[P::glo(P::GloLimiter)]);
    const float dcR_ = 1.f - (float) (kTwoPi * 5.0 / sr);
    const float relCoef = std::exp(-1.f / (float) (0.09 * sr)), attCoef = std::exp(-1.f / (float) (0.0004 * sr));
    constexpr float ceiling = 0.92f;
    float minGain = 1;
    for (int i = 0; i < n; ++i) {
        volume += step;
        const float inL = (fxL[i] + dirL[i]) * volume, inR = (fxR[i] + dirR[i]) * volume;
        dcL = inL - dcxL + dcR_ * dcL; dcxL = inL;             // 5 Hz DC blocker
        dcR = inR - dcxR + dcR_ * dcR; dcxR = inR;
        float l = dcL, r = dcR;
        if (limit) {
            const float peak = std::max(std::abs(l), std::abs(r));
            limEnv = peak + (limEnv - peak) * (peak > limEnv ? attCoef : relCoef);
            const float gain = limEnv > ceiling ? ceiling / limEnv : 1.f;
            minGain = std::min(minGain, gain);
            // whatever the fast attack lets through bends into the last few tenths of a dB
            auto soft = [](float x) { const float a = std::abs(x); return a <= 0.92f ? x : std::copysign(0.92f + 0.07f * std::tanh((a - 0.92f) / 0.07f), x); };
            l = soft(l * gain); r = soft(r * gain);
        }
        if (! std::isfinite(l + r)) { l = r = 0; dcL = dcR = dcxL = dcxR = 0; limEnv = 0; fx.reset(); }
        L[i] = l; R[i] = r;
    }
    volume = target;
    lowestGain = std::min(lowestGain, minGain);

    uint32_t w = ui.scopeWrite.load(std::memory_order_relaxed);
    float pL = 0, pR = 0;
    for (int i = 0; i < n; ++i, ++w) {
        ui.scopeL[w & (Telemetry::kScope - 1)].store(L[i], std::memory_order_relaxed);
        ui.scopeR[w & (Telemetry::kScope - 1)].store(R[i], std::memory_order_relaxed);
        pL = std::max(pL, std::abs(L[i])); pR = std::max(pR, std::abs(R[i]));
    }
    ui.scopeWrite.store(w, std::memory_order_release);
    const float decay = std::exp(-(float) n / (float) (0.25 * sr));
    ui.peakL.store(std::max(pL, ui.peakL.load(std::memory_order_relaxed) * decay), std::memory_order_relaxed);
    ui.peakR.store(std::max(pR, ui.peakR.load(std::memory_order_relaxed) * decay), std::memory_order_relaxed);
}

void Engine::publish() {
    const bool live = newest >= 0 && voices[(size_t) newest].active();
    const ModBank& m = live ? voices[(size_t) newest].mods : global;
    std::array<float, kNumParams> off {};
    for (int k = 0; k < m.numDest; ++k) off[(size_t) m.dest[(size_t) k]] = m.offset[(size_t) k];
    for (int k = 0; k < global.numDest; ++k) if (global.dest[(size_t) k] >= P::ArpBase) off[(size_t) global.dest[(size_t) k]] = global.offset[(size_t) k];
    for (size_t i = 0; i < off.size(); ++i) ui.modOffset[i].store(off[i], std::memory_order_relaxed);
    for (size_t i = 0; i < (size_t) kNumSources; ++i) ui.source[i].store(m.src[i], std::memory_order_relaxed);
    for (int i = 0; i < kNumMacro; ++i) ui.source[(size_t) (SrcMacro1 + i)].store(m.val[(size_t) P::macro(i)], std::memory_order_relaxed);
    for (size_t i = 0; i < (size_t) kNumLfo; ++i)
        ui.lfoPhase[i].store(m.lfo[i].phase(), std::memory_order_relaxed);
    for (size_t i = 0; i < (size_t) kNumEnv; ++i) {
        ui.envStage[i].store((int) m.env[i].stage(), std::memory_order_relaxed);
        ui.envProgress[i].store(m.env[i].stageProgress(), std::memory_order_relaxed);
    }
    int count = 0; for (auto& v : voices) count += v.active() && ! v.fading;
    ui.voices.store(count, std::memory_order_relaxed);
    ui.limiterGain.store(lowestGain, std::memory_order_relaxed);
    ui.arpStep.store(arp.currentStep(), std::memory_order_relaxed);
}

} // namespace ichor
