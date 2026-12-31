#include "Patch.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace ichor {
namespace {

std::string_view trim(std::string_view s) {
    while (! s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (! s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}
std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> r;
    while (true) {
        const auto p = s.find(sep);
        r.push_back(trim(s.substr(0, p)));
        if (p == std::string_view::npos) return r;
        s.remove_prefix(p + 1);
    }
}
bool number(std::string_view s, float& out) {
    const std::string t(trim(s));
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    if (t.empty() || *end != 0 || ! std::isfinite(v)) return false;
    out = (float) v;
    return true;
}
std::string num(float v) { char b[48]; std::snprintf(b, sizeof b, "%.9g", (double) v); return b; }

// Hosts and knobs hold NORMALISED floats, so plain values pick up rounding noise on every trip. Writing the shortest
// decimal that lands on the same knob position keeps files readable and makes save/load/save a fixed point.
bool samePosition(int i, float a, float b) { return std::abs(toNorm(i, a) - toNorm(i, b)) <= 1.5e-7f; }
std::string rawValue(int i, float v) {
    const auto& d = paramDef(i);
    if (d.curve == Curve::Choice || d.curve == Curve::Bool) return formatValue(i, v);
    char b[48];
    for (int digits = 2; digits < 9; ++digits) {
        std::snprintf(b, sizeof b, "%.*g", digits, (double) v);
        if (samePosition(i, std::strtof(b, nullptr), v)) return b;
    }
    return num(v);
}
std::string oneLine(std::string s) { for (auto& c : s) if (c == '\n' || c == '\r') c = ' '; return s; }

float bend(float t, float c) {
    if (std::abs(c) < 1e-3f) return t;
    const float k = c * 8.f;
    return (std::exp(k * t) - 1.f) / (std::exp(k) - 1.f);
}

} // namespace

float shapeEval(const LfoShape& s, float x) {
    const auto& p = s.pts;
    if (p.empty()) return 0;
    if (x <= p.front().x) return p.front().y;
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        if (x < p[i + 1].x) {
            const float w = p[i + 1].x - p[i].x;
            return w <= 1e-6f ? p[i + 1].y : p[i].y + (p[i + 1].y - p[i].y) * bend((x - p[i].x) / w, p[i].c);
        }
    }
    return p.back().y;
}

void LfoTable::bake(const LfoShape& s) {
    for (int i = 0; i <= kSize; ++i) v[(size_t) i] = shapeEval(s, (float) i / (float) kSize);
}

const NameList& LfoShape::names() {
    static const NameList n { "sine", "triangle", "sawup", "sawdown", "square", "pulse25", "sidechain", "stairs4", "stairs8", "trance", "random8", "random16" };
    return n;
}

LfoShape LfoShape::named(std::string_view n) {
    LfoShape s;
    auto stairs = [](int k) { LfoShape r; r.pts.clear();
        for (int i = 0; i < k; ++i) { const float y = (float) i / (float) (k - 1); r.pts.push_back({ (float) i / (float) k, y, 0 }); r.pts.push_back({ (float) (i + 1) / (float) k, y, 0 }); }
        return r; };
    auto random = [](int k, uint32_t seed) { LfoShape r; r.pts.clear();
        for (int i = 0; i < k; ++i) { seed = seed * 1664525u + 1013904223u; const float y = (float) (seed >> 8) / 16777216.f;
            r.pts.push_back({ (float) i / (float) k, y, 0 }); r.pts.push_back({ (float) (i + 1) / (float) k, y, 0 }); }
        return r; };
    if (n == "sine") { s.pts.clear(); for (int i = 0; i <= 16; ++i) { const float x = (float) i / 16.f; s.pts.push_back({ x, 0.5f - 0.5f * std::cos(x * 6.2831853f), 0 }); } }
    else if (n == "sawup") s.pts = { { 0, 0, 0 }, { 1, 1, 0 } };
    else if (n == "sawdown") s.pts = { { 0, 1, 0 }, { 1, 0, 0 } };
    else if (n == "square") s.pts = { { 0, 1, 0 }, { 0.5f, 1, 0 }, { 0.5f, 0, 0 }, { 1, 0, 0 } };
    else if (n == "pulse25") s.pts = { { 0, 1, 0 }, { 0.25f, 1, 0 }, { 0.25f, 0, 0 }, { 1, 0, 0 } };
    else if (n == "sidechain") s.pts = { { 0, 0, 0.25f }, { 0.55f, 1, 0 }, { 1, 1, 0 } };
    else if (n == "stairs4") s = stairs(4);
    else if (n == "stairs8") s = stairs(8);
    else if (n == "random8") s = random(8, 7u);
    else if (n == "random16") s = random(16, 23u);
    else if (n == "trance") { s.pts.clear(); const int pat[8] { 1, 0, 1, 1, 0, 1, 1, 0 };
        for (int i = 0; i < 8; ++i) { s.pts.push_back({ (float) i / 8.f, (float) pat[i], 0 }); s.pts.push_back({ (float) (i + 1) / 8.f, (float) pat[i], 0 }); } }
    return s;
}

