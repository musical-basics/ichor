#include "Params.h"
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace ichor {
namespace {

struct FxIdent { const char* key; const char* name; };
constexpr FxIdent kFxIdents[P::kNumFx] {
    { "hyper", "Hyper / Dimension" }, { "dist", "Distortion" }, { "flanger", "Flanger" }, { "phaser", "Phaser" },
    { "chorus", "Chorus" }, { "delay", "Delay" }, { "comp", "Compressor" }, { "reverb", "Reverb" }, { "eq", "Equalizer" },
    { "filter", "FX Filter" }, { "crush", "Bitcrusher" }, { "trem", "Tremolo / Gate" }, { "shift", "Freq Shifter" }, { "util", "Utility" },
    { "dist2", "Distortion 2" }, { "filter2", "FX Filter 2" }, { "disp", "Disperser" },
    { "mouth", "Mouth" }, { "grind", "Grinder" }
};

struct Builder {
    std::vector<ParamDef> d { (size_t) kNumParams };
    std::string idp, namep, section;

    ParamDef& put(int i, const char* id, const char* label, const char* name) {
        assert(i >= 0 && i < kNumParams && d[(size_t) i].id.empty());
        auto& p = d[(size_t) i];
        p.id = idp + id; p.label = label; p.name = namep + name; p.section = section;
        return p;
    }
    ParamDef& lin(int i, const char* id, const char* label, const char* name, float mn, float mx, float df, Unit u = Unit::Percent) {
        auto& p = put(i, id, label, name); p.min = mn; p.max = mx; p.def = df; p.unit = u; return p;
    }
    ParamDef& log(int i, const char* id, const char* label, const char* name, float mn, float mx, float df, Unit u = Unit::Hz) {
        auto& p = lin(i, id, label, name, mn, mx, df, u); p.curve = Curve::Log; return p;
    }
    ParamDef& pow(int i, const char* id, const char* label, const char* name, float mn, float mx, float df, float e, Unit u = Unit::Sec) {
        auto& p = lin(i, id, label, name, mn, mx, df, u); p.curve = Curve::Pow; p.exponent = e; return p;
    }
    ParamDef& integer(int i, const char* id, const char* label, const char* name, int mn, int mx, int df, Unit u = Unit::None) {
        auto& p = lin(i, id, label, name, (float) mn, (float) mx, (float) df, u); p.curve = Curve::Int; return p;
    }
    ParamDef& choice(int i, const char* id, const char* label, const char* name, const NameList& n, int df) {
        auto& p = lin(i, id, label, name, 0, (float) n.size() - 1, (float) df, Unit::None); p.curve = Curve::Choice; p.choices = &n; return p;
    }
    ParamDef& toggle(int i, const char* id, const char* label, const char* name, bool df) {
        auto& p = lin(i, id, label, name, 0, 1, df ? 1.f : 0.f, Unit::None); p.curve = Curve::Bool; return p;
    }
    void group(std::string ip, std::string np, std::string s) { idp = std::move(ip); namep = std::move(np); section = std::move(s); }
};

constexpr int Div1_4 = 9, Div1_8 = 12, Div1_16 = 15, Div1_1 = 3;

std::vector<ParamDef> build() {
    using namespace P;
    Builder b;

    for (int i = 0; i < kNumOsc; ++i) {
        const char L = (char) ('A' + i);
        b.group("osc" + std::to_string(i + 1) + ".", std::string("Osc ") + L + " ", std::string("Osc ") + L);
        auto o = [i](int p) { return osc(i, p); };
        b.toggle(o(OscOn), "on", "ON", "On", i == 0);
        b.choice(o(OscTable), "table", "TABLE", "Wavetable", wavetableNames(), i == 0 ? 2 : (i == 1 ? 3 : 0)).modulatable = false;
        b.lin(o(OscPos), "pos", "WT POS", "WT Position", 0, 1, 0);
        b.integer(o(OscOctave), "octave", "OCT", "Octave", -4, 4, 0, Unit::Octave);
        b.integer(o(OscSemi), "semi", "SEM", "Semitone", -12, 12, 0, Unit::Semi);
        b.lin(o(OscFine), "fine", "FIN", "Fine", -100, 100, 0, Unit::Cents);
        b.toggle(o(OscKeytrack), "keytrack", "KEY", "Keytrack", true);
        b.lin(o(OscLevel), "level", "LEVEL", "Level", 0, 1, 0.75f);
        b.lin(o(OscPan), "pan", "PAN", "Pan", -1, 1, 0, Unit::Pan);
        b.lin(o(OscPhase), "phase", "PHASE", "Phase", 0, 360, 180, Unit::Degrees);
        b.lin(o(OscPhaseRand), "rand", "RAND", "Phase Random", 0, 1, 1);
        b.integer(o(OscUnison), "unison", "UNISON", "Unison Voices", 1, kMaxUnison, 1);
        b.pow(o(OscDetune), "detune", "DETUNE", "Unison Detune", 0, 1, 0.25f, 2, Unit::Percent);
        b.lin(o(OscBlend), "blend", "BLEND", "Unison Blend", 0, 1, 0.75f);
        b.lin(o(OscWidth), "width", "WIDTH", "Unison Width", 0, 1, 1);
        b.choice(o(OscWarp1), "warp1", "WARP 1", "Warp 1 Mode", warpNames(), 0);
        b.lin(o(OscWarp1Amt), "warp1amt", "AMOUNT", "Warp 1 Amount", 0, 1, 0);
        b.choice(o(OscWarp2), "warp2", "WARP 2", "Warp 2 Mode", warpNames(), 0);
        b.lin(o(OscWarp2Amt), "warp2amt", "AMOUNT", "Warp 2 Amount", 0, 1, 0);
        b.toggle(o(OscFiltOn), "filter", "FILTER", "Filter On", false);
        b.choice(o(OscFiltType), "ftype", "TYPE", "Filter Type", filterNames(), i == 0 ? FtLP24 : (i == 1 ? FtLadder24 : FtMorph));
        b.log(o(OscCutoff), "cutoff", "CUTOFF", "Filter Cutoff", 20, 20000, 20000);
        b.lin(o(OscRes), "res", "RES", "Filter Resonance", 0, 1, 0.1f);
        b.lin(o(OscDrive), "drive", "DRIVE", "Filter Drive", 0, 1, 0);
        b.lin(o(OscVar), "var", "VAR", "Filter Variation", 0, 1, 0);
        b.lin(o(OscFiltMix), "fmix", "MIX", "Filter Mix", 0, 1, 1);
        b.lin(o(OscFiltKey), "fkey", "KEY", "Filter Keytrack", 0, 1, 0);
        b.choice(o(OscRoute), "route", "ROUTE", "Route", routeNames(), 0);
        b.lin(o(OscPitch), "pitch", "PITCH", "Pitch", -48, 48, 0, Unit::Semi);
    }

    b.group("sub.", "Sub ", "Sub");
    b.toggle(sub(SubOn), "on", "ON", "On", false);
    b.choice(sub(SubShape), "shape", "SHAPE", "Shape", subShapeNames(), 0);
    b.integer(sub(SubOctave), "octave", "OCT", "Octave", -4, 4, -1, Unit::Octave);
    b.integer(sub(SubSemi), "semi", "SEM", "Semitone", -12, 12, 0, Unit::Semi);
    b.lin(sub(SubLevel), "level", "LEVEL", "Level", 0, 1, 0.5f);
    b.lin(sub(SubPan), "pan", "PAN", "Pan", -1, 1, 0, Unit::Pan);
    b.choice(sub(SubRoute), "route", "ROUTE", "Route", routeNames(), 0);

    b.group("noise.", "Noise ", "Noise");
    b.toggle(noise(NoiOn), "on", "ON", "On", false);
    b.choice(noise(NoiType), "type", "TYPE", "Type", noiseNames(), 0);
    b.lin(noise(NoiLevel), "level", "LEVEL", "Level", 0, 1, 0.25f);
    b.lin(noise(NoiPan), "pan", "PAN", "Pan", -1, 1, 0, Unit::Pan);
    b.lin(noise(NoiTone), "tone", "TONE", "Tone", 0, 1, 0.5f);
    b.lin(noise(NoiWidth), "width", "WIDTH", "Width", 0, 1, 1);
    b.lin(noise(NoiKeytrack), "key", "KEY", "Keytrack", 0, 1, 0);
    b.choice(noise(NoiRoute), "route", "ROUTE", "Route", routeNames(), 0);

    b.group("filter.", "Filter ", "Main Filter");
    b.toggle(filt(FltOn), "on", "ON", "On", false);
    b.choice(filt(FltType), "type", "TYPE", "Type", filterNames(), FtLadder24);
    b.log(filt(FltCutoff), "cutoff", "CUTOFF", "Cutoff", 20, 20000, 20000);
    b.lin(filt(FltRes), "res", "RES", "Resonance", 0, 1, 0.1f);
    b.lin(filt(FltDrive), "drive", "DRIVE", "Drive", 0, 1, 0);
    b.lin(filt(FltVar), "var", "VAR", "Variation", 0, 1, 0);
    b.lin(filt(FltMix), "mix", "MIX", "Mix", 0, 1, 1);
    b.lin(filt(FltKey), "key", "KEY", "Keytrack", 0, 1, 0);

    for (int i = 0; i < kNumEnv; ++i) {
        const auto n = std::to_string(i + 1);
        b.group("env" + n + ".", "Env " + n + " ", i == 0 ? "Env 1 (Amp)" : "Env " + n);
        auto e = [i](int p) { return env(i, p); };
        b.pow(e(EnvDelay), "delay", "DELAY", "Delay", 0, 4, 0, 3);
        b.pow(e(EnvAttack), "attack", "ATK", "Attack", 0, 20, 0.001f, 4);
        b.pow(e(EnvHold), "hold", "HOLD", "Hold", 0, 10, 0, 4);
        b.pow(e(EnvDecay), "decay", "DEC", "Decay", 0, 20, i == 0 ? 1.f : 0.5f, 4);
        b.lin(e(EnvSustain), "sustain", "SUS", "Sustain", 0, 1, i == 0 ? 1.f : 0.f);
        b.pow(e(EnvRelease), "release", "REL", "Release", 0, 20, i == 0 ? 0.03f : 0.2f, 4);
        b.lin(e(EnvACurve), "acurve", "A CRV", "Attack Curve", -1, 1, 0, Unit::Bipolar);
        b.lin(e(EnvDCurve), "dcurve", "D CRV", "Decay Curve", -1, 1, -0.5f, Unit::Bipolar);
        b.lin(e(EnvRCurve), "rcurve", "R CRV", "Release Curve", -1, 1, -0.5f, Unit::Bipolar);
    }

    for (int i = 0; i < kNumLfo; ++i) {
        const auto n = std::to_string(i + 1);
        b.group("lfo" + n + ".", "LFO " + n + " ", "LFO " + n);
        auto l = [i](int p) { return lfo(i, p); };
        b.log(l(LfoRate), "rate", "RATE", "Rate", 0.01f, 100, 1);
        b.toggle(l(LfoSync), "sync", "SYNC", "Sync", true);
        b.choice(l(LfoDiv), "div", "RATE", "Division", divisionNames(), Div1_4);
        b.choice(l(LfoModeP), "mode", "MODE", "Mode", lfoModeNames(), LfoTrigger);
        b.lin(l(LfoPhase), "phase", "PHASE", "Phase", 0, 1, 0);
        b.pow(l(LfoRise), "rise", "RISE", "Rise", 0, 10, 0, 3);
        b.pow(l(LfoDelay), "delay", "DELAY", "Delay", 0, 10, 0, 3);
        b.lin(l(LfoSmooth), "smooth", "SMOOTH", "Smooth", 0, 1, 0);
    }

    b.group("", "", "Macros");
    for (int i = 0; i < kNumMacro; ++i) {
        const auto n = std::to_string(i + 1);
        b.lin(macro(i), ("macro" + n).c_str(), ("M" + n).c_str(), ("Macro " + n).c_str(), 0, 1, 0);
    }
    b.group("", "", "Mod Matrix");
    for (int i = 0; i < kNumModSlots; ++i) {
        const auto n = std::to_string(i + 1);
        b.lin(amt(i), ("amt" + n).c_str(), "AMT", ("Mod " + n + " Amount").c_str(), -1, 1, 0, Unit::Bipolar);
    }

    b.group("arp.", "Arp ", "Arpeggiator");
    b.toggle(arp(ArpOn), "on", "ON", "On", false).modulatable = false;
    b.choice(arp(ArpModeP), "mode", "MODE", "Mode", arpModeNames(), 0);
    b.choice(arp(ArpDiv), "div", "RATE", "Rate", divisionNames(), Div1_16);
    b.lin(arp(ArpGate), "gate", "GATE", "Gate", 0.02f, 1.5f, 0.6f);
    b.integer(arp(ArpOctaves), "octaves", "OCT", "Octaves", 1, 4, 1);
    b.lin(arp(ArpSwing), "swing", "SWING", "Swing", 0, 0.75f, 0);
    b.toggle(arp(ArpLatch), "latch", "LATCH", "Latch", false).modulatable = false;
    b.toggle(arp(ArpPattern), "pattern", "PATTERN", "Use Step Pattern", false).modulatable = false;
    b.integer(arp(ArpLength), "length", "STEPS", "Pattern Length", 1, kArpSteps, 16);
    b.lin(arp(ArpVelAmt), "velamt", "VEL", "Pattern Velocity Amount", 0, 1, 1);
    b.lin(arp(ArpChance), "chance", "CHANCE", "Chance", 0, 1, 1);
    b.integer(arp(ArpTranspose), "transpose", "TRANS", "Transpose", -24, 24, 0, Unit::Semi);

    b.group("global.", "", "Global");
    b.lin(glo(GloVolume), "volume", "VOLUME", "Master Volume", -60, 12, -6, Unit::Db);
    b.integer(glo(GloPolyphony), "polyphony", "POLY", "Polyphony", 1, kMaxVoices, 12).modulatable = false;
    b.choice(glo(GloVoiceMode), "mode", "VOICE", "Voice Mode", voiceModeNames(), 0).modulatable = false;
    b.pow(glo(GloGlide), "glide", "GLIDE", "Glide Time", 0, 5, 0, 3);
    b.choice(glo(GloGlideMode), "glidemode", "GLIDE", "Glide Mode", glideModeNames(), 0).modulatable = false;
    b.integer(glo(GloBendUp), "bendup", "BEND +", "Bend Up", 0, 48, 2, Unit::Semi).modulatable = false;
    b.integer(glo(GloBendDown), "benddown", "BEND -", "Bend Down", 0, 48, 2, Unit::Semi).modulatable = false;
    b.lin(glo(GloVelSens), "velsens", "VEL", "Velocity Sensitivity", 0, 1, 0.5f).modulatable = false;
    b.lin(glo(GloTune), "tune", "TUNE", "Master Tune", -100, 100, 0, Unit::Cents);
    b.integer(glo(GloTranspose), "transpose", "TRANS", "Transpose", -24, 24, 0, Unit::Semi);
    b.toggle(glo(GloLimiter), "limiter", "LIMIT", "Output Limiter", true).modulatable = false;
    b.lin(glo(GloPitch), "pitch", "PITCH", "Master Pitch", -48, 48, 0, Unit::Semi);

    auto unit = [&](int u) {
        b.group(std::string("fx.") + kFxIdents[u].key + ".", std::string(kFxIdents[u].name) + " ", std::string("FX ") + kFxIdents[u].name);
        b.toggle(fx(u, FxOn), "on", "ON", "On", false);
    };
    auto mix = [&](int u, float df) { b.lin(fx(u, FxMix), "mix", "MIX", "Mix", 0, 1, df); };
    auto ratesync = [&](int u, int rate, int sync, int div, float rdef, int ddef, bool sdef = false) {
        b.log(fx(u, rate), "rate", "RATE", "Rate", 0.01f, 30, rdef);
        b.toggle(fx(u, sync), "sync", "SYNC", "Sync", sdef);
        b.choice(fx(u, div), "div", "RATE", "Division", divisionNames(), ddef);
    };

    { int u = FxHyper; unit(u); mix(u, 0.5f);
      b.log(fx(u, HypRate), "rate", "RATE", "Rate", 0.01f, 10, 0.8f);
      b.lin(fx(u, HypDetune), "detune", "DETUNE", "Detune", 0, 1, 0.3f);
      b.integer(fx(u, HypVoices), "voices", "VOICES", "Voices", 1, 8, 4);
      b.lin(fx(u, HypDimSize), "dimsize", "DIM SIZE", "Dimension Size", 0, 1, 0.3f);
      b.lin(fx(u, HypDimMix), "dimmix", "DIM MIX", "Dimension Mix", 0, 1, 0); }
    for (const int u : { (int) FxDist, (int) FxDist2 }) { unit(u); mix(u, 1);
      b.choice(fx(u, DistMode), "mode", "MODE", "Mode", distModeNames(), 0);
      b.lin(fx(u, DistDrive), "drive", "DRIVE", "Drive", 0, 1, 0.25f);
      b.lin(fx(u, DistBias), "bias", "BIAS", "Bias", -1, 1, 0, Unit::Bipolar);
      b.choice(fx(u, DistFilt), "filter", "FILTER", "Filter Position", distFilterNames(), 0);
      b.log(fx(u, DistFreq), "freq", "FREQ", "Filter Freq", 20, 20000, 1000);
      b.lin(fx(u, DistMorph), "morph", "LP-BP-HP", "Filter Morph", 0, 1, 0);
      b.lin(fx(u, DistQ), "q", "Q", "Filter Q", 0, 1, 0.1f);
      b.lin(fx(u, DistOut), "out", "OUT", "Output", -24, 12, 0, Unit::Db); }
    { int u = FxFlanger; unit(u); mix(u, 0.5f); ratesync(u, FlaRate, FlaSync, FlaDiv, 0.2f, Div1_1);
      b.lin(fx(u, FlaDepth), "depth", "DEPTH", "Depth", 0, 1, 0.5f);
      b.pow(fx(u, FlaDelay), "delay", "DELAY", "Delay", 0.0001f, 0.02f, 0.003f, 2);
      b.lin(fx(u, FlaFeedback), "feedback", "FEED", "Feedback", -0.98f, 0.98f, 0.4f, Unit::Bipolar);
      b.lin(fx(u, FlaStereo), "stereo", "STEREO", "Stereo Phase", 0, 1, 0.5f); }
    { int u = FxPhaser; unit(u); mix(u, 0.5f); ratesync(u, PhaRate, PhaSync, PhaDiv, 0.3f, Div1_1);
      b.lin(fx(u, PhaDepth), "depth", "DEPTH", "Depth", 0, 1, 0.5f);
      b.log(fx(u, PhaFreq), "freq", "FREQ", "Frequency", 20, 16000, 700);
      b.lin(fx(u, PhaFeedback), "feedback", "FEED", "Feedback", -0.98f, 0.98f, 0.5f, Unit::Bipolar);
      b.choice(fx(u, PhaStages), "stages", "STAGES", "Stages", phaserStageNames(), 2);
      b.lin(fx(u, PhaStereo), "stereo", "STEREO", "Stereo Phase", 0, 1, 0.5f); }
    { int u = FxChorus; unit(u); mix(u, 0.5f); ratesync(u, ChoRate, ChoSync, ChoDiv, 0.4f, Div1_1);
      b.lin(fx(u, ChoDelay1), "delay1", "DELAY 1", "Delay 1", 0.001f, 0.04f, 0.008f, Unit::Sec);
      b.lin(fx(u, ChoDelay2), "delay2", "DELAY 2", "Delay 2", 0.001f, 0.04f, 0.013f, Unit::Sec);
      b.lin(fx(u, ChoDepth), "depth", "DEPTH", "Depth", 0, 1, 0.4f);
      b.lin(fx(u, ChoFeedback), "feedback", "FEED", "Feedback", 0, 0.95f, 0.1f);
      b.log(fx(u, ChoTone), "tone", "TONE", "Tone", 200, 20000, 12000); }
    { int u = FxDelay; unit(u); mix(u, 0.3f);
      b.choice(fx(u, DelMode), "mode", "MODE", "Mode", delayModeNames(), 0);
      b.toggle(fx(u, DelSync), "sync", "SYNC", "Sync", true);
      b.choice(fx(u, DelDivL), "divl", "LEFT", "Left Division", divisionNames(), Div1_8);
      b.choice(fx(u, DelDivR), "divr", "RIGHT", "Right Division", divisionNames(), 10);
      b.pow(fx(u, DelTimeL), "timel", "LEFT", "Left Time", 0.001f, 2, 0.25f, 2);
      b.pow(fx(u, DelTimeR), "timer", "RIGHT", "Right Time", 0.001f, 2, 0.375f, 2);
      b.lin(fx(u, DelFeedback), "feedback", "FEED", "Feedback", 0, 1, 0.4f);
      b.log(fx(u, DelLowCut), "lowcut", "LO CUT", "Low Cut", 20, 5000, 120);
      b.log(fx(u, DelHighCut), "highcut", "HI CUT", "High Cut", 200, 20000, 8000);
      b.lin(fx(u, DelWidth), "width", "WIDTH", "Width", 0, 1, 1);
      b.lin(fx(u, DelDuck), "duck", "DUCK", "Ducking", 0, 1, 0); }
    { int u = FxComp; unit(u); mix(u, 1);
      b.lin(fx(u, CompThresh), "threshold", "THRESH", "Threshold", -60, 0, -18, Unit::Db);
      b.log(fx(u, CompRatio), "ratio", "RATIO", "Ratio", 1, 50, 4, Unit::Ratio);
      b.pow(fx(u, CompAttack), "attack", "ATK", "Attack", 0.0001f, 0.5f, 0.01f, 3);
      b.pow(fx(u, CompRelease), "release", "REL", "Release", 0.005f, 2, 0.1f, 3);
      b.lin(fx(u, CompGain), "gain", "GAIN", "Makeup Gain", -12, 30, 0, Unit::Db);
      b.toggle(fx(u, CompMulti), "multiband", "MULTI", "Multiband", false);
      b.lin(fx(u, CompLow), "low", "LOW", "Low Band Gain", -24, 24, 0, Unit::Db);
      b.lin(fx(u, CompMid), "mid", "MID", "Mid Band Gain", -24, 24, 0, Unit::Db);
      b.lin(fx(u, CompHigh), "high", "HIGH", "High Band Gain", -24, 24, 0, Unit::Db); }
    { int u = FxReverb; unit(u); mix(u, 0.25f);
      b.choice(fx(u, RevType), "type", "TYPE", "Type", reverbTypeNames(), 0);
      b.lin(fx(u, RevSize), "size", "SIZE", "Size", 0, 1, 0.5f);
      b.log(fx(u, RevDecay), "decay", "DECAY", "Decay", 0.1f, 30, 2, Unit::Sec);
      b.pow(fx(u, RevPredelay), "predelay", "PRE", "Predelay", 0, 0.5f, 0.01f, 2);
      b.log(fx(u, RevLowCut), "lowcut", "LO CUT", "Low Cut", 20, 2000, 150);
      b.log(fx(u, RevDamp), "damp", "DAMP", "Damping Freq", 500, 20000, 7000);
      b.lin(fx(u, RevWidth), "width", "WIDTH", "Width", 0, 1, 1);
      b.log(fx(u, RevModRate), "modrate", "SPIN", "Mod Rate", 0.05f, 5, 0.6f);
      b.lin(fx(u, RevModDepth), "moddepth", "SPIN DEP", "Mod Depth", 0, 1, 0.25f); }
    { int u = FxEq; unit(u); mix(u, 1);
      b.choice(fx(u, EqLowType), "lowtype", "LOW", "Low Type", eqLowNames(), 0);
      b.log(fx(u, EqLowFreq), "lowfreq", "FREQ", "Low Freq", 20, 20000, 120);
      b.lin(fx(u, EqLowGain), "lowgain", "GAIN", "Low Gain", -24, 24, 0, Unit::Db);
      b.lin(fx(u, EqLowQ), "lowq", "Q", "Low Q", 0, 1, 0.4f);
      b.log(fx(u, EqMidFreq), "midfreq", "FREQ", "Mid Freq", 20, 20000, 1000);
      b.lin(fx(u, EqMidGain), "midgain", "GAIN", "Mid Gain", -24, 24, 0, Unit::Db);
      b.lin(fx(u, EqMidQ), "midq", "Q", "Mid Q", 0, 1, 0.4f);
      b.choice(fx(u, EqHighType), "hightype", "HIGH", "High Type", eqHighNames(), 0);
      b.log(fx(u, EqHighFreq), "highfreq", "FREQ", "High Freq", 20, 20000, 6000);
      b.lin(fx(u, EqHighGain), "highgain", "GAIN", "High Gain", -24, 24, 0, Unit::Db);
      b.lin(fx(u, EqHighQ), "highq", "Q", "High Q", 0, 1, 0.4f); }
    for (const int u : { (int) FxFilter, (int) FxFilter2 }) { unit(u); mix(u, 1);
      b.choice(fx(u, FfType), "type", "TYPE", "Type", filterNames(), FtLP24);
      b.log(fx(u, FfCutoff), "cutoff", "CUTOFF", "Cutoff", 20, 20000, 20000);
      b.lin(fx(u, FfRes), "res", "RES", "Resonance", 0, 1, 0.1f);
      b.lin(fx(u, FfDrive), "drive", "DRIVE", "Drive", 0, 1, 0);
      b.lin(fx(u, FfVar), "var", "VAR", "Variation", 0, 1, 0); }
    { int u = FxCrush; unit(u); mix(u, 1);
      b.lin(fx(u, CruBits), "bits", "BITS", "Bit Depth", 1, 16, 8, Unit::None);
      b.log(fx(u, CruRate), "rate", "RATE", "Sample Rate", 200, 48000, 12000);
      b.lin(fx(u, CruJitter), "jitter", "JITTER", "Jitter", 0, 1, 0);
      b.log(fx(u, CruTone), "tone", "TONE", "Tone", 200, 20000, 16000); }
    { int u = FxTrem; unit(u); mix(u, 1);
      b.choice(fx(u, TreMode), "mode", "MODE", "Mode", tremModeNames(), 0);
      ratesync(u, TreRate, TreSync, TreDiv, 5, Div1_8, true);
      b.lin(fx(u, TreDepth), "depth", "DEPTH", "Depth", 0, 1, 0.6f);
      b.lin(fx(u, TreShape), "shape", "SHAPE", "Shape", 0, 1, 0);
      b.lin(fx(u, TreStereo), "stereo", "STEREO", "Stereo Phase", 0, 1, 0); }
    { int u = FxShift; unit(u); mix(u, 0.5f);
      b.choice(fx(u, ShiMode), "mode", "MODE", "Mode", shiftModeNames(), 0);
      b.lin(fx(u, ShiFreq), "freq", "FREQ", "Frequency", -2000, 2000, 5, Unit::Hz);
      b.lin(fx(u, ShiFeedback), "feedback", "FEED", "Feedback", 0, 0.95f, 0);
      b.lin(fx(u, ShiStereo), "stereo", "STEREO", "Stereo Offset", 0, 1, 0); }
    { int u = FxUtil; unit(u); mix(u, 1);
      b.lin(fx(u, UtiWidth), "width", "WIDTH", "Width", 0, 2, 1);
      b.log(fx(u, UtiBassMono), "bassmono", "BASS MONO", "Bass Mono Freq", 20, 1000, 20);
      b.lin(fx(u, UtiPan), "pan", "PAN", "Pan", -1, 1, 0, Unit::Pan);
      b.lin(fx(u, UtiGain), "gain", "GAIN", "Gain", -24, 24, 0, Unit::Db); }
    { int u = FxDisp; unit(u); mix(u, 1);
      b.log(fx(u, DisFreq), "freq", "FREQ", "Frequency", 20, 20000, 150);
      b.lin(fx(u, DisAmount), "amount", "AMOUNT", "Amount", 0, 1, 0.2f);
      b.lin(fx(u, DisPinch), "pinch", "PINCH", "Pinch", 0, 1, 0.3f); }

    for (int i = 0; i < kNumOsc; ++i) {
        const char L = (char) ('A' + i);
        b.group("osc" + std::to_string(i + 1) + ".", std::string("Osc ") + L + " ", std::string("Osc ") + L + " More");
        b.toggle(oscMore(i, OmOwn), "own", "OWN", "Own Table", false).modulatable = false;
    }

    b.group("global.", "", "Global More");
    b.toggle(gloMore(GmVary), "vary", "VARY", "Vary Each Time", false).modulatable = false;

    for (int i = 0; i < kNumStepLanes; ++i) {
        const auto n = std::to_string(i + 1);
        b.group("step" + n + ".", "Steps " + n + " ", "Steps " + n);
        auto s = [i](int p) { return step(i, p); };
        b.choice(s(StClock), "clock", "CLOCK", "Clock", stepClockNames(), ScHits);
        b.choice(s(StDiv), "div", "STEP", "Step Length", divisionNames(), Div1_16);
        b.integer(s(StLength), "length", "STEPS", "Number of Steps", 1, kLaneSteps, 8);
        b.lin(s(StGlide), "glide", "GLIDE", "Glide", 0, 1, 0.5f);
        b.choice(s(StRestart), "restart", "RESTART", "Restart", restartNames(), 2);
    }
    { int u = FxMouth; unit(u); mix(u, 1);
      b.choice(fx(u, MouClock), "clock", "MOVE", "Move By", mouthClockNames(), 1);
      b.choice(fx(u, MouDiv), "div", "STEP", "Step Length", divisionNames(), Div1_8);
      b.choice(fx(u, MouRestart), "restart", "RESTART", "Restart", restartNames(), 2);
      b.integer(fx(u, MouCount), "count", "SHAPES", "Number of Shapes", 1, kMouthSlots, 4);
      b.lin(fx(u, MouPos), "pos", "POSITION", "Position", 0, 1, 0);
      b.lin(fx(u, MouGlide), "glide", "GLIDE", "Glide", 0, 1, 0.35f);
      constexpr std::array<int, kMouthSlots> order { 3, 5, 9, 1, 7, 4, 10, 6 };          // OH AH EE OO EH AW ER A
      for (int i = 0; i < kMouthSlots; ++i) {
          const auto n = std::to_string(i + 1);
          b.choice(fx(u, MouShape1 + i), ("shape" + n).c_str(), ("SHAPE " + n).c_str(), ("Shape " + n).c_str(), mouthNames(), order[(size_t) i]);
      }
      b.lin(fx(u, MouSize), "size", "THROAT", "Throat", -12, 12, 0, Unit::Semi);
      b.lin(fx(u, MouSharp), "sharp", "SHARP", "Sharpness", 0, 1, 0.5f);
      b.lin(fx(u, MouDrive), "drive", "DRIVE", "Drive", 0, 1, 0.2f);
      b.lin(fx(u, MouBody), "body", "BODY", "Body", 0, 1, 0.5f);
      b.lin(fx(u, MouOut), "out", "OUT", "Output", -24, 12, 0, Unit::Db); }
    { int u = FxGrind; unit(u); mix(u, 1);
      constexpr std::array<int, kGrindStages> type { 2, 12, 3 };                          // Soft Clip, Fuzz, Hard Clip
      constexpr std::array<float, kGrindStages> drive { 0.4f, 0.5f, 0.5f };
      for (int i = 0; i < kGrindStages; ++i) {
          const auto n = std::to_string(i + 1);
          b.choice(fx(u, GriType1 + 2 * i), ("type" + n).c_str(), ("STAGE " + n).c_str(), ("Stage " + n + " Type").c_str(), grindStageNames(), type[(size_t) i]);
          b.lin(fx(u, GriDrive1 + 2 * i), ("drive" + n).c_str(), ("DRIVE " + n).c_str(), ("Stage " + n + " Drive").c_str(), 0, 1, drive[(size_t) i]);
      }
      b.choice(fx(u, GriFilt), "filter", "FILTER", "Filter", grindFilterNames(), GfPeak);
      b.log(fx(u, GriFreq), "freq", "FREQ", "Filter Freq", 60, 12000, 900);
      b.lin(fx(u, GriRes), "res", "RES", "Filter Resonance", 0, 1, 0.5f);
      b.lin(fx(u, GriSpread), "spread", "SPREAD", "Filter Spread", -24, 24, 12, Unit::Semi);
      b.lin(fx(u, GriUp), "up", "UP", "Lift Quiet", 0, 1, 0.5f);
      b.lin(fx(u, GriDown), "down", "DOWN", "Press Loud", 0, 1, 0.5f);
      b.lin(fx(u, GriTime), "time", "TIME", "Compressor Time", 0, 1, 0.35f);
      b.lin(fx(u, GriTilt), "tilt", "TILT", "Tilt", -12, 12, 0, Unit::Db);
      b.log(fx(u, GriKeep), "keep", "KEEP LOW", "Keep Low Below", 20, 400, 80);
      b.lin(fx(u, GriOut), "out", "OUT", "Output", -24, 12, 0, Unit::Db); }

    b.group("strike.", "Strike ", "Strike");
    b.toggle(strike(StrOn), "on", "ON", "On", false);
    b.choice(strike(StrType), "type", "TYPE", "Type", strikeNames(), SkString);
    b.lin(strike(StrLevel), "level", "LEVEL", "Level", 0, 1, 0.75f);
    b.lin(strike(StrPan), "pan", "PAN", "Pan", -1, 1, 0, Unit::Pan);
    b.lin(strike(StrWidth), "width", "WIDTH", "Width", 0, 1, 0.5f);
    b.lin(strike(StrHard), "hard", "HARD", "Hammer Hardness", 0, 1, 0.5f);
    b.lin(strike(StrPos), "pos", "WHERE", "Strike Point", 0.02f, 0.5f, 0.12f);
    b.lin(strike(StrStretch), "stretch", "STRETCH", "Stretch", 0, 1, 0.5f);
    b.log(strike(StrDecay), "decay", "RING", "Ring Time", 0.1f, 10, 1, Unit::Times);
    b.lin(strike(StrDamp), "damp", "DAMP", "High Damping", 0, 1, 0.5f);
    b.integer(strike(StrStrings), "strings", "STRINGS", "Strings", 1, 3, 3);
    b.lin(strike(StrBeat), "beat", "BEAT", "Beating", 0, 1, 0.25f);
    b.lin(strike(StrKnock), "knock", "KNOCK", "Hammer Knock", 0, 1, 0.3f);
    b.lin(strike(StrBite), "bite", "BITE", "Pickup Bite", 0, 1, 0);
    b.lin(strike(StrAim), "aim", "AIM", "Pickup Aim", 0, 1, 0.5f);
    b.log(strike(StrRelease), "release", "DAMPER", "Damper Time", 0.1f, 10, 1, Unit::Times);
    b.lin(strike(StrHalo), "halo", "HALO", "Pedal Halo", 0, 1, 0.5f);
    b.choice(strike(StrRoute), "route", "ROUTE", "Route", routeNames(), 0);

    for (int i = 0; i < kNumOsc; ++i) {
        const char L = (char) ('A' + i);
        b.group("osc" + std::to_string(i + 1) + ".", std::string("Osc ") + L + " ", "Start of the Wave");
        b.toggle(anew(i), "restart", "RESTART", "Restart", false).modulatable = false;
    }
    b.group("sub.", "Sub ", "Start of the Wave");
    b.toggle(anew(kNumOsc), "restart", "RESTART", "Restart", false).modulatable = false;
    for (const int u : { (int) FxDist, (int) FxDist2 }) {
        b.group(std::string("fx.") + kFxIdents[u].key + ".", std::string(kFxIdents[u].name) + " ", "FX Distortion More");
        b.log(fx(u, DistKeep), "keep", "KEEP LOW", "Keep Low Below", 20, 400, 20);
    }

    for ([[maybe_unused]] auto& p : b.d) assert(! p.id.empty());
    return std::move(b.d);
}

const std::unordered_map<std::string, int>& indexMap() {
    static const auto m = [] {
        std::unordered_map<std::string, int> r;
        const auto& d = paramDefs();
        for (int i = 0; i < (int) d.size(); ++i) r.emplace(d[(size_t) i].id, i);
        return r;
    }();
    return m;
}

std::string trimLower(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char) s[a])) ++a;
    while (b > a && std::isspace((unsigned char) s[b - 1])) --b;
    std::string r(s.substr(a, b - a));
    for (auto& c : r) c = (char) std::tolower((unsigned char) c);
    return r;
}

