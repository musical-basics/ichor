#include "Voice.h"
#include <type_traits>

namespace ichor {

constexpr float kVoiceGain = 0.5f;
constexpr float kAnewSec = 0.006f;          // an old wave hands over to the one that begins anew. At 4 ms a sine of 49 Hz knocked 9 dB louder above 200 Hz than a stroke after silence does, now as loud
static_assert(std::is_trivially_copyable_v<WavetableOsc> && std::is_trivially_copyable_v<SubOsc>);        // beginAnew copies them on the audio thread

void VoiceTaps::add(int tap, const float* L, const float* R, int n) {
    for (int i = 0; i < n; ++i) { l[tap][i] += L[i] * kVoiceGain; r[tap][i] += R[i] * kVoiceGain; }
    used[tap] = true;
}

void Voice::prepare(double sampleRate) {
    sr = sampleRate;
    mods.prepare(sr);
    for (auto& o : osc) o.prepare(sr);
    for (auto& f : oscFilter) f.prepare(sr);
    sub.prepare(sr); noise.prepare(sr); strike.prepare(sr); mainFilter.prepare(sr);
    kill();
}

void Voice::kill() { on = gate = pedal = fading = false; mods.kill(); }

void Voice::start(const ModContext& c, int newNote, float velocity, float from, bool glide, uint32_t seed, bool alternate, uint64_t newAge) {
    note = newNote; vel = velocity; age = newAge;
    on = gate = true; pedal = fading = false; fadeGain = 1;
    pitch = glideStart = glide ? from : (float) note;
    glideT = glide ? 0.f : 1.f;
    Rng r; r.seed(seed * 2654435761u + 77u);
    mods.kill();
    mods.noteOn(c, note, velocity, r.uni(), alternate, true);
    const float* v = mods.val.data();
    for (int i = 0; i < kNumOsc; ++i) {
        osc[(size_t) i].noteOn(v + P::osc(i, 0), r.next());
        oscFilter[(size_t) i].reset();
        slot[(size_t) i] = { asBool(v[P::osc(i, P::OscOn)]), asBool(v[P::osc(i, P::OscFiltOn)]) };
        oscMono[(size_t) i].fill(0);
    }
    sub.noteOn(v + P::sub(0));
    noise.noteOn(v + P::noise(0), r.next());
    mainFilter.reset();
    subOn = asBool(v[P::sub(P::SubOn)]); noiseOn = asBool(v[P::noise(P::NoiOn)]); mainOn = asBool(v[P::filt(P::FltOn)]);
    strikeOn = asBool(v[P::strike(P::StrOn)]);
    if (strikeOn) strike.noteOn(v + P::strike(0), note, noteToHz((float) note + v[P::glo(P::GloTranspose)]), seed);
    subMono.fill(0); noiseMono.fill(0);
    again.fill({});
    velGain = lerp(1.f, vel, v[P::glo(P::GloVelSens)]);
}

void Voice::change(const ModContext& c, int newNote, float velocity, bool glide, bool retrigger, uint32_t seed, bool alternate) {
    note = newNote; gate = true; pedal = false;
    glideStart = glide ? pitch : (float) note;
    glideT = glide ? 0.f : 1.f;
    if (retrigger) {
        vel = velocity;
        Rng r; r.seed(seed * 2654435761u + 77u);
        mods.noteOn(c, note, velocity, r.uni(), alternate, false);
        const float* v = mods.val.data();
        if (strikeOn && asBool(v[P::strike(P::StrOn)])) strike.noteOn(v + P::strike(0), note, noteToHz((float) note + v[P::glo(P::GloTranspose)]), seed, true);
        askAnew(v, r);
    }
    else mods.retune(note);
}

// r has given its first number to the modulators, as in start(): with the same seed a wave begins as it does on a fresh voice.
void Voice::askAnew(const float* v, Rng& r) {
    for (int i = 0; i <= kNumOsc; ++i) {
        const uint32_t seed = i < kNumOsc ? r.next() : 0;
        if (! asBool(v[P::anew(i)]) || ! (i < kNumOsc ? slot[(size_t) i].on : subOn)) continue;
        auto& a = again[(size_t) i];
        a.wanted = true; a.seed = seed;
        if (! a.running()) beginAnew(i, v);         // a strike within the hand-over of the one before waits for its end
    }
}

void Voice::beginAnew(int i, const float* v) {
    auto& a = again[(size_t) i];
    if (i < kNumOsc) { oldOsc[(size_t) i] = osc[(size_t) i]; osc[(size_t) i].noteOn(v + P::osc(i, 0), a.seed); }
    else { oldSub = sub; sub.noteOn(v + P::sub(0)); }
    oldHz[(size_t) i] = lastHz;
    a.t = 0; a.wanted = false;
}

void Voice::blendAnew(Anew& a, const float* oldL, const float* oldR, const float* oldMono, float* L, float* R, float* mono, int n) const {
    const float step = (float) (1.0 / ((double) kAnewSec * sr));
    for (int i = 0; i < n; ++i) {
        const float t = std::min(1.f, a.t + step * (float) (i + 1)), w = t * t * (3.f - 2.f * t);
        L[i] = lerp(oldL[i], L[i], w); R[i] = lerp(oldR[i], R[i], w); mono[i] = lerp(oldMono[i], mono[i], w);
    }
    a.t = std::min(1.f, a.t + step * (float) n);
}

// Filters switch in and out through one block at MIX 0 so toggling while playing doesn't click.
void Voice::runFilter(StereoFilter& f, bool want, bool& was, FilterParams fp, float* L, float* R, int n) {
    if (! want && ! was) return;
    if (want && ! was) f.reset();
    if (want != was) fp.mix = 0;
    f.process(L, R, n, fp);
    was = want;
}

void Voice::render(const ModContext& c, const std::array<const Wavetable*, kNumOsc>& tables, const VoiceBuses& out, int n) {
    alignas(64) float amp[kCtl];
    mods.process(c, amp, n);
    float* v = mods.val.data();

    const float glide = v[P::glo(P::GloGlide)];
    if (glideT < 1.f) glideT = glide < 1e-3f ? 1.f : std::min(1.f, glideT + (float) ((double) n / (sr * (double) glide)));
    pitch = lerp(glideStart, (float) note, glideT);
    const float bend = c.bend >= 0 ? c.bend * v[P::glo(P::GloBendUp)] : c.bend * v[P::glo(P::GloBendDown)];
    const float semis = pitch + bend + v[P::glo(P::GloTune)] * 0.01f + v[P::glo(P::GloTranspose)] + v[P::glo(P::GloPitch)];
    const float hz = noteToHz(semis);
    auto tracked = [&](float cutoff, float key) { return std::clamp(cutoff * std::exp2(key * (semis - 60.f) / 12.f), 20.f, 20000.f); };

    alignas(64) float filL[kCtl] {}, filR[kCtl] {}, fxL[kCtl] {}, fxR[kCtl] {}, dirL[kCtl] {}, dirR[kCtl] {}, tL[kCtl], tR[kCtl];
    auto tap = [&](int which) { if (out.taps != nullptr) out.taps->add(which, tL, tR, n); };
    auto send = [&](float route) {
        float* dL = route < 0.5f ? filL : (route < 1.5f ? fxL : dirL);
        float* dR = route < 0.5f ? filR : (route < 1.5f ? fxR : dirR);
        for (int i = 0; i < n; ++i) { dL[i] += tL[i]; dR[i] += tR[i]; }
    };
    // Sources fade over one block when toggled: render once more at level 0 on the way out, start from level 0 on the way in.
    auto gateSource = [](bool want, bool& was, float& level, auto&& begin) {
        if (! want && ! was) return false;
        if (want && ! was) { const float l = level; level = 0; begin(); level = l; }
        if (! want) level = 0;
        was = want;
        return true;
    };
    alignas(64) float oL[kCtl], oR[kCtl], oM[kCtl];
    for (int i = 0; i <= kNumOsc; ++i) if (auto& a = again[(size_t) i]; a.wanted && ! a.running()) beginAnew(i, v);

    float* np = v + P::noise(0);
    if (gateSource(asBool(np[P::NoiOn]), noiseOn, np[P::NoiLevel], [&] { noise.noteOn(np, (uint32_t) age * 7919u + 13u); })) {
        noise.render(np, hz, tL, tR, noiseMono.data(), n);
        tap(TapNoise); send(np[P::NoiRoute]);
        if (! noiseOn) noiseMono.fill(0);
    }
    float* sp = v + P::sub(0);
    if (gateSource(asBool(sp[P::SubOn]), subOn, sp[P::SubLevel], [&] { sub.noteOn(sp); })) {
        sub.render(sp, hz, tL, tR, subMono.data(), n);
        if (auto& a = again[kNumOsc]; a.running()) { oldSub.render(sp, oldHz[kNumOsc], oL, oR, oM, n); blendAnew(a, oL, oR, oM, tL, tR, subMono.data(), n); }
        tap(TapSub); send(sp[P::SubRoute]);
        if (! subOn) { subMono.fill(0); again[kNumOsc] = {}; }
    }

    float* kp = v + P::strike(0);
    if (gateSource(asBool(kp[P::StrOn]), strikeOn, kp[P::StrLevel], [&] { strike.noteOn(kp, note, hz, (uint32_t) age * 6271u + 29u); })) {
        strike.render(kp, hz, ! gate && ! pedal, c.pedal, tL, tR, n);
        tap(TapStrike); send(kp[P::StrRoute]);
    }

    // C, B, A: B and C are ready when A uses them as FM sources; the other directions read the previous block.
    const FmBuses fm { { oscMono[0].data(), oscMono[1].data(), oscMono[2].data() }, subMono.data(), noiseMono.data() };
    for (int i = kNumOsc; --i >= 0;) {
        const auto k = (size_t) i;
        float* p = v + P::osc(i, 0);
        if (! gateSource(asBool(p[P::OscOn]), slot[k].on, p[P::OscLevel], [&] { osc[k].noteOn(p, (uint32_t) age * 31u + (uint32_t) i); })) continue;
        alignas(64) float mono[kCtl];
        osc[k].render(p, hz, fm, *tables[k], tL, tR, mono, n);
        if (auto& a = again[k]; a.running()) { oldOsc[k].render(p, oldHz[k], fm, *tables[k], oL, oR, oM, n); blendAnew(a, oL, oR, oM, tL, tR, mono, n); }
        std::copy(mono, mono + n, oscMono[k].data());
        if (! slot[k].on) { oscMono[k].fill(0); again[k] = {}; }
        tap(TapOsc + i);
        runFilter(oscFilter[k], asBool(p[P::OscFiltOn]), slot[k].filterOn,
                  { asInt(p[P::OscFiltType]), tracked(p[P::OscCutoff], p[P::OscFiltKey]), p[P::OscRes], p[P::OscDrive], p[P::OscVar], p[P::OscFiltMix] }, tL, tR, n);
        tap(TapOscOut + i); send(p[P::OscRoute]);
    }

    const float* f = v + P::filt(0);
    if (out.taps != nullptr) out.taps->add(TapMainIn, filL, filR, n);
    runFilter(mainFilter, asBool(f[P::FltOn]), mainOn,
              { asInt(f[P::FltType]), tracked(f[P::FltCutoff], f[P::FltKey]), f[P::FltRes], f[P::FltDrive], f[P::FltVar], f[P::FltMix] }, filL, filR, n);

    if (out.taps != nullptr) out.taps->add(TapMainOut, filL, filR, n);
    lastHz = hz;

    const float targetVel = lerp(1.f, vel, v[P::glo(P::GloVelSens)]), velStep = (targetVel - velGain) / (float) n;
    const float fadeStep = fading ? (float) (1.0 / (0.004 * sr)) : 0.f;
    for (int i = 0; i < n; ++i) {
        velGain += velStep;
        fadeGain = std::max(0.f, fadeGain - fadeStep);
        const float g = amp[i] * velGain * fadeGain * kVoiceGain;
        out.fxL[i] += (filL[i] + fxL[i]) * g;
        out.fxR[i] += (filR[i] + fxR[i]) * g;
        out.dirL[i] += dirL[i] * g;
        out.dirR[i] += dirR[i] * g;
    }
    velGain = targetVel;
    if (! mods.env[0].active() || fadeGain <= 0) kill();
}

} // namespace ichor
