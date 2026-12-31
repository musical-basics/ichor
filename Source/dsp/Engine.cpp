#include "Engine.h"
#include "Resample.h"
#include "fx/Mouth.h"
#include <algorithm>
#include <cfenv>
#include <cstring>
#include <limits>
#include <optional>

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
    watched = false;         // the probe starts afresh, at the new rate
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
    snap = true; fresh = true; wasPlaying = false; hush = 1e9;
    anyHit = false; ctx.t.hits.fill(0); hits.fill(0); sinceHit = 0;
}

void Engine::setOffline(bool now_) {
    if (now_ && ! offline) { fresh = true; hands = { bendTarget, ctx.wheel, ctx.aftertouch }; }
    offline = now_;
}

// Forgets everything that an earlier note or an earlier second of playing could have left behind. Not the controllers: a host brings bend, wheel and pedal to where they stand
// at the start of an export before the song starts.
void Engine::startOver() {
    const bool pedal = sustain;
    reset(); fx.startQuiet(); sustain = pedal;
    for (auto& l : freeLfo) l.prepare(sr);
    global.prepare(sr); for (auto& v : voices) v.mods.prepare(sr);          // their LFOs
    noteCount = noteSeed = 0; alternate = false; lastPitch = 60; now = lastDraw = 0; drawn.fill(0);
}

// The song is cut into cells of 1/960 beat, about half a millisecond. The offset keeps notes on any usual grid away from the edges, where rounding could move them.
uint32_t Engine::seedFor(int note) {
    if (asBool(plain[(size_t) P::gloMore(P::GmVary)]) || ! ctx.t.playing || ! (std::abs(place) < 1e9)) return noteCount;
    const auto cell = (int64_t) std::floor(place * 960 + 0.382);
    const double samples = 60.0 * sr / (960 * std::max(1.0, ctx.t.bpm));
    if (cell != drawCell || (double) (now - lastDraw) > samples + 1) { drawn.fill(0); drawCell = cell; }        // the second: a loop has come round to the same cell
    lastDraw = now;
    const auto nth = (uint32_t) drawn[(size_t) (note & 127)]++;
    return hash32((uint32_t) cell, (uint32_t) (cell >> 32) * 31 + (uint32_t) (note & 127) + (nth << 7));
}

// False if the note belongs to the hit before it: a chord, played within 12 ms.
bool Engine::countHit() {
    constexpr int64_t none = std::numeric_limits<int64_t>::min();
    const double gap = (double) (now - lastHit) / sr;
    if (anyHit && gap <= 0.012) return false;
    const bool song = ctx.t.playing && std::abs(place) < 1e9;
    for (int i = 0; i < kNumRestarts; ++i) {
        const auto k = (size_t) i; const double length = restartBeats(i);
        bool again = ! anyHit;
        if (song && length > 0) {
            const auto cell = (int64_t) std::floor((place + 1.0 / 48) / length);         // a note that is a little early belongs to the bar it leads into
            again |= cell != hitCell[k] || place < hitPlace - 1e-6;                      // the second: a loop has come round
            hitCell[k] = cell;
        } else {
            hitCell[k] = none;
            again |= length > 0 && gap * std::max(1.0, ctx.t.bpm) / 60 > length;        // the song stands still: a pause as long as the pattern
        }
        hits[k] = again ? 0 : hits[k] + 1;
    }
    anyHit = true; lastHit = now; hitPlace = song ? place : 0; sinceHit = 0;
    ctx.t.hits = hits; ctx.t.sinceHit = 0;
    return true;
}

void Engine::watch() {
    if (probeOwner == nullptr) { probeOwner = std::make_unique<Probe>(); probePtr.store(probeOwner.get(), std::memory_order_release); }
    watchers.fetch_add(1);
}

