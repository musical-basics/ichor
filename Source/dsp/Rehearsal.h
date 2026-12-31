// Code and tables that a program uses for the first time cost many times what they cost later, most of all in a host that runs in Intel mode, where every new page has to be
// fetched translated. A sound is therefore played for a few blocks by an engine that nobody hears, before the one that is heard takes it over. That engine shares nothing
// with the others but code and factory wavetables, so it cannot change a sample of theirs.
#pragma once
#include "Engine.h"

namespace ichor {

class Rehearsal {
public:
    void play(const Patch&, double sampleRate);        // any thread that may wait: a few milliseconds
private:
    std::mutex oneAtATime;
    std::unique_ptr<Engine> engine;
    double rate = 0;
};

} // namespace ichor
