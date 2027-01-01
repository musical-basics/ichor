// L0 parameter metadata (JSON), L1 strict patch edits (set/expect/matrix), and JSON phrase loader.
// JUCE-free. Included by tools/render_cli.cpp and tests/test_lab.cpp.
#pragma once
#include "core/Patch.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ichor::lab {

constexpr int kParamListVersion = 5;             // matches paramGeneration() in Params.h (1: <=1.1.2, 2: >=1.1.3, 3: >=1.2.0, 4: >=1.3.0, 5: >=1.4.0)
constexpr const char* kIchorVersion = "1.4.0";

// ---- small string helpers ----
inline std::string trimStr(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char) s[a])) ++a;
    while (b > a && std::isspace((unsigned char) s[b - 1])) --b;
    return std::string(s.substr(a, b - a));
}

inline std::string lowerStr(std::string_view s) {
    std::string r = trimStr(s);
    for (char& c : r) c = (char) std::tolower((unsigned char) c);
    return r;
}

inline std::string fmtNum(double v) {
    if (std::abs(v) == 0.0) v = 0.0;             // avoid "-0"
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.9g", v);
    return buf;
}

inline std::string jsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", (unsigned) c);
                    out += buf;
                } else {
                    out.push_back((char) c);
                }
        }
    }
    out.push_back('"');
    return out;
}

// ---- minimal strict RFC 8259 JSON parser ----
struct JsonValue {
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<JsonValue> arr;
    std::vector<std::pair<std::string, JsonValue>> obj;

    const JsonValue* find(std::string_view key) const {
        if (kind != Kind::Object) return nullptr;
        for (const auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : s(src) {}

    bool parse(JsonValue& out, std::string& err) {
        skipWs();
        if (! parseValue(out, err)) return false;
        skipWs();
        if (pos != s.size()) { err = at() + ": unexpected trailing characters in JSON"; return false; }
        return true;
    }

private:
    std::string_view s;
    size_t pos = 0;
    int line = 1, col = 1;

    std::string at() const { return "line " + std::to_string(line) + ", col " + std::to_string(col); }
    bool eof() const { return pos >= s.size(); }
    char peek() const { return eof() ? '\0' : s[pos]; }
    char get() {
        const char c = s[pos++];
        if (c == '\n') { ++line; col = 1; } else ++col;
        return c;
    }
    void skipWs() {
        while (! eof()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') get(); else break;
        }
    }

    bool parseValue(JsonValue& out, std::string& err) {
        skipWs();
        if (eof()) { err = at() + ": unexpected end of JSON"; return false; }
        const char c = peek();
        if (c == '{') return parseObject(out, err);
        if (c == '[') return parseArray(out, err);
        if (c == '"') { out = {}; out.kind = JsonValue::Kind::String; return parseString(out.str, err); }
        if (c == 't') return parseLit("true", JsonValue::Kind::Bool, true, out, err);
        if (c == 'f') return parseLit("false", JsonValue::Kind::Bool, false, out, err);
        if (c == 'n') return parseLit("null", JsonValue::Kind::Null, false, out, err);
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out, err);
        err = at() + ": unexpected character '" + std::string(1, c) + "' in JSON";
        return false;
    }

    bool parseLit(std::string_view lit, JsonValue::Kind k, bool b, JsonValue& out, std::string& err) {
        if (s.substr(pos, lit.size()) != lit) { err = at() + ": invalid token in JSON"; return false; }
        for (size_t i = 0; i < lit.size(); ++i) get();
        out = {}; out.kind = k; out.boolean = b;
        return true;
    }

    static bool appendUtf8(uint32_t cp, std::string& out) {
        if (cp <= 0x7F) out.push_back((char) cp);
        else if (cp <= 0x7FF) { out.push_back((char) (0xC0 | (cp >> 6))); out.push_back((char) (0x80 | (cp & 0x3F))); }
        else if (cp <= 0xFFFF) { out.push_back((char) (0xE0 | (cp >> 12))); out.push_back((char) (0x80 | ((cp >> 6) & 0x3F))); out.push_back((char) (0x80 | (cp & 0x3F))); }
        else if (cp <= 0x10FFFF) { out.push_back((char) (0xF0 | (cp >> 18))); out.push_back((char) (0x80 | ((cp >> 12) & 0x3F))); out.push_back((char) (0x80 | ((cp >> 6) & 0x3F))); out.push_back((char) (0x80 | (cp & 0x3F))); }
        else return false;
        return true;
    }

    bool parseHex4(uint32_t& out) {
        out = 0;
        for (int i = 0; i < 4; ++i) {
            if (eof()) return false;
            const char c = get();
            out <<= 4;
            if (c >= '0' && c <= '9') out |= (uint32_t) (c - '0');
            else if (c >= 'a' && c <= 'f') out |= (uint32_t) (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= (uint32_t) (c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parseString(std::string& out, std::string& err) {
        if (get() != '"') { err = at() + ": expected '\"'"; return false; }
        out.clear();
        while (! eof()) {
            const unsigned char c = (unsigned char) get();
            if (c == '"') return true;
            if (c < 0x20) { err = at() + ": unescaped control character in JSON string"; return false; }
            if (c != '\\') { out.push_back((char) c); continue; }
            if (eof()) { err = at() + ": unterminated escape in JSON string"; return false; }
            const char e = get();
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (! parseHex4(cp)) { err = at() + ": invalid \\u escape in JSON string"; return false; }
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos + 2 > s.size() || s[pos] != '\\' || s[pos + 1] != 'u') { err = at() + ": unpaired high surrogate in JSON string"; return false; }
                        get(); get();
                        uint32_t low = 0;
                        if (! parseHex4(low) || low < 0xDC00 || low > 0xDFFF) { err = at() + ": invalid low surrogate in JSON string"; return false; }
                        cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    }
                    appendUtf8(cp, out);
                    break;
                }
                default: err = at() + ": invalid escape character in JSON string"; return false;
            }
        }
        err = at() + ": unterminated JSON string";
        return false;
    }

    bool parseNumber(JsonValue& out, std::string& err) {
        const size_t start = pos;
        if (peek() == '-') get();
        if (eof()) { err = at() + ": invalid number in JSON"; return false; }
        if (peek() == '0') {
            get();
            if (! eof() && peek() >= '0' && peek() <= '9') { err = at() + ": leading zero in JSON number"; return false; }
        } else if (peek() >= '1' && peek() <= '9') {
            while (! eof() && peek() >= '0' && peek() <= '9') get();
        } else {
            err = at() + ": invalid number in JSON";
            return false;
        }
        if (! eof() && peek() == '.') {
            get();
            if (eof() || peek() < '0' || peek() > '9') { err = at() + ": expected digit after decimal point"; return false; }
            while (! eof() && peek() >= '0' && peek() <= '9') get();
        }
        if (! eof() && (peek() == 'e' || peek() == 'E')) {
            get();
            if (! eof() && (peek() == '+' || peek() == '-')) get();
            if (eof() || peek() < '0' || peek() > '9') { err = at() + ": expected digit in exponent"; return false; }
            while (! eof() && peek() >= '0' && peek() <= '9') get();
        }
        const std::string token(s.substr(start, pos - start));
        char* end = nullptr;
        const double v = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || ! std::isfinite(v)) { err = at() + ": number out of range in JSON"; return false; }
        out = {}; out.kind = JsonValue::Kind::Number; out.number = v;
        return true;
    }

