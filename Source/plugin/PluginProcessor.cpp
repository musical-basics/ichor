#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace ichor;

IchorParam::IchorParam(Engine& e, int i)
    : RangedAudioParameter(juce::ParameterID(paramDef(i).id, paramGeneration(i)), paramDef(i).name), index(i), engine(e),
      range(paramDef(i).min, paramDef(i).max,
            [i](float, float, float n) { return toPlain(i, n); },
            [i](float, float, float v) { return toNorm(i, v); },
            [i](float, float, float v) { return toPlain(i, toNorm(i, v)); }) {}

int IchorParam::getNumSteps() const {
    const auto& d = paramDef(index);
    return d.curve == Curve::Bool ? 2 : (d.stepped() ? (int) (d.max - d.min) + 1 : juce::AudioProcessor::getDefaultNumParameterSteps());
}
juce::String IchorParam::getText(float v, int maxLen) const {
    const juce::String s(formatValue(index, toPlain(index, v)));
    return maxLen > 0 ? s.substring(0, maxLen) : s;
}
float IchorParam::getValueForText(const juce::String& t) const {
    const auto v = parseValue(index, t.toStdString());
    return v ? toNorm(index, *v) : getValue();
}

IchorProcessor::IchorProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)), presetManager(*this) {
    std::unique_ptr<juce::AudioProcessorParameterGroup> group;
    std::string section;
    for (int i = 0; i < kNumParams; ++i) {
        const auto& d = paramDef(i);
        if (d.section != section) {
            if (group) addParameterGroup(std::move(group));
            section = d.section;
            group = std::make_unique<juce::AudioProcessorParameterGroup>(section, section, " | ");
        }
        auto p = std::make_unique<IchorParam>(engine, i);
        params[(size_t) i] = p.get();
        group->addChild(std::move(p));
    }
    addParameterGroup(std::move(group));
    startTimer(40);
}

IchorProcessor::~IchorProcessor() { stopTimer(); tableBuilder.removeAllJobs(true, 4000); }

// Automating a wavetable choice can ask for a table that isn't built yet; build it off the audio thread.
void IchorProcessor::timerCallback() {
    if (tableBuilder.getNumJobs() == 0) tableBuilder.addJob([] { WavetableBank::instance().buildWanted(); });
}

bool IchorProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}

void IchorProcessor::prepareToPlay(double sampleRate, int maxBlock) {
    scratch.setSize(2, juce::jmax(maxBlock, 64), false, false, true);
    engine.prepare(sampleRate);
    if (! isNonRealtime()) rehearsal->play(capture(), sampleRate);
    fallbackPpq = 0;
}

void IchorProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    keys.processNextMidiBuffer(midi, 0, total, true);

    Transport t;
    t.ppq = fallbackPpq;
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition()) {
            if (const auto b = pos->getBpm(); b && *b > 0) t.bpm = *b;
            t.playing = pos->getIsPlaying();
            if (const auto q = pos->getPpqPosition(); q && t.playing) t.ppq = *q;
            if (const auto l = pos->getLoopPoints(); l && pos->getIsLooping() && l->ppqEnd > l->ppqStart && t.ppq < l->ppqEnd) { t.loopTo = l->ppqEnd; t.loopLength = l->ppqEnd - l->ppqStart; }
        }
    fallbackPpq = t.ppq + total * t.bpm / (60.0 * getSampleRate());
    engine.setOffline(isNonRealtime());

    auto next = midi.cbegin();
    // Hosts may exceed the prepared block size; work in chunks that fit the scratch buffer.
    for (int start = 0; start < total;) {
        const int n = juce::jmin(total - start, scratch.getNumSamples());
        midiIn.clear();
        if (const float b = bendFromUi.exchange(kNoWheel); b > kNoWheel * 0.5f) midiIn.push({ 0, NoteEvent::PitchBend, 0, b });
        if (const float w = wheelFromUi.exchange(kNoWheel); w > kNoWheel * 0.5f) midiIn.push({ 0, NoteEvent::ModWheel, 0, w });
        for (; next != midi.cend(); ++next) {
            const auto meta = *next;
            const int at = juce::jlimit(0, total - 1, meta.samplePosition) - start;
            if (at >= n) break;
            const auto m = meta.getMessage();
            NoteEvent e; e.offset = juce::jmax(0, at);
            if (m.isNoteOn()) { e.type = NoteEvent::On; e.note = m.getNoteNumber(); e.value = m.getFloatVelocity(); }
            else if (m.isNoteOff()) { e.type = NoteEvent::Off; e.note = m.getNoteNumber(); }
            else if (m.isAllNotesOff() || m.isAllSoundOff()) e.type = NoteEvent::AllOff;
            else if (m.isPitchWheel()) { e.type = NoteEvent::PitchBend; const int w = m.getPitchWheelValue() - 8192; e.value = (float) w / (w > 0 ? 8191.f : 8192.f); }
            else if (m.isControllerOfType(1)) { e.type = NoteEvent::ModWheel; e.value = (float) m.getControllerValue() / 127.f; }
            else if (m.isControllerOfType(64)) { e.type = NoteEvent::Sustain; e.value = m.getControllerValue() >= 64 ? 1.f : 0.f; }
            else if (m.isChannelPressure()) { e.type = NoteEvent::Aftertouch; e.value = (float) m.getChannelPressureValue() / 127.f; }
            else continue;
            midiIn.push(e);
        }
        Transport chunk = t;
        chunk.ppq += start * t.bpm / (60.0 * getSampleRate());
        engine.process(scratch.getWritePointer(0), scratch.getWritePointer(1), n, midiIn, chunk);
        if (buffer.getNumChannels() >= 2) {
            buffer.copyFrom(0, start, scratch, 0, 0, n);
            buffer.copyFrom(1, start, scratch, 1, 0, n);
        }
        else if (buffer.getNumChannels() == 1) {
            buffer.copyFrom(0, start, scratch.getReadPointer(0), n, 0.5f);
            buffer.addFrom(0, start, scratch, 1, 0, n, 0.5f);
        }
        start += n;
    }
    midi.clear();
}

