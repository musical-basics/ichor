#include "Probe.h"

namespace ichor {

void Probe::start(double sampleRate) {
    sr.store(sampleRate, std::memory_order_relaxed);
    first.store(position.load(std::memory_order_relaxed), std::memory_order_relaxed);
    for (auto& t : tracks) { t.end = 0; t.dirty = true; }
}

void Probe::write(int tap, const float* L, const float* R, int n, float gain) {
    auto& t = tracks[(size_t) tap];
    const uint64_t at = position.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i) {
        const auto k = (size_t) ((at + (uint64_t) i) & (kAudio - 1));
        t.l[k].store(L[i] * gain, std::memory_order_relaxed); t.r[k].store(R[i] * gain, std::memory_order_relaxed);
    }
    t.end = at + (uint64_t) n; t.dirty = true;
}

void Probe::advance(int n) {
    const uint64_t at = position.load(std::memory_order_relaxed), end = at + (uint64_t) n;
    for (auto& t : tracks) {
        if (t.end == end || ! t.dirty) continue;
        for (uint64_t i = at; i < end; ++i) { const auto k = (size_t) (i & (kAudio - 1)); t.l[k].store(0, std::memory_order_relaxed); t.r[k].store(0, std::memory_order_relaxed); }
        if (end - std::max(t.end, first.load(std::memory_order_relaxed)) >= (uint64_t) kAudio) t.dirty = false;      // nothing but silence left in it
    }
    position.store(end, std::memory_order_release);
}

bool Probe::read(int tap, uint64_t end, int n, float* L, float* R) const {
    const auto& t = tracks[(size_t) tap];
    const uint64_t now = clock(), from = first.load(std::memory_order_relaxed), oldest = now > (uint64_t) kAudio ? now - (uint64_t) kAudio : 0;
    for (int i = 0; i < n; ++i) {
        const uint64_t back = (uint64_t) (n - i);
        const uint64_t at = end >= back ? end - back : ~(uint64_t) 0;
        const bool kept = at >= from && at >= oldest && at < now;
        const auto k = (size_t) (at & (kAudio - 1));
        L[i] = kept ? t.l[k].load(std::memory_order_relaxed) : 0.f; R[i] = kept ? t.r[k].load(std::memory_order_relaxed) : 0.f;
    }
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint64_t later = position.load(std::memory_order_relaxed), begin = end >= (uint64_t) n ? end - (uint64_t) n : 0;
    return later <= std::max(begin, oldest) + (uint64_t) kAudio;
}

} // namespace ichor