    bool parseArray(JsonValue& out, std::string& err) {
        get();                                   // '['
        out = {}; out.kind = JsonValue::Kind::Array;
        skipWs();
        if (! eof() && peek() == ']') { get(); return true; }
        while (true) {
            JsonValue elem;
            if (! parseValue(elem, err)) return false;
            out.arr.push_back(std::move(elem));
            skipWs();
            if (eof()) { err = at() + ": unterminated JSON array"; return false; }
            if (peek() == ']') { get(); return true; }
            if (peek() != ',') { err = at() + ": expected ',' or ']' in JSON array"; return false; }
            get();
        }
    }

    bool parseObject(JsonValue& out, std::string& err) {
        get();                                   // '{'
        out = {}; out.kind = JsonValue::Kind::Object;
        skipWs();
        if (! eof() && peek() == '}') { get(); return true; }
        while (true) {
            skipWs();
            if (eof() || peek() != '"') { err = at() + ": expected object key string in JSON"; return false; }
            std::string key;
            if (! parseString(key, err)) return false;
            skipWs();
            if (eof() || peek() != ':') { err = at() + ": expected ':' after object key"; return false; }
            get();
            JsonValue val;
            if (! parseValue(val, err)) return false;
            for (const auto& kv : out.obj) if (kv.first == key) { err = at() + ": duplicate JSON key '" + key + "'"; return false; }
            out.obj.emplace_back(std::move(key), std::move(val));
            skipWs();
            if (eof()) { err = at() + ": unterminated JSON object"; return false; }
            if (peek() == '}') { get(); return true; }
            if (peek() != ',') { err = at() + ": expected ',' or '}' in JSON object"; return false; }
            get();
        }
    }
};

inline bool parseJson(std::string_view src, JsonValue& out, std::string& err) {
    return JsonParser(src).parse(out, err);
}

// ---- L0 parameter metadata: unit, origin, reference ----
struct ParamMeta {
    const char* unit;
    bool hasOrigin;
    double origin;
    const char* reference;
};

