#include "Rehearsal.h"

namespace ichor {

void Rehearsal::play(const Patch& p, double sampleRate) {
    if (! (sampleRate > 0)) return;
    const std::lock_guard<std::mutex> lock(oneAtATime);
    if (engine == nullptr) engine = std::make_unique<Engine>();
    if (sampleRate != rate) { engine->prepare(sampleRate); rate = sampleRate; }
    engine->loadPatch(p);

    // What the first blocks of a song can hold: a note on the first sample, one in the middle of a block, the end of a note.
    constexpr int N = 4 * kCtl;
    float L[N], R[N];
    Transport t; t.playing = true;
    const NoteEvent script[] { { 0, NoteEvent::On, 36, 0.9f }, { 5, NoteEvent::On, 55, 0.6f }, { 0, NoteEvent::Off, 36, 0 } };
    for (const auto& e : script) {
        EventList midi; midi.push(e);
        engine->process(L, R, N, midi, t);
        t.ppq += N * t.bpm / (60 * sampleRate);
    }
}

} // namespace ichor
