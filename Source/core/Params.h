// The single source of truth for every parameter. JUCE-free.
//
// Every parameter has a flat index. DSP reads PLAIN values (Hz, seconds, dB,
// choice index as float, 0/1) from a flat float array indexed by these
// constants. Modulation happens in NORMALISED 0..1 space, then is converted.
#pragma once
#include "Names.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ichor {

constexpr int kNumOsc = 3, kNumEnv = 4, kNumLfo = 8, kNumMacro = 8, kNumModSlots = 32;
constexpr int kMaxVoices = 32;
constexpr int kMaxUnison = 16;
constexpr int kCtl = 32;             // control block: every DSP module renders 1..kCtl samples per call
constexpr int kArpSteps = 32;
constexpr int kNumStepLanes = 4, kLaneSteps = 32;      // step patterns, modulation sources since 1.2.0
constexpr int kMouthSlots = 8;

enum class Curve : uint8_t { Linear, Log, Pow, Int, Choice, Bool };
enum class Unit : uint8_t { None, Hz, Sec, Db, Percent, Semi, Cents, Octave, Pan, Degrees, Ratio, Bipolar, Times };

struct ParamDef {
    std::string id;        // "osc1.cutoff"   stable, used in patches + host automation
    std::string name;      // "Osc A Cutoff"  host-facing
    std::string label;     // "CUTOFF"        short, for the UI
    std::string section;   // "Osc A"         host-facing group
    float min = 0, max = 1, def = 0;
    Curve curve = Curve::Linear;
    float exponent = 1;    // Curve::Pow: plain = min + (max-min) * norm^exponent
    Unit unit = Unit::None;
    const NameList* choices = nullptr;
    bool modulatable = true;
    bool stepped() const { return curve == Curve::Int || curve == Curve::Choice || curve == Curve::Bool; }
};