inline ParamMeta paramMeta(int idx) {
    const auto& d = paramDef(idx);
    const std::string_view id = d.id;

    if (d.curve == Curve::Choice) {
        if (id.find(".div") != std::string_view::npos)
            return { "choice", false, 0.0, "tempo-synced rhythmic division relative to host BPM (quarter note = 1/4 = 1 beat)" };
        if (id.ends_with(".route"))
            return { "choice", false, 0.0, "signal bus routing destination (Main Filter, FX, or Direct Out bypassing FX)" };
        if (id == "fx.mouth.clock")
            return { "choice", false, 0.0, "what chooses the mouth shape: POS, every hit, time since the hit (looping or once), song position" };
        if (id.rfind("step", 0) == 0 && id.ends_with(".clock"))
            return { "choice", false, 0.0, "what advances the step pattern: every hit, time since the hit (looping or once), song position" };
        if (id.ends_with(".restart"))
            return { "choice", false, 0.0, "the hit count begins again with the first hit of every so many bars (4 beats) of the song" };
        if (id.rfind("fx.mouth.shape", 0) == 0)
            return { "choice", false, 0.0, "mouth shape in this place of the order, five formants each" };
        if (id.rfind("fx.grind.type", 0) == 0)
            return { "choice", false, 0.0, "waveshaper of this stage, Off = stage left out" };
        if (id.ends_with(".ftype") || id == "filter.type" || id == "fx.filter.type" || id == "fx.filter2.type")
            return { "choice", false, 0.0, "filter topology / DSP mode selector" };
        if (id.ends_with(".table"))
            return { "choice", false, 0.0, "factory wavetable selector (ignored while oscN.own is On)" };
        if (id.ends_with(".warp1") || id.ends_with(".warp2"))
            return { "choice", false, 0.0, "wavetable phase/amplitude warp mode selector" };
        return { "choice", false, 0.0, "named discrete mode selector (see choices)" };
    }
    if (d.curve == Curve::Bool) {
        if (id.ends_with(".on") || id.ends_with(".filter"))
            return { "bool", false, 0.0, "false = Off (bypassed/disabled), true = On (active)" };
        if (id.ends_with(".sync"))
            return { "bool", false, 0.0, "false = free rate in Hz, true = tempo-synced division" };
        if (id == "global.vary")
            return { "bool", false, 0.0, "false = deterministic random seeds tied to song position (1/960 beat), true = new random seed each note" };
        if (id == "global.limiter")
            return { "bool", false, 0.0, "false = limiter off, true = output peak limiter active at ceiling 0.92 (-0.72 dBFS)" };
        if (id.ends_with(".own"))
            return { "bool", false, 0.0, "false = use factory wavetable (oscN.table), true = play embedded oscN.owntable" };
        return { "bool", false, 0.0, "false = Off, true = On" };
    }

    switch (d.unit) {
        case Unit::Db:
            if (id == "global.volume")
                return { "dB", true, 0.0, "dB output gain relative to unity after voice summing (0.5 per voice) and FX; -60 dB mutes to silence" };
            if (id == "fx.comp.threshold")
                return { "dB", true, 0.0, "dBFS peak threshold relative to digital full scale (0 dB = peak amplitude 1.0, 6 dB soft knee)" };
            if (id == "fx.comp.gain")
                return { "dB", true, 0.0, "dB compressor makeup gain relative to unity (0 dB = 1.0x)" };
            if (id == "fx.comp.low" || id == "fx.comp.mid" || id == "fx.comp.high")
                return { "dB", true, 0.0, "dB multiband trim relative to unity (0 dB = 1.0x; Linkwitz-Riley crossovers at 110 Hz and 2400 Hz)" };
            if (id == "fx.dist.out" || id == "fx.dist2.out")
                return { "dB", true, 0.0, "dB post-waveshaper output gain relative to unity (0 dB = 1.0x)" };
            if (id == "fx.eq.lowgain" || id == "fx.eq.midgain" || id == "fx.eq.highgain")
                return { "dB", true, 0.0, "dB EQ band boost/cut relative to flat 0 dB response" };
            if (id == "fx.grind.tilt")
                return { "dB", true, 0.0, "dB added above 2400 Hz and taken away below 240 Hz between two stages" };
            if (id == "fx.util.gain")
                return { "dB", true, 0.0, "dB utility output gain relative to unity (0 dB = 1.0x)" };
            return { "dB", true, 0.0, "dB gain relative to unity (0 dB = 1.0x)" };

        case Unit::Hz:
            if (id == "fx.shift.freq")
                return { "Hz", true, 0.0, "frequency shift or ring-mod carrier in Hz relative to 0 Hz (positive shifts up, negative down)" };
            if (id == "fx.crush.rate")
                return { "Hz", true, 0.0, "sample-and-hold clock rate in Hz from 0 Hz (48000 Hz = full sample rate)" };
            if (id == "fx.grind.keep")
                return { "Hz", true, 0.0, "crossover in Hz: everything below it passes the Grinder untouched (24 dB/oct)" };
            if (id == "fx.grind.freq")
                return { "Hz", true, 0.0, "frequency in Hz of the filter between stages 1 and 2; the next one stands SPREAD semitones away" };
            if (id == "fx.util.bassmono")
                return { "Hz", true, 0.0, "absolute bass-mono crossover in Hz from 0 Hz (20 Hz = off, full mono below cutoff from 25 Hz up)" };
            if (id.ends_with(".cutoff") && id.rfind("fx.", 0) != 0)
                return { "Hz", true, 0.0, "absolute cutoff frequency in Hz from 0 Hz (keytracked relative to MIDI note 60 / C4 = 261.63 Hz)" };
            if (id.ends_with(".rate") || id == "fx.reverb.modrate")
                return { "Hz", true, 0.0, "modulation oscillation frequency in Hz (cycles per second from 0 Hz; used when sync is Off)" };
            return { "Hz", true, 0.0, "absolute frequency in Hz from 0 Hz (DC)" };

        case Unit::Sec:
            if (id == "fx.reverb.decay")
                return { "s", true, 0.0, "RT60 reverb decay time in seconds from 0 s" };
            if (id == "fx.comp.attack" || id == "fx.comp.release")
                return { "s", true, 0.0, "compressor envelope time constant in seconds from 0 s" };
            if (id == "global.glide")
                return { "s", true, 0.0, "portamento pitch-glide duration in seconds from previous note to target note" };
            if (id.find("delay") != std::string_view::npos || id.find("time") != std::string_view::npos)
                return { "s", true, 0.0, "delay duration in seconds from 0 s" };
            return { "s", true, 0.0, "duration in seconds from 0 s" };

        case Unit::Semi:
            if (id == "global.bendup" || id == "global.benddown")
                return { "semitones", true, 0.0, "pitch bend range in semitones at full wheel deflection (12-TET)" };
            if (id == "fx.mouth.size")
                return { "semitones", true, 0.0, "semitones all formants are moved by (+ = smaller mouth)" };
            if (id == "fx.grind.spread")
                return { "semitones", true, 0.0, "semitones from the first filter between the stages to the second" };
            if (id == "arp.transpose")
                return { "semitones", true, 0.0, "whole semitones added to arpeggiated MIDI note numbers (12-TET)" };
            if (id == "global.pitch" || id == "global.transpose")
                return { "semitones", true, 0.0, "semitones relative to played MIDI note across all voices including sub (12-TET, A4 = MIDI 69 = 440 Hz)" };
            return { "semitones", true, 0.0, "semitones relative to played MIDI note (12-TET, A4 = MIDI 69 = 440 Hz)" };

        case Unit::Cents:
            if (id == "global.tune")
                return { "cents", true, 0.0, "cents (1/100 semitone) relative to A4 = 440 Hz" };
            return { "cents", true, 0.0, "cents (1/100 semitone) relative to oscillator pitch" };

        case Unit::Octave:
            return { "octaves", true, 0.0, "octaves relative to played MIDI note (0 = played octave, A4 = MIDI 69 = 440 Hz)" };

        case Unit::Pan:
            return { "pan", true, 0.0, "stereo position from -1 (full left) through 0 (center) to +1 (full right), constant-power law" };

        case Unit::Degrees:
            return { "deg", true, 0.0, "oscillator start phase in degrees within one wavetable cycle (0..360 deg)" };

        case Unit::Ratio:
            return { "ratio", true, 1.0, "compression ratio N:1 above threshold (1 = no compression)" };

        case Unit::Times:
            return { "times", true, 1.0, "how many times as long as measured on a real instrument (1 = as long)" };

        case Unit::Bipolar:
            if (id.rfind("amt", 0) == 0)
                return { "fraction", true, 0.0, "modulation matrix depth in destination normalized space (-1..+1; added as amount * source * aux)" };
            if (id.ends_with("curve"))
                return { "fraction", true, 0.0, "envelope segment curvature (-1 = fast/logarithmic, 0 = linear, +1 = slow/exponential)" };
            if (id.ends_with(".bias"))
                return { "fraction", true, 0.0, "asymmetric DC bias before waveshaper (-1..+1, 0 = symmetric)" };
            if (id.ends_with(".feedback"))
                return { "fraction", true, 0.0, "bipolar feedback gain (-0.98..+0.98; negative inverts polarity)" };
            return { "fraction", true, 0.0, "bipolar normalized value from -1 to +1 (0 = neutral)" };

        case Unit::Percent:
            if (id == "fx.util.width")
                return { "fraction", true, 1.0, "stereo side multiplier (0 = mono, 1 = unchanged stereo, 2 = double side)" };
            if (id == "arp.gate")
                return { "fraction", true, 0.0, "note gate length as fraction of step duration (1.0 = full step, >1.0 overlaps next step)" };
            if (id == "fx.mouth.pos")
                return { "fraction", true, 0.0, "place in the order of mouth shapes from 0 (first) to 1 (last); with another clock: where the order begins" };
            if (id == "fx.mouth.glide" || (id.rfind("step", 0) == 0 && id.ends_with(".glide")))
                return { "fraction", true, 0.0, "share of a step spent gliding to its value (0 = jumps)" };
            if (id.ends_with(".pos"))
                return { "fraction", true, 0.0, "wavetable frame position from 0 (first frame) to 1 (last frame)" };
            if (id.ends_with(".mix") || id.ends_with(".fmix") || id.ends_with(".dimmix"))
                return { "fraction", true, 0.0, "dry/wet mix from 0 (100% dry) to 1 (100% wet)" };
            if (id.ends_with(".level") || id.ends_with(".sustain"))
                return { "fraction", true, 0.0, "linear amplitude fraction from 0 (silent) to 1 (full)" };
            if (id.rfind("macro", 0) == 0)
                return { "fraction", true, 0.0, "macro control position from 0 to 1 (plain 1.0 = 100%)" };
            if (id.ends_with(".phase"))
                return { "fraction", true, 0.0, "LFO initial cycle phase from 0 to 1 turn" };
            if (id.ends_with(".rand"))
                return { "fraction", true, 0.0, "per-voice random start phase spread from 0 (locked) to 1 (full cycle)" };
            if (id.ends_with(".fkey") || id.ends_with(".key"))
                return { "fraction", true, 0.0, "filter/noise keyboard tracking depth from 0 (off) to 1 (100% tracking around MIDI 60 / C4)" };
            if (id == "arp.swing")
                return { "fraction", true, 0.0, "off-beat delay fraction from 0 (straight) to 0.75" };
            if (id == "arp.chance")
                return { "fraction", true, 0.0, "per-step trigger probability from 0 to 1" };
            if (id == "fx.eq.lowq" || id == "fx.eq.midq" || id == "fx.eq.highq")
                return { "fraction", true, 0.0, "EQ resonance/Q control from 0 (wide) to 1 (narrow)" };
            return { "fraction", true, 0.0, "normalized control fraction from 0 to 1 (plain 1.0 = 100%)" };

        case Unit::None:
            if (id == "fx.crush.bits")
                return { "bits", true, 0.0, "quantization resolution in bits (2^(bits-1) steps per unit amplitude)" };
            if (id.ends_with(".unison") || id == "global.polyphony" || id == "fx.hyper.voices")
                return { "voices", true, 0.0, "whole voice count" };
            if (id == "arp.octaves")
                return { "octaves", true, 1.0, "number of octaves spanned by arpeggiator (1 = played octave only)" };
            if (id == "fx.mouth.count")
                return { "shapes", true, 0.0, "number of mouth shapes in use (1..8)" };
            if (id.rfind("step", 0) == 0 && id.ends_with(".length"))
                return { "steps", true, 0.0, "number of steps in use (1..32); their values are the patch line stepN.values" };
            if (id == "arp.length")
                return { "steps", true, 0.0, "number of active steps in arpeggiator pattern (1..32)" };
            return { "none", true, 0.0, "dimensionless numeric value" };
    }
    return { "none", false, 0.0, "plain parameter value" };
}

