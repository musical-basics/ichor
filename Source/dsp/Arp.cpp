#include "Arp.h"
#include <limits>

namespace ichor {
namespace {

constexpr double kTicksPerBeat = 48;   // every division is a whole number of these, so grid times carry no float error
constexpr double kEps = 1e-3;          // samples; keeps rounding in the host's ppq from pushing a step one sample late
constexpr double kLateSec = 0.020;
constexpr int64_t kNever = std::numeric_limits<int64_t>::max();

int64_t floorMod(int64_t a, int64_t b) { const int64_t r = a % b; return r < 0 ? r + b : r; }
int64_t floorDiv(int64_t a, int64_t b) { return (a - floorMod(a, b)) / b; }
float clean(float v, float lo, float hi) { return v >= lo ? std::min(v, hi) : lo; }   // NaN -> lo
bool isKey(int n) { return n >= 0 && n < 128; }

} // namespace

void Arpeggiator::prepare(double sampleRate) {
    sr = sampleRate > 0 ? sampleRate : 44100;
    reset();
}

// Forgets everything without sending Offs: the voice engine is reset alongside.
void Arpeggiator::reset() {
    clearKeys();
    soundN = 0; joinN = 0; passLeft = 0;
    step = -1; active = false; hostClock = false;
    pos = 0; bps = 120.0 / 60.0 / sr; prevLen = 0;
    nextK = 0; orderPos = 0; lastStepAt = -(int64_t { 1 } << 60);
    strikeValid = strikeOpen = tieMuted = false;
    lastRandom = -1;
    rng = Rng {};
}

void Arpeggiator::readConfig(const float* p, const std::array<ArpStep, kArpSteps>& steps) {
    cfg.mode = asInt(clean(p[P::ArpModeP], 0, (float) ArpThumbUp));
    cfg.gate = clean(p[P::ArpGate], 0.02f, 1.5f);
    cfg.octaves = asInt(clean(p[P::ArpOctaves], 1, 4));
    // 0.5 puts the off-beat at 2/3 of the pair (triplet), the 0.75 maximum at 3/4 (dotted)
    cfg.swing = clean(p[P::ArpSwing], 0, 0.75f) * (2.0 / 3.0);
    cfg.latch = asBool(p[P::ArpLatch]);
    cfg.pattern = asBool(p[P::ArpPattern]);
    cfg.length = asInt(clean(p[P::ArpLength], 1, (float) kArpSteps));
    cfg.velAmt = clean(p[P::ArpVelAmt], 0, 1);
    cfg.chance = clean(p[P::ArpChance], 0, 1);
    cfg.transpose = asInt(clean(p[P::ArpTranspose], -24, 24));
    cfg.steps = steps;
}

// ---- keys ----

bool Arpeggiator::addKey(int n, float v) {
    const auto i = (size_t) n;
    if (! down[i]) { down[i] = true; ++numDown; }
    vel[i] = std::min(v, 1.f);
    if (inChord[i]) return false;
    inChord[i] = true;
    chord[(size_t) chordN++] = (uint8_t) n;
    return true;
}

void Arpeggiator::removeFromChord(int n) {
    if (! inChord[(size_t) n]) return;
    inChord[(size_t) n] = false;
    const auto end = chord.begin() + chordN, it = std::find(chord.begin(), end, (uint8_t) n);
    std::copy(it + 1, end, it);
    --chordN;
}

void Arpeggiator::releaseKey(int n, bool keepInChord) {
    if (down[(size_t) n]) { down[(size_t) n] = false; --numDown; }
    if (! keepInChord) removeFromChord(n);
}

void Arpeggiator::clearKeys() {
    down.fill(false); inChord.fill(false);
    numDown = chordN = 0;
}

void Arpeggiator::goIdle(int s, EventList& out) {
    endAll(s, out);
    step = -1; strikeValid = false; joinN = 0;
}

// ---- sounding notes ----
// Invariant while the arp runs: out.n + soundN <= kCap, so there is always room for every pending Off.

int Arpeggiator::findSound(int pitch) const {
    for (int i = 0; i < soundN; ++i) if (sound[(size_t) i].pitch == pitch) return i;
    return -1;
}

int64_t Arpeggiator::offAt(const Sound& x) const {
    return x.open ? kNever : std::max((int64_t) x.earliest, (int64_t) std::ceil(x.left / bps - kEps));
}

void Arpeggiator::endSound(int i, int s, EventList& out) {
    out.push({ s, NoteEvent::Off, sound[(size_t) i].pitch, 0.f });
    sound[(size_t) i] = sound[(size_t) --soundN];
}

void Arpeggiator::endAll(int s, EventList& out) { while (soundN > 0) endSound(soundN - 1, s, out); }

void Arpeggiator::endDue(int s, EventList& out) {
    for (int i = soundN; --i >= 0;) if (offAt(sound[(size_t) i]) <= s) endSound(i, s, out);
}

void Arpeggiator::startSound(int key, int pitch, float stepVel, double left, bool open, int s, EventList& out) {
    if (out.n + 2 + soundN + passLeft > EventList::kCap) return;    // its own Off needs a slot too
    const float v = vel[(size_t) key];
    // never 0: anything downstream that follows MIDI would read that as a note-off
    const float blended = std::max(lerp(v, v * stepVel, cfg.velAmt), 1.f / 127.f);
    out.push({ s, NoteEvent::On, pitch, blended });
    sound[(size_t) soundN++] = { pitch, key, left, s + 1, open };
}

// ---- clock ----

double Arpeggiator::timeOf(int64_t k) const {
    return ((double) k + ((k & 1) ? cfg.swing : 0.0)) * ticks / kTicksPerBeat;
}

int64_t Arpeggiator::sampleOf(int64_t k) const {
    return (int64_t) std::clamp(std::ceil((timeOf(k) - pos) / bps - kEps), -1e15, 1e15);
}

int64_t Arpeggiator::firstStepFrom(int s) const {
    auto k = (int64_t) std::floor((pos + s * bps) * kTicksPerBeat / ticks) - 1;
    while (sampleOf(k) < s) ++k;
    return k;
}

// How many samples after its grid time step k may still be played.
double Arpeggiator::lateLimit(int64_t k, double limit) const {
    return std::min(limit, 0.5 * (timeOf(k + 1) - timeOf(k)) / bps);
}

// After the host position moved: next step on the new grid, or the one just missed if it has not sounded yet.
void Arpeggiator::relocate(double lateSamples) {
    nextK = firstStepFrom(0);
    if (sampleOf(nextK) == 0) return;
    const double late = (pos - timeOf(nextK - 1)) / bps;
    const double quarterStep = 0.25 * ticks / kTicksPerBeat / bps;
    // A loop that wraps inside a block has usually played this step already, under its pre-wrap index.
    if (late <= lateLimit(nextK - 1, lateSamples) && (double) -lastStepAt > late + quarterStep) --nextK;
}

void Arpeggiator::updateClock(const Transport& t, int newTicks, bool first) {
    const double bpm = std::isfinite(t.bpm) ? std::clamp(t.bpm, 1.0, 9999.0) : 120.0;
    const double newBps = bpm / 60.0 / sr;
    const bool host = t.playing && std::isfinite(t.ppq) && std::abs(t.ppq) < 1e9;
    const bool wasHost = hostClock, sameGrid = ticks == newTicks;
    const double expected = first ? 0.0 : pos + prevLen * bps;      // when the host stops we simply carry on from here
    // A tempo change inside the last block also moves ppq off the prediction. That is not a jump.
    const double drift = std::min(prevLen * std::abs(newBps - bps) + 64 * newBps, 0.25 * newTicks / kTicksPerBeat);

    pos = host ? t.ppq : expected;
    bps = newBps; ticks = newTicks; hostClock = host;
    if (first || chordN == 0) return;

    if (host && ! wasHost) {
        orderPos = 0; tieMuted = false;
        relocate(kLateSec * sr);
    } else if (! sameGrid) {
        nextK = firstStepFrom(0);
    } else if (host && std::abs(pos - expected) > drift) {
        const int64_t before = strikesBefore(nextK);
        relocate(std::max(kLateSec * sr, (double) prevLen));
        orderPos += strikesBefore(nextK) - before;                  // same song position, same note
    }
}

// A tie step that follows a tie step extends that note.
bool Arpeggiator::isContinuation(int idx) const {
    const auto& a = cfg.steps[(size_t) (idx > 0 ? idx - 1 : cfg.length - 1)];
    const auto& b = cfg.steps[(size_t) idx];
    return a.on && a.tie && b.on && b.tie;
}

// Steps before k that move the note order on.
int64_t Arpeggiator::strikesBefore(int64_t k) const {
    if (! cfg.pattern) return k;
    int perCycle = 0, partial = 0;
    const int idx = (int) floorMod(k, cfg.length);
    for (int i = 0; i < cfg.length; ++i) {
        const int hit = cfg.steps[(size_t) i].on && ! isContinuation(i);
        perCycle += hit;
        if (i < idx) partial += hit;
    }
    return floorDiv(k, cfg.length) * perCycle + partial;
}

// First key of a new chord.
void Arpeggiator::restart(int s, EventList& out) {
    orderPos = 0; tieMuted = strikeValid = false; joinN = 0;
    if (! hostClock) {
        endAll(s, out);
        pos = -s * bps; nextK = 0;
        return;
    }
    nextK = firstStepFrom(s);
    if (sampleOf(nextK) == s) return;
    const double late = s - (timeOf(nextK - 1) - pos) / bps;
    if (late <= lateLimit(nextK - 1, kLateSec * sr)) { --nextK; endAll(s, out); }
}

// ---- steps ----

float Arpeggiator::drawFor(int64_t k, uint32_t what) const { return (float) (hash32((uint32_t) (k * ticks), (uint32_t) ((k * ticks) >> 32) ^ what) >> 8) / 16777216.f; }

int Arpeggiator::chooseKeys(std::array<uint8_t, 128>& keys, int& octave, int64_t k) {
    std::array<uint8_t, 128> asc;
    int m = 0;
    for (int n = 0; n < 128; ++n) if (inChord[(size_t) n]) asc[(size_t) m++] = (uint8_t) n;

    if (cfg.mode == ArpRandom) {
        const int total = m * cfg.octaves;
        auto pitchAt = [&](int i) { return asc[(size_t) (i % m)] + 12 * (i / m); };
        auto allowed = [&](int i) { return m == 1 || pitchAt(i) != lastRandom; };
        int count = 0, pick = 0;
        if (repeatable && hostClock) {                   // No memory of the last note here, or a section would play other notes than the whole song: every second step
            const auto free = [&](int64_t at) { return std::min((int) (drawFor(at, 2) * (float) total), total - 1); };        // draws freely, the ones between avoid both neighbours.
            pick = free(k);
            if (m == 2 && total == 2) pick = (int) (k & 1);
            else if (m > 1 && (k & 1)) {
                const int before = pitchAt(free(k - 1)), after = pitchAt(free(k + 1)); const auto fits = [&](int i) { return pitchAt(i) != before && pitchAt(i) != after; };
                for (int i = 0; i < total; ++i) count += fits(i);
                int nth = std::min((int) (drawFor(k, 2) * (float) count), count - 1);
                for (int i = 0; i < total; ++i) if (fits(i) && nth-- == 0) { pick = i; break; }
            }
        } else {
            for (int i = 0; i < total; ++i) count += allowed(i);
            int nth = std::min((int) (rng.uni() * (float) count), count - 1);
            for (int i = 0; i < total; ++i) if (allowed(i) && nth-- == 0) { pick = i; break; }
        }
        lastRandom = pitchAt(pick);
        octave = pick / m;
        keys[0] = asc[(size_t) (pick % m)];
        return 1;
    }

    int cycle = m;
    if (cfg.mode == ArpChord) cycle = 1;
    else if (cfg.mode == ArpUpDown || cfg.mode == ArpDownUp || cfg.mode == ArpThumbUp) cycle = std::max(1, 2 * m - 2);

    const int at = (int) floorMod(orderPos, cycle * cfg.octaves);
    orderPos = at;                     // keep it small so adding a key does not throw the position around
    octave = at / cycle;
    const int i = at % cycle;
    if (cfg.mode == ArpChord) { std::copy(asc.begin(), asc.begin() + m, keys.begin()); return m; }

    auto converge = [m](int j) { return (j & 1) ? m - 1 - j / 2 : j / 2; };
    int idx = i;
    switch (cfg.mode) {
        case ArpDown:     idx = m - 1 - i; break;
        case ArpUpDown:   idx = i < m ? i : 2 * m - 2 - i; break;
        case ArpDownUp:   idx = i < m ? m - 1 - i : i - m + 1; break;
        case ArpConverge: idx = converge(i); break;
        case ArpDiverge:  idx = converge(m - 1 - i); break;
        case ArpThumbUp:  idx = (i & 1) ? (i + 1) / 2 : 0; break;
        default: break;
    }
    keys[0] = cfg.mode == ArpPlayed ? chord[(size_t) idx] : asc[(size_t) idx];
    return 1;
}

void Arpeggiator::fire(int s, EventList& out) {
    while (sampleOf(nextK + 1) <= s) {              // more than one overdue: only the latest is worth playing
        orderPos += strikesBefore(nextK + 1) - strikesBefore(nextK);
        ++nextK;
    }
    const int64_t k = nextK++;
    const int idx = (int) floorMod(k, cfg.length);
    step = idx; lastStepAt = s; strikeValid = false;

    const double begin = sampleOf(k) < s - 1 ? s * bps : timeOf(k) - pos;       // a late step is gated from when it plays
    const double end = timeOf(k + 1) - pos, span = std::max(end - begin, bps);
    const ArpStep st = cfg.pattern ? cfg.steps[(size_t) idx] : ArpStep {};

    if (cfg.pattern && isContinuation(idx)) {
        for (int i = 0; i < soundN; ++i)
            if (sound[(size_t) i].open && inChord[(size_t) sound[(size_t) i].key]) return;
        if (tieMuted && idx != 0) return;           // CHANCE skipped the start of this tied note
    }
    tieMuted = false;
    for (int i = 0; i < soundN; ++i) {
        auto& x = sound[(size_t) i];
        if (x.open) { x.open = false; x.left = begin + std::max(0.0, cfg.gate - 1) * span; }
    }
    endDue(s, out);
    if (! st.on) return;

    if ((repeatable && hostClock ? drawFor(k, 1) : rng.uni()) >= cfg.chance) { ++orderPos; tieMuted = st.tie; return; }

    std::array<uint8_t, 128> keys;
    int octave = 0;
    const int n = chooseKeys(keys, octave, k);
    ++orderPos;
    strikeShift = 12 * octave + cfg.transpose + st.semis;
    strikeVel = clean(st.vel, 0, 1); strikeOpen = st.tie; strikeEnd = end; strikeValid = true;

    for (int i = 0; i < n; ++i)
        if (const int j = findSound(keys[(size_t) i] + strikeShift); j >= 0) endSound(j, s, out);
    for (int i = 0; i < n; ++i)
        if (const int pitch = keys[(size_t) i] + strikeShift; isKey(pitch))
            startSound(keys[(size_t) i], pitch, strikeVel, begin + cfg.gate * span, st.tie, s, out);
}

// Keys of a strummed chord that arrive just after the step that should have contained them.
void Arpeggiator::join(int s, EventList& out) {
    for (int i = 0; i < joinN; ++i)
        if (const int j = findSound(joining[(size_t) i] + strikeShift); j >= 0) endSound(j, s, out);
    for (int i = 0; i < joinN; ++i) {
        const int key = joining[(size_t) i], pitch = key + strikeShift;
        if (inChord[(size_t) key] && isKey(pitch))
            startSound(key, pitch, strikeVel, s * bps + cfg.gate * std::max(strikeEnd - s * bps, bps), strikeOpen, s, out);
    }
    joinN = 0;
}

// ---- events ----

void Arpeggiator::handle(const NoteEvent& e, int s, EventList& out) {
    const bool on = e.type == NoteEvent::On && e.value > 0;
    if (on) {
        if (! isKey(e.note)) return;
        const bool fresh = numDown == 0;
        if (fresh) { chordN = 0; inChord.fill(false); }     // replaces a latched chord
        const bool added = addKey(e.note, e.value);
        if (fresh) restart(s, out);
        else if (added && cfg.mode == ArpChord && strikeValid) {
            const auto since = (double) (s - lastStepAt);
            const auto end = joining.begin() + joinN;
            if (since <= kLateSec * sr && since <= strikeEnd / bps - s && std::find(joining.begin(), end, (uint8_t) e.note) == end)
                joining[(size_t) joinN++] = (uint8_t) e.note;
        }
    } else if (e.type == NoteEvent::On || e.type == NoteEvent::Off) {
        if (! isKey(e.note)) return;
        releaseKey(e.note, cfg.latch);
        if (chordN == 0) goIdle(s, out);
    } else {
        --passLeft;
        if (e.type == NoteEvent::AllOff) { clearKeys(); goIdle(s, out); }
        if (out.n + 1 + soundN <= EventList::kCap) { NoteEvent x = e; x.offset = s; out.push(x); }
    }
}

void Arpeggiator::passThrough(const EventList& in, EventList& out) {
    if (active) {
        active = false;
        for (int n = 0; n < 128; ++n) if (! down[(size_t) n]) removeFromChord(n);
        goIdle(0, out);
    }
    // Only possible in the block that switches the arp off: Offs then take priority over everything else.
    const bool tight = out.n + in.n > EventList::kCap;
    for (int i = 0; i < in.n; ++i) {
        const auto& e = in.e[(size_t) i];
        const bool note = (e.type == NoteEvent::On || e.type == NoteEvent::Off) && isKey(e.note);
        const int playing = note ? findSound(e.note) : -1;
        const bool isOn = e.type == NoteEvent::On, ends = e.type == NoteEvent::Off && playing >= 0;
        const bool keep = ! tight || ends || (e.type == NoteEvent::AllOff && soundN > 0) || out.n + 1 + soundN + (isOn ? 1 : 0) <= EventList::kCap;

        if (note && isOn && e.value > 0) addKey(e.note, e.value);
        else if (note) releaseKey(e.note, false);
        else if (e.type == NoteEvent::AllOff) { clearKeys(); soundN = 0; }

        if (! keep) continue;
        out.push(e);
        if (note && isOn && playing < 0) sound[(size_t) soundN++] = { e.note, e.note, 0, 0, true };
        else if (ends) sound[(size_t) playing] = sound[(size_t) --soundN];
    }
}

void Arpeggiator::process(const EventList& in, int numSamples, const float* p, const std::array<ArpStep, kArpSteps>& steps,
                          const Transport& t, EventList& out) {
    out.clear();
    if (! asBool(p[P::ArpOn])) { passThrough(in, out); return; }

    const int len = std::max(numSamples, 0);
    const bool first = ! active;
    readConfig(p, steps);
    updateClock(t, asInt(divisionBeats(asInt(clean(p[P::ArpDiv], 0, 20))) * (float) kTicksPerBeat), first);

    passLeft = 0;
    for (int i = 0; i < in.n; ++i) passLeft += in.e[(size_t) i].type != NoteEvent::On && in.e[(size_t) i].type != NoteEvent::Off;

    if (first) {
        active = true;
        endAll(0, out);                 // keys that were sounding directly now belong to the arp
        if (chordN > 0) restart(0, out);
    }
    if (! cfg.latch && chordN > numDown) {
        for (int n = 0; n < 128; ++n) if (! down[(size_t) n]) removeFromChord(n);
        if (chordN == 0) goIdle(0, out);
    }

    int i = 0, cur = 0, stepFrom = 0;
    if (len == 0) {
        while (i < in.n) handle(in.e[(size_t) i++], 0, out);
        join(0, out);
    }
    auto inputAt = [&] { return i < in.n ? std::clamp(in.e[(size_t) i].offset, cur, len - 1) : len; };
    auto stepAt = [&] { return chordN > 0 ? std::max((int64_t) stepFrom, sampleOf(nextK)) : kNever; };
    while (cur < len) {
        int64_t at = std::min((int64_t) inputAt(), stepAt());
        for (int j = 0; j < soundN; ++j) at = std::min(at, offAt(sound[(size_t) j]));
        if (at >= len) break;
        cur = std::max(cur, (int) at);

        // Everything at this sample in an order that keeps Offs ahead of Ons, and lets a chord that lands on a step be in it.
        endDue(cur, out);
        while (i < in.n && inputAt() <= cur) handle(in.e[(size_t) i++], cur, out);
        if (stepAt() <= cur) { fire(cur, out); stepFrom = cur + 1; joinN = 0; }
        else if (joinN > 0) join(cur, out);
    }

    for (int j = 0; j < soundN; ++j) {
        auto& x = sound[(size_t) j];
        x.left -= len * bps;
        x.earliest = std::max(0, x.earliest - len);
    }
    strikeEnd -= len * bps;
    lastStepAt -= len;
    prevLen = len;
}

} // namespace ichor