std::string fmt(const char* f, double v) { char b[64]; std::snprintf(b, sizeof b, f, v); return b; }

} // namespace

const std::vector<ParamDef>& paramDefs() { static const auto d = build(); return d; }

int paramIndex(std::string_view id) {
    const auto it = indexMap().find(std::string(id));
    return it == indexMap().end() ? -1 : it->second;
}

float toPlain(int index, float n) {
    const auto& p = paramDef(index);
    n = n >= 0 ? (n > 1 ? 1.f : n) : 0.f;            // NaN -> 0
    switch (p.curve) {
        case Curve::Linear: return p.min + (p.max - p.min) * n;
        case Curve::Log:    return p.min * std::exp(std::log(p.max / p.min) * n);
        case Curve::Pow:    return p.min + (p.max - p.min) * std::pow(n, p.exponent);
        case Curve::Int: case Curve::Choice: return p.min + std::floor((p.max - p.min) * n + 0.5f);
        case Curve::Bool:   return n >= 0.5f ? 1.f : 0.f;
    }
    return p.def;
}

float toNorm(int index, float v) {
    const auto& p = paramDef(index);
    if (! (v >= p.min)) v = p.min;
    if (v > p.max) v = p.max;
    if (p.max <= p.min) return 0;
    switch (p.curve) {
        case Curve::Linear: return (v - p.min) / (p.max - p.min);
        case Curve::Log:    return std::log(v / p.min) / std::log(p.max / p.min);
        case Curve::Pow:    return std::pow((v - p.min) / (p.max - p.min), 1.f / p.exponent);
        case Curve::Int: case Curve::Choice: return (std::floor(v + 0.5f) - p.min) / (p.max - p.min);
        case Curve::Bool:   return v >= 0.5f ? 1.f : 0.f;
    }
    return 0;
}