inline const char* paramTypeName(const ParamDef& d) {
    switch (d.curve) {
        case Curve::Bool:   return "bool";
        case Curve::Choice: return "choice";
        case Curve::Int:    return "int";
        case Curve::Linear:
        case Curve::Log:
        case Curve::Pow:    return "float";
    }
    return "float";
}

inline std::string paramsToJson() {
    std::ostringstream o;
    o << "{\n";
    o << "  \"version\": " << kParamListVersion << ",\n";
    o << "  \"ichor_version\": " << jsonEscape(kIchorVersion) << ",\n";
    o << "  \"patch_format\": 1,\n";
    o << "  \"sound_version\": " << kSound << ",\n";
    o << "  \"count\": " << kNumParams << ",\n";

    o << "  \"mod_sources\": [\n";
    for (int s = SrcEnv1; s < kNumSources; ++s) {
        const auto& info = modSourceInfo(s);
        o << "    { \"id\": " << jsonEscape(info.id)
          << ", \"name\": " << jsonEscape(info.name)
          << ", \"bipolar\": " << (info.bipolar ? "true" : "false") << " }"
          << (s + 1 < kNumSources ? "," : "") << "\n";
    }
    o << "  ],\n";

    const Patch defaults;
    o << "  \"fx_units\": [\n";
    for (int i = 0; i < P::kNumFx; ++i) {
        const int u = defaults.fxOrder[(size_t) i];
        o << "    { \"id\": " << jsonEscape(fxKey(u))
          << ", \"name\": " << jsonEscape(fxName(u)) << " }"
          << (i + 1 < P::kNumFx ? "," : "") << "\n";
    }
    o << "  ],\n";

    o << "  \"params\": [\n";
    for (int i = 0; i < kNumParams; ++i) {
        const auto& d = paramDef(i);
        const ParamMeta m = paramMeta(i);
        o << "    {\n";
        o << "      \"id\": " << jsonEscape(d.id) << ",\n";
        o << "      \"name\": " << jsonEscape(d.name) << ",\n";
        o << "      \"group\": " << jsonEscape(d.section) << ",\n";
        o << "      \"type\": " << jsonEscape(paramTypeName(d)) << ",\n";
        o << "      \"range\": [" << fmtNum(d.min) << ", " << fmtNum(d.max) << "],\n";
        o << "      \"step\": " << (d.stepped() ? "1" : "null") << ",\n";
        o << "      \"default\": ";
        if (d.curve == Curve::Choice && d.choices) {
            const size_t ci = (size_t) std::clamp((int) std::lround(d.def), 0, (int) d.choices->size() - 1);
            o << jsonEscape((*d.choices)[ci]);
        } else if (d.curve == Curve::Bool) {
            o << (d.def >= 0.5f ? "true" : "false");
        } else if (d.curve == Curve::Int) {
            o << (int) std::lround(d.def);
        } else {
            o << fmtNum(d.def);
        }
        o << ",\n";
        o << "      \"unit\": " << jsonEscape(m.unit) << ",\n";
        o << "      \"origin\": " << (m.hasOrigin ? fmtNum(m.origin) : "null") << ",\n";
        o << "      \"reference\": " << jsonEscape(m.reference) << ",\n";
        o << "      \"scale\": ";
        switch (d.curve) {
            case Curve::Linear: o << "{ \"kind\": \"linear\", \"formula\": \"min + (max - min) * norm\" }"; break;
            case Curve::Log:    o << "{ \"kind\": \"log\", \"formula\": \"min * (max / min) ^ norm\" }"; break;
            case Curve::Pow:    o << "{ \"kind\": \"pow\", \"exponent\": " << fmtNum(d.exponent) << ", \"formula\": \"min + (max - min) * norm ^ exponent\" }"; break;
            case Curve::Int:    o << "{ \"kind\": \"int\", \"formula\": \"round(min + (max - min) * norm)\" }"; break;
            case Curve::Choice: o << "{ \"kind\": \"choice\", \"formula\": \"round((count - 1) * norm)\" }"; break;
            case Curve::Bool:   o << "{ \"kind\": \"bool\", \"formula\": \"norm >= 0.5\" }"; break;
        }
        o << ",\n";
        o << "      \"choices\": ";
        if (d.choices) {
            o << "[";
            for (size_t k = 0; k < d.choices->size(); ++k) o << (k ? ", " : "") << jsonEscape((*d.choices)[k]);
            o << "]";
        } else {
            o << "null";
        }
        o << ",\n";
        o << "      \"modulatable\": " << (d.modulatable ? "true" : "false") << "\n";
        o << "    }" << (i + 1 < kNumParams ? "," : "") << "\n";
    }
    o << "  ]\n";
    o << "}\n";
    return o.str();
}