namespace P {

// ---- wavetable oscillators A/B/C, each with its OWN filter ----
enum OscP : int {
    OscOn, OscTable, OscPos, OscOctave, OscSemi, OscFine, OscKeytrack, OscLevel, OscPan, OscPhase, OscPhaseRand,
    OscUnison, OscDetune, OscBlend, OscWidth, OscWarp1, OscWarp1Amt, OscWarp2, OscWarp2Amt,
    OscFiltOn, OscFiltType, OscCutoff, OscRes, OscDrive, OscVar, OscFiltMix, OscFiltKey, OscRoute,
    OscPitch,           // continuous semitones, meant for modulation (drops, risers); OscSemi snaps to whole steps
    kOscCount
};
enum SubP : int { SubOn, SubShape, SubOctave, SubSemi, SubLevel, SubPan, SubRoute, kSubCount };
enum NoiseP : int { NoiOn, NoiType, NoiLevel, NoiPan, NoiTone, NoiWidth, NoiKeytrack, NoiRoute, kNoiseCount };
enum FiltP : int { FltOn, FltType, FltCutoff, FltRes, FltDrive, FltVar, FltMix, FltKey, kFiltCount };
enum EnvP : int { EnvDelay, EnvAttack, EnvHold, EnvDecay, EnvSustain, EnvRelease, EnvACurve, EnvDCurve, EnvRCurve, kEnvCount };
enum LfoP : int { LfoRate, LfoSync, LfoDiv, LfoModeP, LfoPhase, LfoRise, LfoDelay, LfoSmooth, kLfoCount };
enum ArpP : int { ArpOn, ArpModeP, ArpDiv, ArpGate, ArpOctaves, ArpSwing, ArpLatch, ArpPattern, ArpLength, ArpVelAmt, ArpChance, ArpTranspose, kArpCount };
enum GloP : int { GloVolume, GloPolyphony, GloVoiceMode, GloGlide, GloGlideMode, GloBendUp, GloBendDown, GloVelSens, GloTune, GloTranspose, GloLimiter, GloPitch, kGloCount };

// ---- FX units. Index 0 is always On, index 1 is always Mix ----
enum FxId : int { FxHyper, FxDist, FxFlanger, FxPhaser, FxChorus, FxDelay, FxComp, FxReverb, FxEq, FxFilter, FxCrush, FxTrem, FxShift, FxUtil,
                  FxDist2, FxFilter2, FxDisp,          // since 1.1.3
                  FxMouth, FxGrind,                    // since 1.2.0: new units go here. Their parameters stand behind everything older, see fxBase
                  kNumFx };
constexpr int kNumFxBefore120 = FxDisp + 1;
// What a unit is: the second distortion is a distortion too, with the same parameters.
constexpr int fxKind(int unit) { return unit == FxDist2 ? FxDist : (unit == FxFilter2 ? FxFilter : unit); }
enum FxCommon : int { FxOn, FxMix };
enum HypP : int { HypOn, HypMix, HypRate, HypDetune, HypVoices, HypDimSize, HypDimMix, kHypCount };
enum DistP : int { DistOn, DistMix, DistMode, DistDrive, DistBias, DistFilt, DistFreq, DistMorph, DistQ, DistOut, kDistCount,
                  DistKeep = kDistCount };             // since 1.4.0. It stands behind everything older: only fx() knows where, p[DistKeep] in the unit itself is something else
enum FlaP : int { FlaOn, FlaMix, FlaRate, FlaSync, FlaDiv, FlaDepth, FlaDelay, FlaFeedback, FlaStereo, kFlaCount };
enum PhaP : int { PhaOn, PhaMix, PhaRate, PhaSync, PhaDiv, PhaDepth, PhaFreq, PhaFeedback, PhaStages, PhaStereo, kPhaCount };
enum ChoP : int { ChoOn, ChoMix, ChoRate, ChoSync, ChoDiv, ChoDelay1, ChoDelay2, ChoDepth, ChoFeedback, ChoTone, kChoCount };
enum DelP : int { DelOn, DelMix, DelMode, DelSync, DelDivL, DelDivR, DelTimeL, DelTimeR, DelFeedback, DelLowCut, DelHighCut, DelWidth, DelDuck, kDelCount };
enum CompP : int { CompOn, CompMix, CompThresh, CompRatio, CompAttack, CompRelease, CompGain, CompMulti, CompLow, CompMid, CompHigh, kCompCount };
enum RevP : int { RevOn, RevMix, RevType, RevSize, RevDecay, RevPredelay, RevLowCut, RevDamp, RevWidth, RevModRate, RevModDepth, kRevCount };
enum EqP : int { EqOn, EqMix, EqLowType, EqLowFreq, EqLowGain, EqLowQ, EqMidFreq, EqMidGain, EqMidQ, EqHighType, EqHighFreq, EqHighGain, EqHighQ, kEqCount };
enum FfP : int { FfOn, FfMix, FfType, FfCutoff, FfRes, FfDrive, FfVar, kFfCount };
enum CruP : int { CruOn, CruMix, CruBits, CruRate, CruJitter, CruTone, kCruCount };
enum TreP : int { TreOn, TreMix, TreMode, TreRate, TreSync, TreDiv, TreDepth, TreShape, TreStereo, kTreCount };
enum ShiP : int { ShiOn, ShiMix, ShiMode, ShiFreq, ShiFeedback, ShiStereo, kShiCount };
enum UtiP : int { UtiOn, UtiMix, UtiWidth, UtiBassMono, UtiPan, UtiGain, kUtiCount };
enum DisP : int { DisOn, DisMix, DisFreq, DisAmount, DisPinch, kDisCount };
enum MouP : int { MouOn, MouMix, MouClock, MouDiv, MouRestart, MouCount, MouPos, MouGlide, MouShape1, MouSize = MouShape1 + kMouthSlots, MouSharp, MouDrive, MouBody, MouOut, kMouCount };
constexpr int kGrindStages = 3;
enum GriP : int { GriOn, GriMix, GriType1, GriDrive1, GriType2, GriDrive2, GriType3, GriDrive3, GriFilt, GriFreq, GriRes, GriSpread, GriUp, GriDown, GriTime, GriTilt, GriKeep, GriOut, kGriCount };

constexpr int kFxCounts[kNumFx] { kHypCount, kDistCount, kFlaCount, kPhaCount, kChoCount, kDelCount, kCompCount,
                                  kRevCount, kEqCount, kFfCount, kCruCount, kTreCount, kShiCount, kUtiCount,
                                  kDistCount, kFfCount, kDisCount, kMouCount, kGriCount };

constexpr int OscBase   = 0;
constexpr int SubBase   = OscBase + kNumOsc * kOscCount;
constexpr int NoiseBase = SubBase + kSubCount;
constexpr int FiltBase  = NoiseBase + kNoiseCount;       // main (per-voice) filter
constexpr int EnvBase   = FiltBase + kFiltCount;
constexpr int LfoBase   = EnvBase + kNumEnv * kEnvCount;
constexpr int MacroBase = LfoBase + kNumLfo * kLfoCount;
constexpr int AmtBase   = MacroBase + kNumMacro;         // matrix slot amounts (-1..1), themselves modulatable
constexpr int ArpBase   = AmtBase + kNumModSlots;
constexpr int GloBase   = ArpBase + kArpCount;
constexpr int FxBase    = GloBase + kGloCount;

constexpr int osc(int i, int p)   { return OscBase + i * kOscCount + p; }
constexpr int sub(int p)          { return SubBase + p; }
constexpr int noise(int p)        { return NoiseBase + p; }
constexpr int filt(int p)         { return FiltBase + p; }
constexpr int env(int i, int p)   { return EnvBase + i * kEnvCount + p; }
constexpr int lfo(int i, int p)   { return LfoBase + i * kLfoCount + p; }
constexpr int macro(int i)        { return MacroBase + i; }
constexpr int amt(int slot)       { return AmtBase + slot; }
constexpr int arp(int p)          { return ArpBase + p; }
constexpr int glo(int p)          { return GloBase + p; }
// ---- since 1.1.3: more for the oscillators, behind everything older ----
enum OscMoreP : int { OmOwn, kOscMoreCount };            // OmOwn: play the patch's own table instead of the chosen one
constexpr int OscMoreBase = FxBase + [] { int n = 0; for (int i = 0; i < kNumFxBefore120; ++i) n += kFxCounts[i]; return n; }();
constexpr int oscMore(int i, int p) { return OscMoreBase + i * kOscMoreCount + p; }
enum GloMoreP : int { GmVary, kGloMoreCount };           // GmVary: random numbers are new every time; off: they belong to the place in the song
constexpr int GloMoreBase = oscMore(kNumOsc, 0);
constexpr int gloMore(int p) { return GloMoreBase + p; }

// ---- since 1.2.0: step patterns, then the newer effects ----
enum StepP : int { StClock, StDiv, StLength, StGlide, StRestart, kStepCount };
constexpr int StepBase = GloMoreBase + kGloMoreCount;
constexpr int step(int lane, int p) { return StepBase + lane * kStepCount + p; }
constexpr int FxMoreBase = StepBase + kNumStepLanes * kStepCount;

constexpr int fxBase(int unit) {
    int b = unit < kNumFxBefore120 ? FxBase : FxMoreBase;
    for (int i = unit < kNumFxBefore120 ? 0 : kNumFxBefore120; i < unit; ++i) b += kFxCounts[i];
    return b;
}

// ---- since 1.3.0: a source that is struck or plucked and then rings by itself ----
enum StrP : int { StrOn, StrType, StrLevel, StrPan, StrWidth, StrHard, StrPos, StrStretch, StrDecay, StrDamp, StrStrings, StrBeat, StrKnock, StrBite, StrAim, StrRelease, StrHalo, StrRoute, kStrikeCount };
constexpr int StrikeBase = fxBase(kNumFx);               // a later effect or anything else goes behind it
constexpr int strike(int p) { return StrikeBase + p; }

// ---- since 1.4.0: the wave starts anew on every struck note (A, B, C, sub), and a low end the two distortions leave alone ----
constexpr int AnewBase = StrikeBase + kStrikeCount;
constexpr int anew(int source) { return AnewBase + source; }                    // source: 0..2 the oscillators, kNumOsc the sub
constexpr int KeepBase = AnewBase + kNumOsc + 1;
constexpr int kKeepCount = 2;

constexpr int fx(int unit, int p) { return p == DistKeep && fxKind(unit) == FxDist ? KeepBase + (unit == FxDist2 ? 1 : 0) : fxBase(unit) + p; }
// For a parameter that stands apart from its kind: one that lives in the same place of the synth. All others are their own.
constexpr int homeOf(int p) {
    if (p >= AnewBase && p < KeepBase) return p - AnewBase < kNumOsc ? osc(p - AnewBase, OscPhase) : sub(SubOctave);
    return p >= KeepBase && p < KeepBase + kKeepCount ? fx(p == KeepBase ? FxDist : FxDist2, DistDrive) : p;
}
} // namespace P