std::string formatValue(int index, float v) {
    const auto& p = paramDef(index);
    if (p.curve == Curve::Choice && p.choices) {
        const int i = std::clamp((int) std::lround(v), 0, (int) p.choices->size() - 1);
        return (*p.choices)[(size_t) i];
    }
    if (p.curve == Curve::Bool) return v >= 0.5f ? "On" : "Off";
    switch (p.unit) {
        case Unit::Hz: { const float a = std::abs(v); return a >= 1000 ? fmt("%.2f kHz", v / 1000) : fmt(a < 10 ? "%.2f Hz" : (a < 100 ? "%.1f Hz" : "%.0f Hz"), v); }
        case Unit::Sec: return v < 1 ? fmt(v < 0.1f ? "%.1f ms" : "%.0f ms", v * 1000) : fmt("%.2f s", v);
        case Unit::Db: return fmt("%+.1f dB", v);
        case Unit::Percent: return fmt("%.0f %%", v * 100);
        case Unit::Bipolar: return fmt("%+.0f %%", v * 100);
        case Unit::Semi: return fmt(p.stepped() ? "%+.0f st" : "%+.2f st", v);
        case Unit::Octave: return fmt("%+.0f oct", v);
        case Unit::Cents: return fmt("%+.1f ct", v);
        case Unit::Degrees: return fmt("%.0f deg", v);
        case Unit::Ratio: return fmt("%.1f:1", v);
        case Unit::Times: return fmt("%.2f x", v);
        case Unit::Pan: { const int c = (int) std::lround(v * 50); return c == 0 ? "C" : std::to_string(std::abs(c)) + (c < 0 ? " L" : " R"); }
        case Unit::None: break;
    }
    return p.curve == Curve::Int ? fmt("%.0f", v) : fmt("%.2f", v);
}