// ---- L1 strict value parsing (refuses out-of-range, wrong unit, non-integer for int, bad choices) ----
inline bool parseStrictValue(int idx, std::string_view text, float& out, std::string& err) {
    const auto& p = paramDef(idx);
    const ParamMeta meta = paramMeta(idx);
    const std::string s = lowerStr(text);
    if (s.empty()) { err = "empty value for " + p.id + "."; return false; }

    if (p.choices) {
        for (size_t i = 0; i < p.choices->size(); ++i) {
            if (lowerStr((*p.choices)[i]) == s) { out = (float) i; return true; }
        }
        err = "invalid choice '" + trimStr(text) + "' for " + p.id + ".";
        return false;
    }

    if (p.curve == Curve::Bool) {
        if (s == "on" || s == "true" || s == "1") { out = 1.f; return true; }
        if (s == "off" || s == "false" || s == "0") { out = 0.f; return true; }
        err = "invalid boolean '" + trimStr(text) + "' for " + p.id + " (expected On/Off, true/false, or 1/0).";
        return false;
    }

    if (p.unit == Unit::Pan && (s == "c" || s == "center")) { out = 0.f; return true; }

    char* end = nullptr;
    const double raw = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || ! std::isfinite(raw)) {
        err = "invalid numeric value '" + trimStr(text) + "' for " + p.id + ".";
        return false;
    }

    const std::string suffix = lowerStr(end);
    double v = raw;
    bool unitOk = suffix.empty();
    if (! unitOk) {
        switch (p.unit) {
            case Unit::Hz:
                if (suffix == "hz") unitOk = true;
                else if (suffix == "khz" || suffix == "k") { v *= 1000.0; unitOk = true; }
                break;
            case Unit::Sec:
                if (suffix == "s" || suffix == "sec") unitOk = true;
                else if (suffix == "ms") { v *= 0.001; unitOk = true; }
                break;
            case Unit::Db:
                if (suffix == "db") unitOk = true;
                break;
            case Unit::Percent:
            case Unit::Bipolar:
                if (suffix == "%") { v *= 0.01; unitOk = true; }
                break;
            case Unit::Semi:
                if (suffix == "st" || suffix == "semi" || suffix == "semitones") unitOk = true;
                break;
            case Unit::Cents:
                if (suffix == "ct" || suffix == "cents") unitOk = true;
                break;
            case Unit::Octave:
                if (suffix == "oct" || suffix == "octaves") unitOk = true;
                break;
            case Unit::Degrees:
                if (suffix == "deg" || suffix == "degrees") unitOk = true;
                break;
            case Unit::Ratio:
                if (suffix == ":1") unitOk = true;
                break;
            case Unit::Times:
                if (suffix == "x" || suffix == "times") unitOk = true;
                break;
            case Unit::Pan:
                if (suffix == "l") { v = -v / 50.0; unitOk = true; }
                else if (suffix == "r") { v = v / 50.0; unitOk = true; }
                break;
            case Unit::None:
                if (p.id == "fx.crush.bits" && (suffix == "bit" || suffix == "bits")) unitOk = true;
                else if ((p.id.ends_with(".unison") || p.id == "global.polyphony" || p.id == "fx.hyper.voices")
                         && (suffix == "v" || suffix == "voice" || suffix == "voices")) unitOk = true;
                else if (p.id == "arp.octaves" && (suffix == "oct" || suffix == "octaves")) unitOk = true;
                else if (p.id == "arp.length" && (suffix == "step" || suffix == "steps")) unitOk = true;
                break;
        }
    }
    if (! unitOk) {
        err = "wrong unit '" + suffix + "' for " + p.id + " (expected " + std::string(meta.unit) + ").";
        return false;
    }

    const double eps = 1e-5 * std::max(1.0, std::max(std::abs((double) p.min), std::abs((double) p.max)));
    if (v < (double) p.min - eps || v > (double) p.max + eps) {
        err = "value " + fmtNum(v) + " for " + p.id + " is outside range [" + fmtNum(p.min) + ", " + fmtNum(p.max) + "] (" + std::string(meta.unit) + ").";
        return false;
    }
    v = std::clamp(v, (double) p.min, (double) p.max);

    if (p.curve == Curve::Int) {
        const double rounded = std::round(v);
        if (std::abs(v - rounded) > 1e-5) {
            err = "value " + fmtNum(v) + " for " + p.id + " must be a whole number.";
            return false;
        }
        v = rounded;
    }

    out = (float) v;
    return true;
}

inline bool parseStrictFraction(std::string_view text, double lo, double hi, std::string_view label, float& out, std::string& err) {
    const std::string s = lowerStr(text);
    if (s.empty()) { err = "empty value for " + std::string(label) + "."; return false; }
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || ! std::isfinite(v)) { err = "invalid numeric value '" + trimStr(text) + "' for " + std::string(label) + "."; return false; }
    const std::string suffix = lowerStr(end);
    if (suffix == "%") v *= 0.01;
    else if (! suffix.empty()) { err = "wrong unit '" + suffix + "' for " + std::string(label) + " (expected fraction or %)."; return false; }
    if (v < lo - 1e-5 || v > hi + 1e-5) {
        err = "value " + fmtNum(v) + " for " + std::string(label) + " is outside range [" + fmtNum(lo) + ", " + fmtNum(hi) + "].";
        return false;
    }
    out = (float) std::clamp(v, lo, hi);
    return true;
}

inline bool valuesEqual(int idx, float actual, float expected) {
    const auto& p = paramDef(idx);
    if (p.stepped()) return (int) std::lround(actual) == (int) std::lround(expected);
    if (std::abs(toNorm(idx, actual) - toNorm(idx, expected)) <= 1e-5f) return true;
    return std::abs(actual - expected) <= 1e-5f * std::max(1.f, std::abs(expected));
}

// ---- L1 edit operations: expect, set, matrix routes by name ----
struct ExpectOp {
    std::string id;
    std::string rawValue;
};

struct EditOp {
    enum class Kind { Set, ModAdd, ModSet, ModRemove };
    Kind kind = Kind::Set;
    std::string id;          // Set: param id
    std::string value;       // Set: raw value; Mod*: full spec
};