void Engine::setStructure(const Patch& p) {
    const std::lock_guard<std::mutex> oneAtATime(structureLock);
    auto s = std::make_unique<Structure>();
    s->routes = p.routes; s->arp = p.arpSteps; s->steps = p.stepLanes; s->fxOrder = p.fxOrder; s->sound = p.sound;
    for (size_t i = 0; i < (size_t) kNumLfo; ++i) s->lfo[i].bake(p.lfoShapes[i]);
    s->serial = ++structures;
    for (size_t i = 0; i < (size_t) kNumOsc; ++i) if (const auto& d = p.tables[i]; d != nullptr) {
        auto t = std::find_if(ownTables.begin(), ownTables.end(), [&](const OwnTable& o) { return o.data == d; });
        if (t == ownTables.end()) { ownTables.push_back({ d, sharedTable(d), 0 }); t = ownTables.end() - 1; }
        t->lastUsed = s->serial; s->tables[i] = t->table.get();
    }
    while (pendingLock.test_and_set(std::memory_order_acquire)) {}     // audio thread only ever try-locks
    pending = *s;
    hasPending.store(true, std::memory_order_release);
    pendingLock.clear(std::memory_order_release);
    std::erase_if(ownTables, [now = adopted.load(std::memory_order_acquire)](const OwnTable& o) { return o.lastUsed < now; });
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
    fx.setSound(st.sound);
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

    ++noteCount; alternate = ! alternate; noteSeed = seedFor(note);
    const bool newHit = (mode != VmLegato || ! overlapping) && countHit();
    global.noteOn(ctx, note, velocity, (float) ((noteSeed * 2654435761u) >> 8) / 16777216.f, alternate, false, newHit);

    if (mode != VmPoly) {
        Voice* cur = nullptr;
        for (auto& v : voices) if (v.active() && ! v.fading) { if (cur == nullptr || v.age > cur->age) { if (cur) cur->fadeOut(); cur = &v; } else v.fadeOut(); }
        if (cur != nullptr) {
            const bool retrigger = mode == VmMono || ! overlapping;
            cur->change(ctx, note, velocity, glide, retrigger, noteSeed, alternate);
            cur->serial = ++serials;
            lastPitch = (float) note;
            return;
        }
    }
    float from = lastPitch;
    if (newest >= 0 && voices[(size_t) newest].active()) from = voices[(size_t) newest].currentPitch();
    Voice& v = allocate();
    v.start(ctx, note, velocity, from, glide, noteSeed, alternate, ++age);
    v.serial = ++serials;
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
        for (auto& v : voices) if (v.active() && ! v.fading && v.gate) {
            v.change(ctx, back.note, back.vel, glide, asInt(plain[(size_t) P::glo(P::GloVoiceMode)]) == VmMono, noteSeed, alternate);
            v.serial = ++serials;
        }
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
    bool starts = false;
    if (numSamples > 0 && (offline || (t.playing && ! wasPlaying))) {
        // The song starts. If nothing is left to hear, everything that ran on while it stood still begins again, so that an export sounds like what is heard now.
        const bool begins = t.playing && ! wasPlaying, vary = getParamNorm(P::gloMore(P::GmVary)) >= 0.5f;
        bool sounding = numHeld > 0 || arp.busy(); for (auto& v : voices) sounding |= v.active();
        starts = offline ? fresh || (begins && ! sounding) : begins && ! sounding && ! vary && hush > sr * fx.memory(plain.data(), t);
        if (offline && fresh) { bendTarget = hands.bend; ctx.wheel = hands.wheel; ctx.aftertouch = hands.aftertouch; sustain = false; }
        if (starts) startOver();
        if (offline) fresh = false;
    }
    wasPlaying = t.playing;
    if (flush.exchange(false)) {
        for (auto& v : voices) if (v.active()) v.fadeOut();
        numHeld = 0;
        fx.reset();
    }
    ctx.baseNorm = norm.data(); ctx.basePlain = plain.data(); ctx.st = &st; ctx.t = t; ctx.t.hits = hits; ctx.t.sinceHit = sinceHit;
    if (snap.load(std::memory_order_relaxed)) smoothParams(1);
    if (starts) for (size_t i = 0; i < (size_t) kNumLfo; ++i) ctx.freePhase[i] = freeLfo[i].process(&plain[(size_t) P::lfo((int) i, 0)], t, 0);     // a note in this first block reads them before they have moved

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
    arp.setRepeatable(! asBool(plain[(size_t) P::gloMore(P::GmVary)]));
    arp.process(midi, numSamples, arpVals.data(), st.arp, t, events);

    lowestGain = 1;
    int pos = 0, next = 0;
    while (pos < numSamples) {
        if (pos == alignAt)
            for (int i = 0; i < kNumLfo; ++i) if (asBool(global.val[(size_t) P::lfo(i, P::LfoSync)])) { freeLfo[(size_t) i].restart(); ctx.freePhase[(size_t) i] = 0; }
        const double at = t.ppq + (double) pos * t.bpm / (60.0 * sr);
        place = at < t.loopTo - 1e-6 ? at : at - t.loopLength;
        while (next < events.n && events.e[(size_t) next].offset <= pos) { handle(events.e[(size_t) next++]); if (starts && pos == 0) ctx.bend = bendTarget; }       // a wheel that is up from the start does not slide there
        int n = std::min(kCtl, numSamples - pos);
        if (next < events.n) n = std::min(n, events.e[(size_t) next].offset - pos);
        if (alignAt > pos) n = std::min(n, alignAt - pos);
        ctx.t.ppq = at;
        renderBlock(L + pos, R + pos, n);
        pos += n; now += (uint64_t) n;
        sinceHit += (double) n * std::max(1.0, t.bpm) / (60.0 * sr); ctx.t.sinceHit = sinceHit;
    }
    while (next < events.n) handle(events.e[(size_t) next++]);
    if (numSamples > 0) adopted.store(st.serial, std::memory_order_release);          // nothing here points into an older structure's tables any more
    publish();
}

