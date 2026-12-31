// A complete sound. Serialised as readable line-based text; factory presets,
// user presets and the host session state all use this one format.
// See docs/PATCH_FORMAT.md.
#pragma once
#include "Params.h"
#include "TableData.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace ichor {

// value = amount(slot param) * source * aux, added to the destination in normalised space
struct ModRoute {
    int source = SrcNone;
    int dest = -1;            // parameter index
    int aux = SrcNone;        // optional multiplier source (e.g. mod wheel scales an LFO)
    bool bipolar = false;     // remap a 0..1 source to -1..1
    bool active() const { return source != SrcNone && dest >= 0; }
    bool operator==(const ModRoute&) const = default;
};

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfloat-equal"      // exact comparison is what "same patch" means
#endif
// Breakpoint LFO shape. x ascending 0..1, first x == 0, last x == 1. y 0..1.
// c bends the segment that STARTS at this point: -1..1, 0 = straight,
// > 0 = slow start / fast finish, < 0 = fast start / slow finish.
// Two points may share an x for a hard step.
struct ShapePoint { float x = 0, y = 0, c = 0; bool operator==(const ShapePoint&) const = default; };
constexpr int kMaxShapePoints = 64;
struct LfoShape {
    std::vector<ShapePoint> pts { { 0, 0, 0 }, { 0.5f, 1, 0 }, { 1, 0, 0 } };   // triangle
    bool operator==(const LfoShape&) const = default;
    static LfoShape named(std::string_view name);   // sine, triangle, sawup, sawdown, square, pulse25, sidechain, stairs4, stairs8, trance, random8, random16
    static const NameList& names();
};

// Baked shape for the audio thread.
struct LfoTable {
    static constexpr int kSize = 1024;
    std::array<float, kSize + 1> v {};
    void bake(const LfoShape&);
    float at(float phase01) const {
        phase01 = phase01 < 0 ? 0 : (phase01 > 1 ? 1 : phase01);
        const float x = phase01 * kSize;
        const int i = (int) x >= kSize ? kSize - 1 : (int) x;
        return v[(size_t) i] + (v[(size_t) i + 1] - v[(size_t) i]) * (x - (float) i);
    }
};
float shapeEval(const LfoShape&, float phase01);   // exact, for the UI

struct ArpStep {
    bool on = true;
    bool tie = false;      // hold into the next step instead of retriggering
    float vel = 1.f;       // 0..1
    int semis = 0;         // -24..24
    bool operator==(const ArpStep&) const = default;
};

// A drawn row of values. slide: the value is reached gliding from the one before it.
struct StepLane {
    std::array<float, kLaneSteps> v {};
    std::array<bool, kLaneSteps> slide {};
    StepLane() { for (size_t i = 0; i < v.size(); ++i) v[i] = i % 2 == 0 ? 1.f - 0.25f * (float) (i / 2 % 4) : 0.f; }     // 1 0 .75 0 .5 0 .25 0
    bool operator==(const StepLane&) const = default;
};

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

struct Patch {
    int sound = kSound;                                  // see Params.h
    std::string name = "Init", category = "User", author, description;
    std::array<float, kNumParams> values {};             // PLAIN values
    std::array<ModRoute, kNumModSlots> routes {};
    std::array<LfoShape, kNumLfo> lfoShapes {};
    std::array<std::string, kNumMacro> macroNames {};
    std::array<ArpStep, kArpSteps> arpSteps {};
    std::array<StepLane, kNumStepLanes> stepLanes {};
    std::array<int, P::kNumFx> fxOrder {};
    std::array<std::shared_ptr<const TableData>, kNumOsc> tables {};       // the sound's own wavetables, played by an oscillator whose OWN is on; never modified, only replaced

    Patch();                                             // == init(): defaults, playable saw patch
    std::string toText() const;                          // writes only non-default lines
    // Starts from Init, applies every line. On error returns false and describes
    // EVERY bad line in *errors; the valid lines are still applied.
    bool fromText(std::string_view text, std::string* errors = nullptr);
private:
    void placeShapers(const std::array<bool, P::kNumFx>& named);
};

} // namespace ichor