struct ParsedModSpec {
    int source = SrcNone;
    int dest = -1;
    bool hasAmount = false;
    float amount = 0.f;
    bool hasBipolar = false;
    bool bipolar = false;
    bool hasAux = false;
    int aux = SrcNone;
};

// Accepts both shell-friendly colon form:
//   src:dst:amount[:bi|:uni][:aux=src]   (and src:dst[:aux=src] for remove)
// and patch-format arrow form:
//   src -> dst : amount [bi|uni] [aux=src]  (or src->dst=amount, or src -> dst [aux=src] for remove)
inline bool parseModSpec(std::string_view spec, bool wantAmount, ParsedModSpec& out, std::string& err) {
    out = {};
    std::string trimmed = trimStr(spec);
    if (trimmed.empty()) { err = "empty modulation specification."; return false; }

    std::string srcStr, dstStr;
    std::vector<std::string> extras;

    const auto arrow = trimmed.find("->");
    if (arrow != std::string::npos) {
        srcStr = trimStr(std::string_view(trimmed).substr(0, arrow));
        std::string rest = trimStr(std::string_view(trimmed).substr(arrow + 2));
        const auto sep = rest.find_first_of(":=");
        if (sep == std::string::npos) {
            // Possibly "src -> dst [aux=X]" for remove
            std::istringstream iss(rest);
            if (! (iss >> dstStr)) { err = "missing modulation destination in '" + trimmed + "'."; return false; }
            std::string tok;
            while (iss >> tok) extras.push_back(tok);
        } else {
            dstStr = trimStr(std::string_view(rest).substr(0, sep));
            std::string tail = trimStr(std::string_view(rest).substr(sep + 1));
            // Allow colon-separated or space-separated trailing tokens after amount
            for (char& c : tail) if (c == ':') c = ' ';
            std::istringstream iss(tail);
            std::string tok;
            while (iss >> tok) extras.push_back(tok);
        }
    } else {
        // Colon-separated: src:dst[:amount][:flags...]
        std::vector<std::string> parts;
        size_t start = 0;
        while (true) {
            const auto p = trimmed.find(':', start);
            parts.push_back(trimStr(std::string_view(trimmed).substr(start, p == std::string::npos ? p : p - start)));
            if (p == std::string::npos) break;
            start = p + 1;
        }
        if (parts.size() < 2) {
            err = "bad modulation spec '" + trimmed + "' (expected source:dest" + (wantAmount ? ":amount" : "") + ").";
            return false;
        }
        srcStr = parts[0];
        dstStr = parts[1];
        for (size_t i = 2; i < parts.size(); ++i) if (! parts[i].empty()) extras.push_back(parts[i]);
    }

    out.source = modSourceFromId(srcStr);
    if (out.source == SrcNone) { err = "unknown modulation source '" + srcStr + "'."; return false; }
    out.dest = paramIndex(dstStr);
    if (out.dest < 0) { err = "unknown modulation destination '" + dstStr + "'."; return false; }
    if (! paramDef(out.dest).modulatable) { err = "parameter '" + dstStr + "' cannot be modulated."; return false; }

    size_t idx = 0;
    if (wantAmount) {
        if (extras.empty()) { err = "missing modulation depth for " + srcStr + " -> " + dstStr + "."; return false; }
        if (! parseStrictFraction(extras[0], -1.0, 1.0, "modulation depth", out.amount, err)) return false;
        out.hasAmount = true;
        idx = 1;
    }

    for (; idx < extras.size(); ++idx) {
        const std::string tok = lowerStr(extras[idx]);
        if (tok == "bi" || tok == "bipolar") {
            if (! wantAmount) { err = "unexpected flag '" + extras[idx] + "' in modulation removal."; return false; }
            out.hasBipolar = true; out.bipolar = true;
        } else if (tok == "uni" || tok == "unipolar") {
            if (! wantAmount) { err = "unexpected flag '" + extras[idx] + "' in modulation removal."; return false; }
            out.hasBipolar = true; out.bipolar = false;
        } else if (tok.rfind("aux=", 0) == 0) {
            const std::string auxName = tok.substr(4);
            if (auxName == "none") {
                out.hasAux = true; out.aux = SrcNone;
            } else {
                const int a = modSourceFromId(auxName);
                if (a == SrcNone) { err = "unknown auxiliary modulation source '" + auxName + "'."; return false; }
                out.hasAux = true; out.aux = a;
            }
        } else {
            err = "unknown modulation option '" + extras[idx] + "'.";
            return false;
        }
    }
    return true;
}

inline bool splitKeyValue(std::string_view arg, std::string& key, std::string& value, std::string& err, std::string_view flag) {
    const auto eq = arg.find('=');
    if (eq == std::string_view::npos) {
        err = std::string(flag) + " requires id=value, got '" + std::string(arg) + "'.";
        return false;
    }
    key = trimStr(arg.substr(0, eq));
    value = trimStr(arg.substr(eq + 1));
    if (key.empty()) { err = std::string(flag) + " requires a parameter id before '='."; return false; }
    return true;
}