constexpr int kNumParams = P::KeepBase + P::kKeepCount;
// Modulated separately in every voice. The others (effects, arp, most global parameters) have one value for the whole synth.
constexpr bool perVoice(int p) {
    return p < P::ArpBase || (p >= P::OscMoreBase && p < P::GloMoreBase) || (p >= P::StepBase && p < P::FxMoreBase) || (p >= P::StrikeBase && p < P::KeepBase) || p == P::glo(P::GloGlide) || p == P::glo(P::GloBendUp) || p == P::glo(P::GloBendDown) || p == P::glo(P::GloVelSens)
        || p == P::glo(P::GloTune) || p == P::glo(P::GloTranspose) || p == P::glo(P::GloPitch);
}

// Hosts of the Audio Unit may know a parameter by its place in a list that JUCE sorts by this number, then by a hash of the id (Logic does, says JUCE). So parameters that a
// release adds take the next number, for good, and stand behind everything older. tests/plugin/au_order.txt is the list of 1.1.2.
constexpr int paramGeneration(int p) { return p < P::fxBase(P::FxDist2) ? 1 : (p < P::StepBase ? 2 : (p < P::StrikeBase ? 3 : (p < P::AnewBase ? 4 : 5))); }          // 1: up to 1.1.2; 2: 1.1.3; 3: 1.2.0; 4: 1.3.0; 5: 1.4.0
static_assert(P::fxBase(P::FxDist2) == 402 && P::StepBase == 428 && P::StrikeBase == 487 && P::AnewBase == 505, "1.3.0 is out: a new parameter needs generation 5");