std::optional<float> parseValue(int index, std::string_view text) {
    const auto& p = paramDef(index);
    const auto s = trimLower(text);
    if (s.empty()) return {};
    if (p.choices) {
        for (size_t i = 0; i < p.choices->size(); ++i) if (trimLower((*p.choices)[i]) == s) return (float) i;
        return {};                                    // a bare index would be ambiguous ("2" phaser stages)
    }
    if (p.curve == Curve::Bool) {
        if (s == "on" || s == "true" || s == "1") return 1.f;
        if (s == "off" || s == "false" || s == "0") return 0.f;
        return {};
    }
    if (p.unit == Unit::Pan && (s == "c" || s == "center")) return 0.f;
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || ! std::isfinite(v)) return {};
    const auto suffix = trimLower(end);
    if (suffix == "khz" || (suffix == "k" && p.unit == Unit::Hz)) v *= 1000;
    else if (suffix == "ms") v *= 0.001;
    else if (suffix == "%") v *= 0.01;
    else if (suffix == "l" && p.unit == Unit::Pan) v = -v / 50;
    else if (suffix == "r" && p.unit == Unit::Pan) v = v / 50;
    else if (suffix == "x" && p.unit == Unit::Times) {}
    else if (! (suffix.empty() || suffix == "hz" || suffix == "s" || suffix == "db" || suffix == "st" || suffix == "oct"
                || suffix == "ct" || suffix == "deg" || suffix == ":1")) return {};
    return std::clamp((float) v, p.min, p.max);
}