inline bool applyEdits(const Patch& loaded, Patch& out, const std::vector<ExpectOp>& expects, const std::vector<EditOp>& edits, std::string& err) {
    // 1. Validate all --expect preconditions against the loaded patch before modifying anything.
    for (const auto& ex : expects) {
        const int idx = paramIndex(ex.id);
        if (idx < 0) { err = "unknown parameter '" + ex.id + "' in --expect."; return false; }
        float expected = 0.f;
        if (! parseStrictValue(idx, ex.rawValue, expected, err)) return false;
        const float actual = loaded.values[(size_t) idx];
        if (! valuesEqual(idx, actual, expected)) {
            err = "expectation failed for " + ex.id + ": patch has " + formatValue(idx, actual)
                + ", expected " + formatValue(idx, expected) + ".";
            return false;
        }
    }

    // 2. Apply edits in command-line order to a working copy (all or nothing).
    Patch work = loaded;
    for (const auto& op : edits) {
        if (op.kind == EditOp::Kind::Set) {
            const int idx = paramIndex(op.id);
            if (idx < 0) { err = "unknown parameter '" + op.id + "' in --set."; return false; }
            float val = 0.f;
            if (! parseStrictValue(idx, op.value, val, err)) return false;
            work.values[(size_t) idx] = paramDef(idx).stepped() ? toPlain(idx, toNorm(idx, val)) : val;
            continue;
        }

        ParsedModSpec ms;
        const bool wantAmt = op.kind != EditOp::Kind::ModRemove;
        if (! parseModSpec(op.value, wantAmt, ms, err)) return false;

        if (op.kind == EditOp::Kind::ModAdd) {
            for (int s = 0; s < kNumModSlots; ++s) {
                const auto& r = work.routes[(size_t) s];
                if (r.active() && r.source == ms.source && r.dest == ms.dest && r.aux == ms.aux) {
                    err = "modulation route " + std::string(modSourceInfo(ms.source).id) + " -> " + paramDef(ms.dest).id
                        + " already exists in slot " + std::to_string(s + 1) + " (use --mod-set to change depth).";
                    return false;
                }
            }
            int freeSlot = -1;
            for (int s = 0; s < kNumModSlots; ++s) {
                if (! work.routes[(size_t) s].active() && std::abs(work.values[(size_t) P::amt(s)]) < 1e-6f) { freeSlot = s; break; }
            }
            if (freeSlot < 0) { err = "modulation matrix is full: all 32 slots are in use."; return false; }
            work.routes[(size_t) freeSlot] = { ms.source, ms.dest, ms.aux, ms.bipolar };
            work.values[(size_t) P::amt(freeSlot)] = ms.amount;
            continue;
        }

        // ModSet or ModRemove: find matching route(s)
        std::vector<int> matches;
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto& r = work.routes[(size_t) s];
            if (! r.active()) continue;
            if (r.source != ms.source || r.dest != ms.dest) continue;
            if (ms.hasAux && r.aux != ms.aux) continue;
            matches.push_back(s);
        }
        if (matches.empty()) {
            err = "no modulation route from " + std::string(modSourceInfo(ms.source).id) + " to " + paramDef(ms.dest).id + " exists in this patch.";
            return false;
        }
        if (matches.size() > 1) {
            err = "multiple modulation routes match " + std::string(modSourceInfo(ms.source).id) + " -> " + paramDef(ms.dest).id + " (specify aux=... to select one).";
            return false;
        }
        const int slot = matches[0];
        if (op.kind == EditOp::Kind::ModSet) {
            work.values[(size_t) P::amt(slot)] = ms.amount;
            if (ms.hasBipolar) work.routes[(size_t) slot].bipolar = ms.bipolar;
            if (ms.hasAux) work.routes[(size_t) slot].aux = ms.aux;
        } else {
            work.routes[(size_t) slot] = ModRoute {};
            work.values[(size_t) P::amt(slot)] = 0.f;
        }
    }

    out = std::move(work);
    return true;
}

// Canonical fixed-point text serialization: guarantees loading and saving again produces identical bytes.
inline std::string canonicalPatchText(const Patch& p) {
    std::string text = p.toText();
    Patch check;
    if (check.fromText(text)) {
        std::string again = check.toText();
        if (again != text) text = std::move(again);
    }
    return text;
}

// ---- JSON phrase loader ----
struct PhraseNote { double on = 0, off = 0; int note = 60; float vel = -1.f; };
struct PhraseMove { double at = 0; int param = 0; float value = 0.f; };   // param -1: pitch bend, -2: mod wheel

struct PhraseData {
    bool hasBpm = false;
    double bpm = 120.0;
    bool hasTail = false;
    double tail = 2.0;
    bool hasVel = false;
    float vel = 0.8f;
    bool hasWheel = false;
    float wheel = 0.f;
    bool hasLoop = false;
    double loopBeats = 0.0;
    int loopPasses = 1;
    std::vector<std::pair<int, float>> macros;
    std::vector<PhraseNote> notes;
    std::vector<PhraseMove> moves;
};