void Engine::renderBlock(float* L, float* R, int n) {
    smoothParams(n);
    ctx.pedal = sustain;
    ctx.bend += (bendTarget - ctx.bend) * (1.f - std::exp(-(float) n / (float) (0.003 * sr)));
    for (int i = 0; i < kNumLfo; ++i)
        ctx.freePhase[(size_t) i] = freeLfo[(size_t) i].process(&global.val[(size_t) P::lfo(i, 0)], ctx.t, n);
    for (int i = 0; i < kNumOsc; ++i) {
        auto& t = tables[(size_t) i]; auto& lent = lentTable[(size_t) i];
        if (const auto* own = asBool(plain[(size_t) P::oscMore(i, P::OmOwn)]) ? st.tables[(size_t) i] : nullptr; own != nullptr) { t = own; lent = true; continue; }
        const int wanted = asInt(plain[(size_t) P::osc(i, P::OscTable)]);
        const auto* w = WavetableBank::instance().get(wanted);
        if (w == nullptr && offline) { WavetableBank::instance().ensure(wanted); w = WavetableBank::instance().get(wanted); }
        if (w == nullptr && t != nullptr && ! lent) continue;  // keep the old table until the new one is built
        t = w != nullptr ? w : WavetableBank::instance().get(2); lent = false;
    }

    Probe* const watching = watchers.load(std::memory_order_relaxed) > 0 ? probePtr.load(std::memory_order_acquire) : nullptr;
    std::optional<VoiceTaps> taps;
    if (watching != nullptr) {
        if (! watched) { watching->start(sr); seen.fill({}); lastFrame = 0; }
        taps.emplace();
        noteEvents(*watching, watching->now());
    }
    watched = watching != nullptr;

    alignas(64) float fxL[kCtl] {}, fxR[kCtl] {}, dirL[kCtl] {}, dirR[kCtl] {};
    const VoiceBuses buses { fxL, fxR, dirL, dirR, watching != nullptr ? &*taps : nullptr };
    global.process(ctx, nullptr, n);
    bool sounding = false; float loudest = 0;
    for (auto& v : voices) if (v.active()) { v.render(ctx, tables, buses, n); sounding = true; }

    const float* g = global.val.data();
    if (watching != nullptr) { watching->write(TapFxIn, fxL, fxR, n); watching->write(TapDirect, dirL, dirR, n); }
    fx.process(fxL, fxR, n, g, st.fxOrder, ctx.t, watching, sounding ? nullptr : &loudest);
    hush = sounding || loudest > 1e-5f ? 0 : hush + n;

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
    if (watching != nullptr) { watching->write(TapOut, L, R, n); observe(*watching, n, *taps); }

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

// Notes only ever start and stop between two blocks, so comparing the voices with what they were gives the exact sample.
void Engine::noteEvents(Probe& p, uint64_t at) {
    for (size_t i = 0; i < voices.size(); ++i) {
        const Voice& v = voices[i];
        Seen& s = seen[i];
        const bool sounding = v.active() && ! v.fading, down = sounding && (v.gate || v.pedal);
        const bool taken = s.note != 0 && sounding && v.serial != s.note;
        if (s.held && (! down || taken)) p.events.push({ at, Probe::Event::Off, s.note, s.key, 0, 0, 0 });
        if (s.note != 0 && (! sounding || taken)) { p.events.push({ at, Probe::Event::End, s.note, s.key, 0, 0, 0 }); s = {}; }
        if (sounding && s.note == 0) p.events.push({ at, Probe::Event::On, v.serial, v.note, v.velocity(), taken, 0 });
        if (sounding) s = { v.serial, down, v.note };
    }
}

void Engine::observe(Probe& p, int n, const VoiceTaps& taps) {
    for (int t = 0; t <= TapMainOut; ++t) if (taps.used[t]) p.write(t, taps.l[t], taps.r[t], n);
    const uint64_t end = p.now() + (uint64_t) n;
    if (lastFrame == 0 || (double) (end - lastFrame) * 1500.0 >= sr) {
        lastFrame = end;
        Probe::Frame f;
        f.end = end; f.bpm = (float) ctx.t.bpm; f.limiter = limEnv > 0.92f && asBool(global.val[(size_t) P::glo(P::GloLimiter)]) ? 0.92f / limEnv : 1.f;
        std::array<const Voice*, Probe::kVoices> newestFirst {};
        for (const auto& v : voices) {
            if (! v.active() || v.fading) continue;
            ++f.numVoices;
            const Voice* put = &v;
            for (auto& slot : newestFirst) if (slot == nullptr || put->age > slot->age) { std::swap(slot, put); if (put == nullptr) break; }
        }
        for (size_t i = 0; i < newestFirst.size() && newestFirst[i] != nullptr; ++i) {
            const Voice& v = *newestFirst[i];
            f.voices[i] = { v.serial, v.note, (int32_t) v.mods.env[0].stage(), v.currentPitch(), v.gain() };
        }
        const Voice* lead = newestFirst[0];
        const ModBank& m = lead != nullptr ? lead->mods : global;
        if (lead != nullptr) { f.note = lead->serial; f.velocity = lead->velocity(); }
        f.src = m.src; f.fxSrc = global.src;
        for (int i = 0; i < kNumMacro; ++i) { f.src[(size_t) (SrcMacro1 + i)] = m.val[(size_t) P::macro(i)]; f.fxSrc[(size_t) (SrcMacro1 + i)] = global.val[(size_t) P::macro(i)]; }
        f.routed = m.routed; f.fxRouted = global.routed;
        for (int i = 0; i < kNumModSlots; ++i) if (! st.routes[(size_t) i].active()) f.routed[(size_t) i] = f.fxRouted[(size_t) i] = 0;
        for (size_t i = 0; i < (size_t) kNumLfo; ++i) { f.lfoPhase[i] = m.lfo[i].phase(); f.lfoDepth[i] = m.lfo[i].depth(); }
        for (size_t i = 0; i < (size_t) kNumEnv; ++i) { f.envStage[i] = (int32_t) m.env[i].stage(); f.envProgress[i] = m.env[i].stageProgress(); }
        for (int k = 0; k < m.numDest; ++k) {
            const int d = m.dest[(size_t) k];
            const auto at = (size_t) f.numDest++;
            f.dest[at] = d; f.base[at] = norm[(size_t) d]; f.offset[at] = m.offset[(size_t) k];
            if (! perVoice(d)) for (int q = 0; q < global.numDest; ++q) if (global.dest[(size_t) q] == d) f.offset[at] = global.offset[(size_t) q];
        }
        p.frames.push(f);
    }
    p.advance(n);
    noteEvents(p, p.now());                          // voices that fell silent in this block
}

void Engine::publish() {
    const bool live = newest >= 0 && voices[(size_t) newest].active();
    const ModBank& m = live ? voices[(size_t) newest].mods : global;
    std::array<float, kNumParams> off {};
    for (int k = 0; k < m.numDest; ++k) off[(size_t) m.dest[(size_t) k]] = m.offset[(size_t) k];
    for (int k = 0; k < global.numDest; ++k) if (! perVoice(global.dest[(size_t) k])) off[(size_t) global.dest[(size_t) k]] = global.offset[(size_t) k];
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
    if (asBool(plain[(size_t) P::fx(P::FxMouth, P::MouOn)])) {
        const auto q = mouthPlace(global.val.data() + P::fx(P::FxMouth, 0), ctx.t);
        ui.mouthPlace.store(q.from | q.to << 3 | asInt(q.blend * 255) << 6, std::memory_order_relaxed);
    }
    for (size_t i = 0; i < (size_t) kNumStepLanes; ++i) ui.laneStep[i].store(m.steps[i].step(), std::memory_order_relaxed);
}

} // namespace ichor