Patch::Patch() {
    for (int i = 0; i < kNumParams; ++i) values[(size_t) i] = paramDef(i).def;
    for (int i = 0; i < kNumMacro; ++i) macroNames[(size_t) i] = "Macro " + std::to_string(i + 1);
    using namespace P;
    // The order among older units must never change: patches that use it do not write it down.
    fxOrder = { FxHyper, FxDist, FxCrush, FxFilter, FxDisp, FxMouth, FxGrind, FxDist2, FxFilter2, FxFlanger, FxPhaser, FxChorus, FxShift, FxTrem, FxComp, FxDelay, FxReverb, FxEq, FxUtil };
}

std::string Patch::toText() const {
    Patch init; init.values[(size_t) P::gloMore(P::GmVary)] = sound == 1;        // what fromText assumes when the text says nothing
    std::ostringstream o;
    o << "ichor 1\n" << "name = " << oneLine(name) << "\ncategory = " << oneLine(category) << "\n";
    if (sound != 1) o << "sound = " << sound << "\n";
    if (! author.empty()) o << "author = " << oneLine(author) << "\n";
    if (! description.empty()) o << "desc = " << oneLine(description) << "\n";
    for (int i = 0; i < kNumParams; ++i)
        if (! samePosition(i, values[(size_t) i], init.values[(size_t) i]) && ! (i >= P::AmtBase && i < P::AmtBase + kNumModSlots))
            o << paramDef(i).id << " = " << rawValue(i, values[(size_t) i]) << "\n";
    for (int s = 0; s < kNumModSlots; ++s) {
        const auto& r = routes[(size_t) s];
        const float a = values[(size_t) P::amt(s)];
        if (r == ModRoute {} && std::abs(a) < 1e-6f) continue;
        o << "mod" << (s + 1) << " = " << modSourceInfo(r.source).id << " -> " << (r.dest >= 0 ? paramDef(r.dest).id : "none") << " : " << rawValue(P::amt(s), a);
        if (r.bipolar) o << " bi";
        if (r.aux != SrcNone) o << " aux=" << modSourceInfo(r.aux).id;
        o << "\n";
    }
    for (int i = 0; i < kNumLfo; ++i)
        if (! (lfoShapes[(size_t) i] == init.lfoShapes[(size_t) i])) {
            o << "lfo" << (i + 1) << ".shape = ";
            const auto& pts = lfoShapes[(size_t) i].pts;
            for (size_t k = 0; k < pts.size(); ++k) o << (k ? "; " : "") << num(pts[k].x) << "," << num(pts[k].y) << "," << num(pts[k].c);
            o << "\n";
        }
    for (int i = 0; i < kNumMacro; ++i)
        if (macroNames[(size_t) i] != init.macroNames[(size_t) i]) o << "macro" << (i + 1) << ".name = " << oneLine(macroNames[(size_t) i]) << "\n";
    if (arpSteps != init.arpSteps) {
        o << "arp.steps = ";
        for (int i = 0; i < kArpSteps; ++i) {
            const auto& s = arpSteps[(size_t) i];
            o << (i ? " " : "") << (s.on ? (s.tie ? "t" : "x") : "-") << ":" << num(s.vel) << ":" << s.semis;
        }
        o << "\n";
    }
    for (int i = 0; i < kNumStepLanes; ++i)
        if (const auto& lane = stepLanes[(size_t) i]; ! (lane == init.stepLanes[(size_t) i])) {
            o << "step" << (i + 1) << ".values =";
            for (size_t k = 0; k < lane.v.size(); ++k) o << ' ' << (lane.slide[k] ? "~" : "") << num(lane.v[k]);
            o << "\n";
        }
    if (fxOrder != init.fxOrder) {
        o << "fx.order = ";
        for (int i = 0; i < P::kNumFx; ++i) o << (i ? ", " : "") << fxKey(fxOrder[(size_t) i]);
        o << "\n";
    }
    for (int i = 0; i < kNumOsc; ++i)
        if (const auto& t = tables[(size_t) i]; t != nullptr && t->valid()) o << "osc" << (i + 1) << ".owntable = " << t->toText() << "\n";
    return o.str();
}