// ---- structure edits ----
void IchorProcessor::structureEdited() {
    revision.fetch_add(1, std::memory_order_release);
    engine.setStructure(capture());
    structureChanged.sendChangeMessage();
    updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
}
void IchorProcessor::setRoute(int slot, const ModRoute& r) { { const juce::ScopedLock l(patchLock); patch.routes[(size_t) slot] = r; } structureEdited(); }
int IchorProcessor::addRoute(int source, int dest, float amount, bool bipolar) {
    if (source == SrcNone || dest < 0 || ! paramDef(dest).modulatable) return -1;
    int slot = -1;
    for (int i = 0; i < kNumModSlots && slot < 0; ++i) if (patch.routes[(size_t) i].source == source && patch.routes[(size_t) i].dest == dest) slot = i;
    for (int i = 0; i < kNumModSlots && slot < 0; ++i) if (! patch.routes[(size_t) i].active()) slot = i;
    if (slot < 0) return -1;
    setParamPlain(P::amt(slot), amount);
    setRoute(slot, { source, dest, patch.routes[(size_t) slot].aux, bipolar });
    return slot;
}
void IchorProcessor::clearRoute(int slot) { setRoute(slot, {}); setParamPlain(P::amt(slot), 0); }
std::vector<int> IchorProcessor::routesTo(int dest) const {
    std::vector<int> r; for (int i = 0; i < kNumModSlots; ++i) if (patch.routes[(size_t) i].active() && patch.routes[(size_t) i].dest == dest) r.push_back(i); return r;
}
std::vector<int> IchorProcessor::routesFrom(int source) const {
    std::vector<int> r; for (int i = 0; i < kNumModSlots; ++i) if (const auto& q = patch.routes[(size_t) i]; q.active() && (q.source == source || q.aux == source)) r.push_back(i); return r;
}
void IchorProcessor::setLfoShape(int i, const LfoShape& s) { { const juce::ScopedLock l(patchLock); patch.lfoShapes[(size_t) i] = s; } structureEdited(); }
void IchorProcessor::setMacroName(int i, const juce::String& n) { { const juce::ScopedLock l(patchLock); patch.macroNames[(size_t) i] = n.toStdString(); } structureEdited(); }
void IchorProcessor::setArpStep(int i, const ArpStep& s) { { const juce::ScopedLock l(patchLock); patch.arpSteps[(size_t) i] = s; } structureEdited(); }
void IchorProcessor::setStepLane(int i, const StepLane& s) { { const juce::ScopedLock l(patchLock); patch.stepLanes[(size_t) i] = s; } structureEdited(); }
void IchorProcessor::moveFx(int unit, int pos) {
    {
        const juce::ScopedLock l(patchLock);
        std::vector<int> o(patch.fxOrder.begin(), patch.fxOrder.end());
        o.erase(std::find(o.begin(), o.end(), unit));
        o.insert(o.begin() + juce::jlimit(0, (int) o.size(), pos), unit);
        std::copy(o.begin(), o.end(), patch.fxOrder.begin());
    }
    structureEdited();
}

void IchorProcessor::setParamPlain(int i, float v) {
    auto& p = param(i);
    p.beginChangeGesture(); p.setValueNotifyingHost(toNorm(i, v)); p.endChangeGesture();
}

Patch IchorProcessor::capture() const {
    const juce::ScopedLock l(patchLock);
    Patch p = patch;
    for (int i = 0; i < kNumParams; ++i) p.values[(size_t) i] = params[(size_t) i]->plain();
    return p;
}

void IchorProcessor::apply(const Patch& p) {
    { const juce::ScopedLock l(patchLock); patch = p; }
    revision.fetch_add(1, std::memory_order_release);
    if (! isNonRealtime()) rehearsal->play(p, getSampleRate());          // before the host asks for sound: prepareToPlay does it
    engine.loadPatch(p);
    for (int i = 0; i < kNumParams; ++i) params[(size_t) i]->sendValueChangedMessageToListeners(params[(size_t) i]->getValue());
    structureChanged.sendChangeMessage();
}

void IchorProcessor::getStateInformation(juce::MemoryBlock& out) {
    const auto text = capture().toText();
    out.replaceAll(text.data(), text.size());
}
void IchorProcessor::setStateInformation(const void* data, int size) {
    Patch p;
    const std::string_view text((const char*) data, (size_t) juce::jmax(0, size));
    if (text.substr(0, 5) != "ichor") return;             // not our state: keep the current sound
    p.fromText(text);                                     // unknown lines from newer versions are skipped
    apply(p);
    presetManager.stateRestored(juce::String::fromUTF8(p.name.c_str()));
}

juce::AudioProcessorEditor* IchorProcessor::createEditor() { return new IchorEditor(*this); }

#if ! ICHOR_SHOTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new IchorProcessor(); }
#endif
