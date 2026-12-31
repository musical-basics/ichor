// Turns sound into wavetables. Nothing here belongs on the audio thread.
#pragma once
#include "Wavetable.h"
#include "core/Patch.h"
#include "core/TableData.h"

namespace ichor {

// The playable form of a patch's own table.
std::shared_ptr<const Wavetable> buildTable(const TableData&);
std::shared_ptr<const Wavetable> sharedTable(const std::shared_ptr<const TableData>&);      // the same, built once for as long as somebody in this program uses it. Not on the audio thread

struct SliceSettings {
    double sampleRate = 48000;
    double hz = 0;                             // fundamental of the sound; 0: find it
    double from = 0, to = 0;                   // seconds; to = 0: up to the end
    int frames = 64;                           // spread evenly over that stretch
};
// The fundamental in Hz, 20 to 1000, also where it is weak or missing; 0 if there is none. near > 0: only within a semitone of it.
double findPitch(const float* mono, int n, double sampleRate, double near = 0);

// Reads one cycle per frame out of a pitched sound. Frames keep a common phase, so that moving between them does not cancel.
// Not valid() if the sound is silent, too short or has no pitch.
TableData sliceTable(const float* mono, int n, const SliceSettings&);

struct BounceSettings {
    int note = 29;                             // lower notes keep more harmonics
    double bpm = 145, beats = 1, skip = 0;     // skip: beats to wait before the first frame
    int frames = 64;
    float velocity = 0.8f, wheel = 0;
    bool withSub = false;                      // the sub belongs under the growl, not into its table
};
// Plays the patch through a private engine and slices what comes out, effects included. Not valid() if nothing sounds.
// octave: 0, -1 or -2, the octave setting of an oscillator that plays the table at the old pitch. Below 0 when something in the
// patch sounds or modulates below the note, which makes the cycle two or four note periods long.
TableData bounceTable(const Patch&, const BounceSettings&, int* octave = nullptr);

} // namespace ichor
