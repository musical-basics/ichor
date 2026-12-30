// What the display of the Mouth needs to know. p points at &values[P::fx(P::FxMouth, 0)], PLAIN values.
#pragma once
#include "Fx.h"

namespace ichor {

struct MouthPlace { int from = 0, to = 0; float blend = 1; };          // slots 0..7; blend 1: arrived at `to`
MouthPlace mouthPlace(const float* p, const Transport&);
float mouthDb(const float* p, const MouthPlace&, float hz, double sampleRate);      // DRIVE and MIX left out

} // namespace ichor
