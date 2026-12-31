#pragma once
#include "PresetManager.h"
#include "dsp/Engine.h"
#include "dsp/Rehearsal.h"
#include <juce_audio_utils/juce_audio_utils.h>

// Host-visible parameter backed directly by the engine's normalised value.
class IchorParam final : public juce::RangedAudioParameter {
public:
    IchorParam(ichor::Engine&, int index);
    const int index;
    float getValue() const override { return engine.getParamNorm(index); }
    void setValue(float v) override { engine.setParamNorm(index, v); }
    float getDefaultValue() const override { return ichor::defaultNorm(index); }
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
    int getNumSteps() const override;
    bool isDiscrete() const override { return ichor::paramDef(index).stepped(); }
    bool isBoolean() const override { return ichor::paramDef(index).curve == ichor::Curve::Bool; }
    juce::String getText(float v, int maxLen) const override;
    float getValueForText(const juce::String&) const override;
    float plain() const { return ichor::toPlain(index, getValue()); }
private:
    ichor::Engine& engine;
    juce::NormalisableRange<float> range;
};

class IchorProcessor final : public juce::AudioProcessor, private juce::Timer {
public:
    IchorProcessor();
    ~IchorProcessor() override;

    // ---- for the UI (message thread) ----
    IchorParam& param(int index) { return *params[(size_t) index]; }
    ichor::Engine& synth() { return engine; }
    juce::MidiKeyboardState& keyboard() { return keys; }
    void uiPitchBend(float v) { bendFromUi.store(v); }           // -1..1, on-screen wheels
    void uiModWheel(float v) { wheelFromUi.store(v); }           // 0..1
    PresetManager& presets() { return presetManager; }

    // Structural (non-parameter) state. Every setter updates the engine and fires structureChanged.
    ichor::ModRoute route(int slot) const { return patch.routes[(size_t) slot]; }
    void setRoute(int slot, const ichor::ModRoute&);
    // Reuses the slot that already links source -> dest, else the first free one. Returns -1 if the matrix is full.
    int addRoute(int source, int dest, float amount, bool bipolar = false);
    void clearRoute(int slot);                                   // also zeroes its amount
    std::vector<int> routesTo(int dest) const;
    std::vector<int> routesFrom(int source) const;       // as source or as "scale by"
    // Copies, made under the lock: a host may restore a session on its own thread while the UI reads.
    ichor::LfoShape lfoShape(int i) const { const juce::ScopedLock l(patchLock); return patch.lfoShapes[(size_t) i]; }
    void setLfoShape(int i, const ichor::LfoShape&);
    juce::String macroName(int i) const { const juce::ScopedLock l(patchLock); return juce::String::fromUTF8(patch.macroNames[(size_t) i].c_str()); }
    void setMacroName(int i, const juce::String&);
    ichor::ArpStep arpStep(int i) const { return patch.arpSteps[(size_t) i]; }
    void setArpStep(int i, const ichor::ArpStep&);
    ichor::StepLane stepLane(int i) const { const juce::ScopedLock l(patchLock); return patch.stepLanes[(size_t) i]; }
    void setStepLane(int i, const ichor::StepLane&);
    std::shared_ptr<const ichor::TableData> ownTable(int osc) const { const juce::ScopedLock l(patchLock); return patch.tables[(size_t) osc]; }     // null if the sound has none there
    const std::array<int, ichor::P::kNumFx>& fxOrder() const { return patch.fxOrder; }
    void moveFx(int unit, int newPosition);
    int soundVersion() const { const juce::ScopedLock l(patchLock); return patch.sound; }          // Patch::sound
    juce::ChangeBroadcaster structureChanged;                    // async, message thread
    // Goes up with every structural change, at once: structureChanged arrives later, and a repaint can come in between.
    uint32_t structureRevision() const { return revision.load(std::memory_order_acquire); }

    ichor::Patch capture() const;                                // full current sound (thread-safe)
    void apply(const ichor::Patch&);                             // load a sound (any non-audio thread)
    void setParamPlain(int index, float plain);                  // with host gesture

    // ---- AudioProcessor ----
    void prepareToPlay(double, int) override;
    void releaseResources() override {}
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Ichor"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

private:
    void timerCallback() override;
    void structureEdited();

    ichor::Engine engine;
    juce::SharedResourcePointer<ichor::Rehearsal> rehearsal;     // one for all Ichors in a host
    std::array<IchorParam*, ichor::kNumParams> params {};
    juce::CriticalSection patchLock;                             // guards patch between message and host threads
    std::atomic<uint32_t> revision { 1 };
    ichor::Patch patch;                                          // structure + metadata; values are read from params
    PresetManager presetManager;
    juce::MidiKeyboardState keys;
    ichor::EventList midiIn;
    juce::AudioBuffer<float> scratch;
    juce::ThreadPool tableBuilder { juce::ThreadPoolOptions {}.withThreadName("Ichor tables").withNumberOfThreads(1) };
    double fallbackPpq = 0;
    static constexpr float kNoWheel = -100.f;
    std::atomic<float> bendFromUi { kNoWheel }, wheelFromUi { kNoWheel };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IchorProcessor)
};
