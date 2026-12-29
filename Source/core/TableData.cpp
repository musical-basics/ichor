// The text form of a sound's own table.
//
// Scales: amp 0 is silence, 1..255 are steps of 1/3 dB up to the loudest harmonic of the whole table (255), so 84.7 dB are
// covered. phase counts 1/256 turns; harmonic h of a frame is amplitude * sin(2 pi (h t + phase / 256)). Rounding errs by 0.1 dB
// and 0.4 degrees rms.
//
// Text: "name | 64x460 | base64" (no padding). The bytes are, for every frame, the number of harmonics up to the last audible
// one (two bytes, low one first), their amplitudes, and the phases of those that are not silent; then an FNV-1a checksum.
#include "TableData.h"
#include <algorithm>
#include <array>

namespace ichor {
namespace {

constexpr int kMaxFrames = 64, kMaxHarmonics = 1023;
constexpr size_t kMaxName = 64;
constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string cleanName(std::string_view s) {
    std::string out(s.substr(0, 4 * kMaxName));
    for (auto& c : out) if ((unsigned char) c < 32 || c == 127 || c == '|') c = ' ';
    out.erase(0, std::min(out.find_first_not_of(' '), out.size()));
    if (out.size() > kMaxName) {
        size_t end = kMaxName;
        while (end > 0 && ((unsigned char) out[end] & 0xC0) == 0x80) --end;          // not through the middle of a UTF-8 character
        out.resize(end);
    }
    while (! out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

uint32_t checksum(const uint8_t* p, size_t n, int frames, int harmonics) {
    uint32_t h = 2166136261u;
    auto eat = [&](uint32_t b) { h = (h ^ b) * 16777619u; };
    eat((uint32_t) frames); eat((uint32_t) harmonics);
    for (size_t i = 0; i < n; ++i) eat(p[i]);
    return h;
}

std::string encode(const std::vector<uint8_t>& b) {
    std::string s;
    s.reserve((b.size() * 4 + 2) / 3);
    uint32_t bits = 0; int have = 0;
    for (const uint8_t x : b) {
        bits = bits << 8 | x; have += 8;
        while (have >= 6) { have -= 6; s += kDigits[bits >> have & 63]; }
    }
    if (have > 0) s += kDigits[bits << (6 - have) & 63];
    return s;
}
bool decode(std::string_view s, std::vector<uint8_t>& out) {
    static const auto value = [] { std::array<int8_t, 256> v; v.fill(-1); for (int i = 0; i < 64; ++i) v[(size_t) kDigits[i]] = (int8_t) i; return v; }();
    out.clear();
    out.reserve(s.size() * 3 / 4);
    uint32_t bits = 0; int have = 0;
    for (const char c : s) {
        const int v = value[(unsigned char) c];
        if (v < 0) return false;
        bits = bits << 6 | (uint32_t) v; have += 6;
        if (have >= 8) { have -= 8; out.push_back((uint8_t) (bits >> have)); }
    }
    return have < 6 && (bits & ((1u << have) - 1)) == 0;
}

// Up to four digits and nothing else; -1 otherwise
int count(std::string_view s) {
    if (s.empty() || s.size() > 4) return -1;
    int v = 0;
    for (const char c : s) { if (c < '0' || c > '9') return -1; v = v * 10 + (c - '0'); }
    return v;
}
std::string_view trim(std::string_view s) {
    while (! s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (! s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

} // namespace

bool TableData::valid() const {
    return frames >= 1 && frames <= kMaxFrames && harmonics >= 1 && harmonics <= kMaxHarmonics
        && amp.size() == (size_t) (frames * harmonics) && phase.size() == amp.size();
}

std::string TableData::toText() const {
    if (! valid()) return {};
    std::vector<uint8_t> bytes;
    bytes.reserve(2 * amp.size() + 2 * (size_t) frames + 4);
    int widest = 1;
    for (int f = 0; f < frames; ++f) {
        const uint8_t* a = amp.data() + f * harmonics; const uint8_t* p = phase.data() + f * harmonics;
        int n = harmonics;
        while (n > 0 && a[n - 1] == 0) --n;
        widest = std::max(widest, n);
        bytes.push_back((uint8_t) (n & 255)); bytes.push_back((uint8_t) (n >> 8));
        bytes.insert(bytes.end(), a, a + n);
        for (int h = 0; h < n; ++h) if (a[h] != 0) bytes.push_back(p[h]);
    }
    const uint32_t sum = checksum(bytes.data(), bytes.size(), frames, widest);
    for (int k = 0; k < 4; ++k) bytes.push_back((uint8_t) (sum >> 8 * k));
    return cleanName(name) + " | " + std::to_string(frames) + "x" + std::to_string(widest) + " | " + encode(bytes);
}

bool TableData::fromText(std::string_view text) {
    const auto bar = text.find('|'), bar2 = bar == text.npos ? bar : text.find('|', bar + 1);
    if (bar2 == text.npos) return false;
    const auto size = trim(text.substr(bar + 1, bar2 - bar - 1)), body = trim(text.substr(bar2 + 1));
    const auto x = size.find('x');
    if (x == size.npos) return false;
    TableData t;
    t.frames = count(size.substr(0, x)); t.harmonics = count(size.substr(x + 1));
    if (t.frames < 1 || t.frames > kMaxFrames || t.harmonics < 1 || t.harmonics > kMaxHarmonics) return false;
    const size_t cells = (size_t) (t.frames * t.harmonics), most = 2 * cells + 2 * (size_t) t.frames + 4;
    if (body.size() > (most * 4 + 2) / 3) return false;                              // before anything is allocated for it

    std::vector<uint8_t> bytes;
    if (! decode(body, bytes) || bytes.size() < 4) return false;
    const size_t end = bytes.size() - 4;
    uint32_t sum = 0;
    for (size_t k = 0; k < 4; ++k) sum |= (uint32_t) bytes[end + k] << 8 * k;
    if (sum != checksum(bytes.data(), end, t.frames, t.harmonics)) return false;

    t.amp.assign(cells, 0); t.phase.assign(cells, 0);
    size_t at = 0;
    for (size_t f = 0; f < (size_t) t.frames; ++f) {
        if (end - at < 2) return false;
        const size_t n = (size_t) (bytes[at] | bytes[at + 1] << 8);
        at += 2;
        if (n > (size_t) t.harmonics || end - at < n) return false;
        uint8_t* a = t.amp.data() + f * (size_t) t.harmonics; uint8_t* p = t.phase.data() + f * (size_t) t.harmonics;
        std::copy_n(bytes.data() + at, n, a);
        at += n;
        for (size_t h = 0; h < n; ++h) if (a[h] != 0) { if (at == end) return false; p[h] = bytes[at++]; }
    }
    if (at != end) return false;
    t.name = cleanName(text.substr(0, bar));
    *this = std::move(t);
    return true;
}

} // namespace ichor
