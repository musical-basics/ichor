// Every fixed choice list in the synth. Order is part of the patch/automation
// contract: append only, never reorder.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace ichor {

using NameList = std::vector<std::string>;

inline const NameList& wavetableNames() {
    static const NameList n {
        // analog
        "Init Shapes", "Sine to Saw", "Analog Saw", "Analog Square", "PWM", "Tri Fold", "Sine Fold",
        "Saw Stack", "Octave Saws", "Fifth Stack", "Hard Sync Saw", "Hard Sync Square", "Soft Sync Sine",
        // digital / fm
        "FM 1-1", "FM 2-1", "FM 3-1", "FM 7-2", "FM Feedback", "DX Tine", "Bell Partials", "Phase Grit",
        "Bit Steps", "Sample Crush", "Binary", "XOR Digital",
        // vocal / aggressive
        "Vowels", "Choir Ahh", "Talk Box", "Throat", "Growl 1", "Growl 2", "Screech", "Reese Motion",
        "Acid Res", "Res Square", "Comb Sweep",
        // organic
        "Drawbar Organ", "Reed", "String Bow", "Brass Swell", "Flute Breath", "E-Piano", "Glass", "Plucked Harm",
        // spectral
        "Harmonic Series", "Odd Even", "Spectral Tilt", "Random Spectra", "Shepard", "Noise Cycle", "Chaos", "Dust Grid"
    };
    return n;
}

inline const NameList& warpNames() {
    static const NameList n {
        "Off", "Sync", "Sync Soft", "Bend +", "Bend -", "Bend +/-", "PWM", "Asym +", "Asym -", "Asym +/-",
        "Flip", "Mirror", "Quantize", "Fold", "Sine Remap",
        "FM A", "FM B", "FM C", "FM Sub", "FM Noise", "AM A", "AM B", "AM C", "RM A", "RM B", "RM C"
    };
    return n;
}
enum Warp : int {
    WarpOff, WarpSync, WarpSyncSoft, WarpBendP, WarpBendM, WarpBendPM, WarpPWM, WarpAsymP, WarpAsymM, WarpAsymPM,
    WarpFlip, WarpMirror, WarpQuantize, WarpFold, WarpSineRemap,
    WarpFmA, WarpFmB, WarpFmC, WarpFmSub, WarpFmNoise, WarpAmA, WarpAmB, WarpAmC, WarpRmA, WarpRmB, WarpRmC, kNumWarps
};

inline const NameList& filterNames() {
    static const NameList n {
        "LP 6", "LP 12", "LP 24", "HP 12", "HP 24", "BP 12", "BP 24", "Notch", "Peak",
        "Ladder 12", "Ladder 24", "Diode Acid", "Grit LP", "Grit HP", "SVF Morph", "Dual Notch",
        "Comb +", "Comb -", "Flange", "Phaser 8", "Vowel", "Talkbox", "Downsample", "Ring Mod"
    };
    return n;
}
enum FilterType : int {
    FtLP6, FtLP12, FtLP24, FtHP12, FtHP24, FtBP12, FtBP24, FtNotch, FtPeak,
    FtLadder12, FtLadder24, FtDiode, FtGritLP, FtGritHP, FtMorph, FtDualNotch,
    FtCombP, FtCombM, FtFlange, FtPhaser8, FtVowel, FtTalkbox, FtDownsample, FtRingMod, kNumFilterTypes
};

inline const NameList& subShapeNames() {
    static const NameList n { "Sine", "Round Tri", "Triangle", "Saw", "Square", "Pulse 25" };
    return n;
}

inline const NameList& noiseNames() {
    static const NameList n { "White", "Pink", "Brown", "Blue", "Violet", "Vinyl", "Tape Hiss", "Crackle",
                              "Wind", "Digital", "Metallic", "Ocean" };
    return n;
}

inline const NameList& routeNames() {
    static const NameList n { "Main Filter", "FX", "Direct Out" };
    return n;
}
enum Route : int { RouteFilter, RouteFx, RouteDirect };

inline const NameList& divisionNames() {
    static const NameList n { "8/1", "4/1", "2/1", "1/1", "1/2.", "1/1T", "1/2", "1/4.", "1/2T", "1/4", "1/8.",
                              "1/4T", "1/8", "1/16.", "1/8T", "1/16", "1/32.", "1/16T", "1/32", "1/32T", "1/64" };
    return n;
}
// Length of a division in quarter-note beats.
inline float divisionBeats(int i) {
    static constexpr std::array<float, 21> b { 32.f, 16.f, 8.f, 4.f, 3.f, 8.f / 3.f, 2.f, 1.5f, 4.f / 3.f, 1.f, 0.75f,
                                               2.f / 3.f, 0.5f, 0.375f, 1.f / 3.f, 0.25f, 0.1875f, 1.f / 6.f, 0.125f,
                                               1.f / 12.f, 0.0625f };
    return b[(size_t) (i < 0 ? 0 : (i > 20 ? 20 : i))];
}