inline bool parsePhraseJson(std::string_view text, PhraseData& out, std::string& err) {
    JsonValue root;
    if (! parseJson(text, root, err)) return false;
    if (root.kind != JsonValue::Kind::Object) { err = "phrase JSON must be an object."; return false; }

    out = {};
    bool useBeats = false;

    // Validate allowed top-level keys
    for (const auto& [k, v] : root.obj) {
        if (k != "bpm" && k != "tail" && k != "vel" && k != "velocity" && k != "wheel"
            && k != "unit" && k != "macros" && k != "loop" && k != "notes" && k != "moves") {
            err = "unknown field '" + k + "' in phrase JSON.";
            return false;
        }
    }

    if (const auto* v = root.find("bpm")) {
        if (v->kind != JsonValue::Kind::Number || v->number < 20.0 || v->number > 999.0) {
            err = "phrase bpm must be a number in [20, 999].";
            return false;
        }
        out.hasBpm = true; out.bpm = v->number;
    }
    if (const auto* v = root.find("unit")) {
        if (v->kind != JsonValue::Kind::String || (v->str != "seconds" && v->str != "beats")) {
            err = "phrase unit must be \"seconds\" or \"beats\".";
            return false;
        }
        useBeats = (v->str == "beats");
    }
    const double timeScale = useBeats ? (60.0 / out.bpm) : 1.0;

    if (const auto* v = root.find("tail")) {
        if (v->kind != JsonValue::Kind::Number || v->number < 0.0 || v->number > 120.0) {
            err = "phrase tail must be a number in [0, 120] seconds.";
            return false;
        }
        out.hasTail = true; out.tail = v->number;
    }
    const JsonValue* velVal = root.find("vel");
    if (! velVal) velVal = root.find("velocity");
    if (velVal) {
        if (velVal->kind != JsonValue::Kind::Number || velVal->number < 0.0 || velVal->number > 1.0) {
            err = "phrase vel must be a number in [0, 1].";
            return false;
        }
        out.hasVel = true; out.vel = (float) velVal->number;
    }
    if (const auto* v = root.find("wheel")) {
        if (v->kind != JsonValue::Kind::Number || v->number < 0.0 || v->number > 1.0) {
            err = "phrase wheel must be a number in [0, 1].";
            return false;
        }
        out.hasWheel = true; out.wheel = (float) v->number;
    }
    if (const auto* m = root.find("macros")) {
        if (m->kind != JsonValue::Kind::Object) { err = "phrase macros must be an object."; return false; }
        for (const auto& [k, v] : m->obj) {
            int num = -1;
            if (k.size() == 1 && k[0] >= '1' && k[0] <= '8') num = k[0] - '0';
            else if (k.size() == 6 && k.compare(0, 5, "macro") == 0 && k[5] >= '1' && k[5] <= '8') num = k[5] - '0';
            if (num < 1 || num > kNumMacro) { err = "unknown macro '" + k + "' in phrase macros (expected 1..8 or macro1..macro8)."; return false; }
            if (v.kind != JsonValue::Kind::Number || v.number < 0.0 || v.number > 1.0) {
                err = "phrase macro '" + k + "' value must be a number in [0, 1].";
                return false;
            }
            out.macros.emplace_back(num - 1, (float) v.number);
        }
    }
    if (const auto* lp = root.find("loop")) {
        if (lp->kind != JsonValue::Kind::Object) { err = "phrase loop must be an object with beats and times."; return false; }
        for (const auto& [k, _] : lp->obj) if (k != "beats" && k != "times") { err = "unknown field '" + k + "' in phrase loop."; return false; }
        const auto* b = lp->find("beats"); const auto* t = lp->find("times");
        if (! b || b->kind != JsonValue::Kind::Number || ! (b->number > 0.0)) { err = "phrase loop.beats must be a number > 0."; return false; }
        if (! t || t->kind != JsonValue::Kind::Number || t->number < 1.0 || std::abs(t->number - std::round(t->number)) > 1e-6) {
            err = "phrase loop.times must be a whole number >= 1.";
            return false;
        }
        out.hasLoop = true; out.loopBeats = b->number; out.loopPasses = (int) std::round(t->number);
    }
    if (const auto* ns = root.find("notes")) {
        if (ns->kind != JsonValue::Kind::Array) { err = "phrase notes must be an array."; return false; }
        for (size_t i = 0; i < ns->arr.size(); ++i) {
            const auto& item = ns->arr[i];
            if (item.kind != JsonValue::Kind::Object) { err = "phrase notes[" + std::to_string(i) + "] must be an object."; return false; }
            for (const auto& [k, _] : item.obj) {
                if (k != "note" && k != "start" && k != "length" && k != "vel" && k != "velocity") {
                    err = "unknown field '" + k + "' in phrase notes[" + std::to_string(i) + "].";
                    return false;
                }
            }
            const auto* nv = item.find("note");
            const auto* sv = item.find("start");
            const auto* lv = item.find("length");
            if (! nv || nv->kind != JsonValue::Kind::Number || nv->number < 0.0 || nv->number > 127.0 || std::abs(nv->number - std::round(nv->number)) > 1e-6) {
                err = "phrase notes[" + std::to_string(i) + "].note must be an integer in [0, 127].";
                return false;
            }
            if (! sv || sv->kind != JsonValue::Kind::Number || sv->number < 0.0) {
                err = "phrase notes[" + std::to_string(i) + "].start must be a number >= 0.";
                return false;
            }
            if (! lv || lv->kind != JsonValue::Kind::Number || ! (lv->number > 0.0)) {
                err = "phrase notes[" + std::to_string(i) + "].length must be a number > 0.";
                return false;
            }
            float nvel = -1.f;
            const JsonValue* vv = item.find("vel");
            if (! vv) vv = item.find("velocity");
            if (vv) {
                if (vv->kind != JsonValue::Kind::Number || vv->number < 0.0 || vv->number > 1.0) {
                    err = "phrase notes[" + std::to_string(i) + "].vel must be a number in [0, 1].";
                    return false;
                }
                nvel = (float) vv->number;
            }
            const double on = sv->number * timeScale;
            const double len = lv->number * timeScale;
            out.notes.push_back({ on, on + len, (int) std::round(nv->number), nvel });
        }
    }
    if (const auto* ms = root.find("moves")) {
        if (ms->kind != JsonValue::Kind::Array) { err = "phrase moves must be an array."; return false; }
        for (size_t i = 0; i < ms->arr.size(); ++i) {
            const auto& item = ms->arr[i];
            if (item.kind != JsonValue::Kind::Object) { err = "phrase moves[" + std::to_string(i) + "] must be an object."; return false; }
            for (const auto& [k, _] : item.obj) {
                if (k != "at" && k != "id" && k != "value") {
                    err = "unknown field '" + k + "' in phrase moves[" + std::to_string(i) + "].";
                    return false;
                }
            }
            const auto* av = item.find("at");
            const auto* iv = item.find("id");
            const auto* vv = item.find("value");
            if (! av || av->kind != JsonValue::Kind::Number || av->number < 0.0) {
                err = "phrase moves[" + std::to_string(i) + "].at must be a number >= 0.";
                return false;
            }
            if (! iv || iv->kind != JsonValue::Kind::String || iv->str.empty()) {
                err = "phrase moves[" + std::to_string(i) + "].id must be a non-empty string.";
                return false;
            }
            if (! vv) { err = "phrase moves[" + std::to_string(i) + "] is missing value."; return false; }

            const std::string& id = iv->str;
            int param = -99;
            float parsed = 0.f;
            if (id == "bend" || id == "wheel" || id == "pedal") {
                param = (id == "bend") ? -1 : (id == "wheel" ? -2 : -3);
                const double lo = (id == "bend") ? -1.0 : 0.0;
                if (vv->kind == JsonValue::Kind::Number) {
                    if (vv->number < lo - 1e-5 || vv->number > 1.0 + 1e-5) {
                        err = "phrase move value " + fmtNum(vv->number) + " for " + id + " is outside range [" + fmtNum(lo) + ", 1].";
                        return false;
                    }
                    parsed = (float) std::clamp(vv->number, lo, 1.0);
                } else if (vv->kind == JsonValue::Kind::String) {
                    if (! parseStrictFraction(vv->str, lo, 1.0, id, parsed, err)) return false;
                } else {
                    err = "phrase move value for " + id + " must be a number or string.";
                    return false;
                }
            } else {
                param = paramIndex(id);
                if (param < 0) { err = "unknown id '" + id + "' in phrase moves[" + std::to_string(i) + "]."; return false; }
                const auto& def = paramDef(param);
                if (vv->kind == JsonValue::Kind::Bool) {
                    if (def.curve != Curve::Bool) { err = "boolean value is not valid for non-boolean parameter " + id + "."; return false; }
                    parsed = vv->boolean ? 1.f : 0.f;
                } else if (vv->kind == JsonValue::Kind::Number) {
                    if (def.curve == Curve::Choice) { err = "choice parameter " + id + " requires a choice name string, not a number."; return false; }
                    if (def.curve == Curve::Bool) {
                        if (vv->number == 0.0) parsed = 0.f;
                        else if (vv->number == 1.0) parsed = 1.f;
                        else { err = "boolean parameter " + id + " requires true/false or 0/1."; return false; }
                    } else if (! parseStrictValue(param, fmtNum(vv->number), parsed, err)) {
                        return false;
                    }
                } else if (vv->kind == JsonValue::Kind::String) {
                    if (! parseStrictValue(param, vv->str, parsed, err)) return false;
                } else {
                    err = "invalid value type for " + id + " in phrase moves[" + std::to_string(i) + "].";
                    return false;
                }
            }
            out.moves.push_back({ av->number * timeScale, param, parsed });
        }
    }
    return true;
}

} // namespace ichor::lab