// Corrections that change how a sound comes out get a number here, so that everything saved before them keeps sounding as it did (Patch::sound).
//   1  everything up to 1.1.2: a text without a number. Its VARY is on unless it says otherwise.
//   2  since 1.1.3: the equalizer follows its curve above 5 kHz too. Since 1.1.4 a distortion starts without a thump (older sounds: only where a song or an export starts)
constexpr int kSound = 2;

const std::vector<ParamDef>& paramDefs();              // size() == kNumParams
inline const ParamDef& paramDef(int i) { return paramDefs()[(size_t) i]; }
int paramIndex(std::string_view id);                   // -1 if unknown

float toPlain(int index, float norm);                  // clamps, snaps stepped params
float toNorm(int index, float plain);                  // clamps
inline float defaultNorm(int index) { return toNorm(index, paramDef(index).def); }

std::string formatValue(int index, float plain);                         // "1.20 kHz", "LP 24", "On"
std::optional<float> parseValue(int index, std::string_view text);       // accepts what formatValue emits, bare numbers, choice names

// FX unit identity
const char* fxKey(int unit);    // "hyper", "dist", ... used in ids ("fx.dist.drive") and fx.order
const char* fxName(int unit);   // "Hyper / Dimension"
int fxFromKey(std::string_view key);

// ---- modulation sources ----
enum ModSource : int {
    SrcNone,
    SrcEnv1, SrcEnv2, SrcEnv3, SrcEnv4,
    SrcLfo1, SrcLfo2, SrcLfo3, SrcLfo4, SrcLfo5, SrcLfo6, SrcLfo7, SrcLfo8,
    SrcMacro1, SrcMacro2, SrcMacro3, SrcMacro4, SrcMacro5, SrcMacro6, SrcMacro7, SrcMacro8,
    SrcVelocity, SrcNote, SrcModWheel, SrcPitchBend, SrcAftertouch, SrcRandom, SrcAlternate, SrcConstant,
    SrcStep1, SrcStep2, SrcStep3, SrcStep4,          // since 1.2.0
    kNumSources
};
struct ModSourceInfo { const char* id; const char* name; const char* shortName; bool bipolar; };
const ModSourceInfo& modSourceInfo(int src);   // bipolar: natural range is -1..1 (note, pitchbend)
int modSourceFromId(std::string_view id);      // SrcNone if unknown

} // namespace ichor