const char* fxKey(int u) { return kFxIdents[u].key; }
const char* fxName(int u) { return kFxIdents[u].name; }
int fxFromKey(std::string_view k) {
    for (int i = 0; i < P::kNumFx; ++i) if (k == kFxIdents[i].key) return i;
    return -1;
}

const ModSourceInfo& modSourceInfo(int s) {
    static constexpr ModSourceInfo t[kNumSources] {
        { "none", "None", "-", false },
        { "env1", "Env 1", "ENV 1", false }, { "env2", "Env 2", "ENV 2", false }, { "env3", "Env 3", "ENV 3", false }, { "env4", "Env 4", "ENV 4", false },
        { "lfo1", "LFO 1", "LFO 1", false }, { "lfo2", "LFO 2", "LFO 2", false }, { "lfo3", "LFO 3", "LFO 3", false }, { "lfo4", "LFO 4", "LFO 4", false },
        { "lfo5", "LFO 5", "LFO 5", false }, { "lfo6", "LFO 6", "LFO 6", false }, { "lfo7", "LFO 7", "LFO 7", false }, { "lfo8", "LFO 8", "LFO 8", false },
        { "macro1", "Macro 1", "M1", false }, { "macro2", "Macro 2", "M2", false }, { "macro3", "Macro 3", "M3", false }, { "macro4", "Macro 4", "M4", false },
        { "macro5", "Macro 5", "M5", false }, { "macro6", "Macro 6", "M6", false }, { "macro7", "Macro 7", "M7", false }, { "macro8", "Macro 8", "M8", false },
        { "velocity", "Velocity", "VELO", false }, { "note", "Note", "NOTE", true }, { "modwheel", "Mod Wheel", "WHEEL", false },
        { "pitchbend", "Pitch Bend", "BEND", true }, { "aftertouch", "Aftertouch", "AFTER", false }, { "random", "Random", "RAND", false },
        { "alternate", "Alternate", "ALT", false }, { "constant", "Constant", "CONST", false },
        { "step1", "Steps 1", "STEP 1", false }, { "step2", "Steps 2", "STEP 2", false }, { "step3", "Steps 3", "STEP 3", false }, { "step4", "Steps 4", "STEP 4", false }
    };
    return t[s < 0 || s >= kNumSources ? 0 : s];
}
int modSourceFromId(std::string_view id) {
    for (int i = 0; i < kNumSources; ++i) if (id == modSourceInfo(i).id) return i;
    return SrcNone;
}

} // namespace ichor