// Most sounds were made before the Mouth and the Grinder and name only the effects they use. What a list does not name stands behind it, so these two would come after reverb
// and delay, where they only smear the room. As long as nothing can have played them there, they go in front of the first effect that works with time.
void Patch::placeShapers(const std::array<bool, P::kNumFx>& named) {
    using namespace P;
    std::vector<int> o(fxOrder.begin(), fxOrder.end()), late;
    const auto place = [&](int unit) { return std::find(o.begin(), o.end(), unit); };
    const auto firstTime = [&] { return std::min({ place(FxChorus), place(FxDelay), place(FxReverb) }); };
    for (const int u : { FxMouth, FxGrind }) {
        const int on = fx(u, FxOn);
        const bool plays = values[(size_t) on] >= 0.5f || std::any_of(routes.begin(), routes.end(), [on](const ModRoute& r) { return r.dest == on; });
        if (! named[(size_t) u] && ! plays && place(u) > firstTime()) late.push_back(u);
    }
    for (const int u : late) o.erase(place(u));
    o.insert(firstTime(), late.begin(), late.end());
    std::copy(o.begin(), o.end(), fxOrder.begin());
}

bool Patch::fromText(std::string_view text, std::string* errors) {
    *this = Patch(); sound = 1;
    bool ok = true, header = false, saysVary = false, saysOrder = false;
    std::array<bool, P::kNumFx> named {};
    int lineNo = 0, nextSlot = 0;
    auto fail = [&](const std::string& m) { ok = false; if (errors) *errors += "line " + std::to_string(lineNo) + ": " + m + "\n"; };

    for (auto line : split(text, '\n')) {
        ++lineNo;
        if (line.empty() || line.front() == '#') continue;
        if (! header) {
            header = true;
            if (line == "ichor 1") continue;
            fail("first line must be 'ichor 1'");
            if (line.find('=') == std::string_view::npos) return false;     // not one of ours at all
        }
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) { fail("expected 'key = value'"); continue; }
        const std::string key(trim(line.substr(0, eq)));
        const auto val = trim(line.substr(eq + 1));

        if (key == "name") name = val;
        else if (key == "category") category = val;
        else if (key == "author") author = val;
        else if (key == "sound") sound = std::clamp(std::atoi(std::string(val).c_str()), 1, kSound);
        else if (key == "desc") description = val;
        else if (key.size() > 5 && key.compare(0, 5, "macro") == 0 && key.compare(key.size() - 5, 5, ".name") == 0) {
            const int m = std::atoi(key.c_str() + 5);
            if (m < 1 || m > kNumMacro) fail("bad macro in '" + key + "'"); else macroNames[(size_t) m - 1] = val;
        }
        else if (key.size() == 10 && key.compare(0, 3, "lfo") == 0 && key.compare(4, 6, ".shape") == 0) {
            const int l = key[3] - '0';
            if (l < 1 || l > kNumLfo) { fail("bad LFO in '" + key + "'"); continue; }
            auto& shape = lfoShapes[(size_t) l - 1];
            if (std::find(LfoShape::names().begin(), LfoShape::names().end(), std::string(val)) != LfoShape::names().end()) { shape = LfoShape::named(val); continue; }
            LfoShape s; s.pts.clear();
            bool good = true;
            for (auto pt : split(val, ';')) {
                if (pt.empty()) continue;
                const auto f = split(pt, ',');
                ShapePoint q;
                if (f.size() < 2 || f.size() > 3 || ! number(f[0], q.x) || ! number(f[1], q.y) || (f.size() == 3 && ! number(f[2], q.c))) { good = false; break; }
                q.x = std::clamp(q.x, 0.f, 1.f); q.y = std::clamp(q.y, 0.f, 1.f); q.c = std::clamp(q.c, -1.f, 1.f);
                if (! s.pts.empty() && q.x < s.pts.back().x) { good = false; break; }
                s.pts.push_back(q);
            }
            if (! good || s.pts.size() < 2 || s.pts.size() > (size_t) kMaxShapePoints || s.pts.front().x != 0 || s.pts.back().x != 1)
                fail("bad LFO shape (named shape, or 2-64 ascending 'x,y,curve;' points from x=0 to x=1)");
            else shape = s;
        }
        else if (key.size() == 13 && key.compare(0, 3, "osc") == 0 && key.compare(4, 9, ".owntable") == 0) {
            const int n = key[3] - '0'; auto t = std::make_shared<TableData>();
            if (n < 1 || n > kNumOsc) fail("bad oscillator in '" + key + "'");
            else if (! t->fromText(val)) fail("damaged table in '" + key + "'");
            else tables[(size_t) n - 1] = std::move(t);
        }
        else if (key == "arp.steps") {
            size_t i = 0; bool good = true;
            std::istringstream in { std::string(val) };
            for (std::string tok; in >> tok; ++i) {
                const auto f = split(tok, ':');
                float vel = 1, semis = 0;
                if (i >= (size_t) kArpSteps || f.empty() || (f[0] != "x" && f[0] != "-" && f[0] != "t")
                    || (f.size() > 1 && ! number(f[1], vel)) || (f.size() > 2 && ! number(f[2], semis))) { good = false; break; }
                arpSteps[i] = { f[0] != "-", f[0] == "t", std::clamp(vel, 0.f, 1.f), std::clamp((int) std::lround(semis), -24, 24) };
            }
            if (! good) fail("bad arp.steps (up to 32 of x|-|t with optional :vel:semis)");
        }
        else if (key.size() == 12 && key.compare(0, 4, "step") == 0 && key.compare(5, 7, ".values") == 0) {
            const int l = key[4] - '0';
            if (l < 1 || l > kNumStepLanes) { fail("bad step pattern in '" + key + "'"); continue; }
            StepLane lane; lane.v.fill(0);
            size_t i = 0; bool good = true;
            std::istringstream in { std::string(val) };
            for (std::string tok; in >> tok; ++i) {
                const bool slides = tok.front() == '~';
                float y = 0;
                if (i >= (size_t) kLaneSteps || ! number(std::string_view(tok).substr(slides ? 1 : 0), y)) { good = false; break; }
                lane.v[i] = std::clamp(y, 0.f, 1.f); lane.slide[i] = slides;
            }
            if (! good || i == 0) fail("bad " + key + " (1 to 32 values from 0 to 1, with ~ in front of one that is reached gliding)");
            else stepLanes[(size_t) l - 1] = lane;
        }
        else if (key == "fx.order") {
            std::array<int, P::kNumFx> o {}; size_t n = 0; std::array<bool, P::kNumFx> used {}; bool good = true;
            for (auto k : split(val, ',')) {
                const int f = fxFromKey(k);
                if (f < 0 || used[(size_t) f]) { good = false; fail("fx.order: unknown or repeated '" + std::string(k) + "'"); break; }
                used[(size_t) f] = true; o[n++] = f;
            }
            if (good) { for (int f : fxOrder) if (! used[(size_t) f]) o[n++] = f; fxOrder = o; named = used; saysOrder = true; }
        }
        else if (key.compare(0, 3, "mod") == 0 && key.find('.') == std::string::npos) {
            int slot = nextSlot;
            if (key.size() > 3) slot = std::atoi(key.c_str() + 3) - 1;
            if (slot < 0 || slot >= kNumModSlots) { fail("mod slot out of range in '" + key + "'"); continue; }
            nextSlot = slot + 1;
            const auto arrow = val.find("->"), colon = val.rfind(':');
            if (arrow == std::string_view::npos || colon == std::string_view::npos || colon < arrow) { fail("expected 'mod = source -> dest : amount [bi] [aux=source]'"); continue; }
            ModRoute r;
            const auto src = trim(val.substr(0, arrow)), dst = trim(val.substr(arrow + 2, colon - arrow - 2));
            r.source = modSourceFromId(src);
            if (r.source == SrcNone && src != "none") { fail("unknown mod source '" + std::string(src) + "'"); continue; }
            r.dest = paramIndex(dst);
            if (r.dest < 0 && dst != "none") { fail("unknown mod destination '" + std::string(dst) + "'"); continue; }
            if (r.dest >= 0 && ! paramDef(r.dest).modulatable) { fail("'" + std::string(dst) + "' cannot be modulated"); continue; }
            std::istringstream in { std::string(val.substr(colon + 1)) };
            std::string tok; float a = 0; bool good = bool(in >> tok) && number(tok, a);
            while (good && in >> tok) {
                if (tok == "bi") r.bipolar = true;
                else if (tok.compare(0, 4, "aux=") == 0 && modSourceFromId(tok.substr(4)) != SrcNone) r.aux = modSourceFromId(tok.substr(4));
                else good = false;
            }
            if (! good) { fail("bad mod amount/flags"); continue; }
            routes[(size_t) slot] = r;
            values[(size_t) P::amt(slot)] = std::clamp(a, -1.f, 1.f);
        }
        else if (const int i = paramIndex(key); i >= 0) {
            if (const auto v = parseValue(i, val)) {
                saysVary |= i == P::gloMore(P::GmVary);
                float raw = 0;
                if (! paramDef(i).choices && number(val, raw) && (raw < paramDef(i).min - 1e-4f || raw > paramDef(i).max + 1e-4f))
                    fail(key + ": " + std::string(val) + " is outside " + num(paramDef(i).min) + ".." + num(paramDef(i).max));
                values[(size_t) i] = toPlain(i, toNorm(i, *v));
                if (! paramDef(i).stepped()) values[(size_t) i] = *v;
            }
            else fail("bad value '" + std::string(val) + "' for " + key);
        }
        else fail("unknown key '" + key + "'");
    }
    if (saysOrder) placeShapers(named);
    if (sound == 1 && ! saysVary) values[(size_t) P::gloMore(P::GmVary)] = 1;             // as it was when it was saved
    if (! header) fail("empty patch");
    return ok;
}

} // namespace ichor