inline const NameList& lfoModeNames() { static const NameList n { "Free", "Trigger", "One-Shot" }; return n; }
enum LfoMode : int { LfoFree, LfoTrigger, LfoOneShot };

inline const NameList& arpModeNames() {
    static const NameList n { "Up", "Down", "Up-Down", "Down-Up", "As Played", "Random", "Chord", "Converge", "Diverge", "Thumb Up" };
    return n;
}
enum ArpMode : int { ArpUp, ArpDown, ArpUpDown, ArpDownUp, ArpPlayed, ArpRandom, ArpChord, ArpConverge, ArpDiverge, ArpThumbUp };

inline const NameList& voiceModeNames() { static const NameList n { "Poly", "Mono", "Legato" }; return n; }
enum VoiceMode : int { VmPoly, VmMono, VmLegato };
inline const NameList& glideModeNames() { static const NameList n { "Always", "Legato Only" }; return n; }

inline const NameList& distModeNames() {
    static const NameList n { "Tube", "Soft Clip", "Hard Clip", "Diode 1", "Diode 2", "Linear Fold", "Sine Fold",
                              "Zero-Square", "Rectify", "Asym", "Tape", "Fuzz", "Sine Shape", "Exciter" };
    return n;
}
// Grinder: what a stage of dirt does. Behind Off the same shapers as distModeNames(), in the same order.
inline const NameList& grindStageNames() {
    static const NameList n = [] { NameList l { "Off" }; for (const auto& m : distModeNames()) l.push_back(m); return l; }();
    return n;
}
inline const NameList& grindFilterNames() { static const NameList n { "Off", "Peak", "Band", "Notch", "Low", "High" }; return n; }
enum GrindFilter : int { GfOff, GfPeak, GfBand, GfNotch, GfLow, GfHigh, kNumGrindFilters };

// Mouth shapes, from closed to open to spread. The formants are in dsp/fx/Mouth.cpp.
inline const NameList& mouthNames() {
    static const NameList n { "M", "OO", "UH", "OH", "AW", "AH", "A", "EH", "IH", "EE", "ER", "TEETH" };
    return n;
}
constexpr int kNumMouths = 12;

// What moves a step pattern: a knob (mouth only), every new note, the time since the note began (over and over, or once), the place in the song.
inline const NameList& stepClockNames() { static const NameList n { "Hits", "Note", "Note Once", "Song" }; return n; }
enum StepClock : int { ScHits, ScNote, ScOnce, ScSong };
inline const NameList& mouthClockNames() { static const NameList n { "Position", "Hits", "Note", "Note Once", "Song" }; return n; }
// The first hit after so many bars of four beats takes the first step again.
inline const NameList& restartNames() { static const NameList n { "Never", "1 Bar", "2 Bars", "4 Bars", "8 Bars" }; return n; }
constexpr int kNumRestarts = 5;
constexpr double restartBeats(int i) { return i <= 0 ? 0.0 : 4.0 * (double) (1 << (i - 1)); }

// What is struck: how its partials lie, how they die away and how it is heard. docs/KEYS.md
inline const NameList& strikeNames() { static const NameList n { "String", "Tine", "Reed", "Pluck" }; return n; }
enum StrikeType : int { SkString, SkTine, SkReed, SkPluck };

inline const NameList& distFilterNames() { static const NameList n { "Off", "Pre", "Post" }; return n; }
inline const NameList& phaserStageNames() { static const NameList n { "2", "4", "6", "8", "12" }; return n; }
inline const NameList& delayModeNames() { static const NameList n { "Stereo", "Ping-Pong", "Cross", "Tape" }; return n; }
inline const NameList& reverbTypeNames() { static const NameList n { "Plate", "Hall", "Room", "Shimmer" }; return n; }
inline const NameList& eqLowNames() { static const NameList n { "Low Shelf", "Peak", "High Pass" }; return n; }
inline const NameList& eqHighNames() { static const NameList n { "High Shelf", "Peak", "Low Pass" }; return n; }
inline const NameList& tremModeNames() { static const NameList n { "Tremolo", "Auto-Pan", "Trance Gate" }; return n; }
inline const NameList& shiftModeNames() { static const NameList n { "Freq Shift", "Ring Mod" }; return n; }

inline const NameList& categoryNames() {
    static const NameList n { "Bass", "Lead", "Synth", "Pad", "Arp", "FX", "User" };
    return n;
}

} // namespace ichor
