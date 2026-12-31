// Core contract: parameter mapping and patch round-trips.
#include "core/Patch.h"
#include <cmath>
#include <cstdio>
#include <set>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

int main() {
    std::set<std::string> ids, names;
    for (int i = 0; i < kNumParams; ++i) {
        const auto& d = paramDef(i);
        CHECK(ids.insert(d.id).second, "duplicate id %s", d.id.c_str());
        CHECK(names.insert(d.name).second, "duplicate name %s", d.name.c_str());
        CHECK(paramIndex(d.id) == i, "index %s", d.id.c_str());
        CHECK(std::abs(toPlain(i, toNorm(i, d.def)) - d.def) <= 1e-3f * std::max(1.f, std::abs(d.def)), "default roundtrip %s", d.id.c_str());
        for (float n : { 0.f, 0.13f, 0.5f, 0.77f, 1.f }) {
            const float v = toPlain(i, n);
            CHECK(v >= d.min - 1e-3f * std::abs(d.min) && v <= d.max * 1.0001f + 1e-6f, "range %s", d.id.c_str());
            CHECK(std::abs(toPlain(i, toNorm(i, v)) - v) <= 2e-3f * std::max(1.f, std::abs(v)), "roundtrip %s at %f", d.id.c_str(), n);
            const auto back = parseValue(i, formatValue(i, v));
            CHECK(back.has_value(), "format/parse %s '%s'", d.id.c_str(), formatValue(i, v).c_str());
        }
    }
    for (float n : { NAN, -3.f, 9.f }) CHECK(std::isfinite(toPlain(5, n)), "non-finite input");

    // full random round trip through text
    Patch p; uint32_t s = 1;
    auto rnd = [&] { s = s * 1664525u + 1013904223u; return (float) (s >> 8) / 16777216.f; };
    for (int i = 0; i < kNumParams; ++i) p.values[(size_t) i] = toPlain(i, rnd());
    for (int k = 0; k < kNumModSlots; ++k) { int d; do d = (int) (rnd() * (kNumParams - 1)); while (! paramDef(d).modulatable);
        p.routes[(size_t) k] = { 1 + (int) (rnd() * (kNumSources - 2)), d, (int) (rnd() * (kNumSources - 1)), rnd() > .5f }; }
    for (int i = 0; i < kNumLfo; ++i) p.lfoShapes[(size_t) i] = LfoShape::named(LfoShape::names()[(size_t) i]);
    for (auto& a : p.arpSteps) a = { rnd() > .3f, false, rnd(), (int) (rnd() * 24) - 12 };
    std::swap(p.fxOrder[0], p.fxOrder[9]); p.name = "Round = Trip"; p.macroNames[2] = "WOBBLE";
    Patch q; std::string err;
    CHECK(q.fromText(p.toText(), &err), "%s", err.c_str());
    for (int i = 0; i < kNumParams; ++i) CHECK(std::abs(toNorm(i, q.values[(size_t) i]) - toNorm(i, p.values[(size_t) i])) <= 2e-7f, "value %s %.9g %.9g", paramDef(i).id.c_str(), p.values[(size_t) i], q.values[(size_t) i]);
    CHECK(q.routes == p.routes && q.lfoShapes == p.lfoShapes && q.arpSteps == p.arpSteps && q.fxOrder == p.fxOrder, "structure");
    CHECK(q.name == p.name && q.macroNames == p.macroNames, "names");

    // Through a host: plain -> normalised -> plain -> text must settle after one pass.
    for (int i = 0; i < kNumParams; ++i) q.values[(size_t) i] = toPlain(i, toNorm(i, q.values[(size_t) i]));
    const auto first = q.toText(); Patch again; CHECK(again.fromText(first), "reparse");
    for (int i = 0; i < kNumParams; ++i) again.values[(size_t) i] = toPlain(i, toNorm(i, again.values[(size_t) i]));
    CHECK(again.toText() == first, "text is not a fixed point");

    err.clear();
    CHECK(! q.fromText("ichor 1\nosc1.cutoff = banana\nnope = 3\nosc1.level = 0.5\nmod = lfo9 -> osc1.pos : 1\nosc1.level = 7", &err), "should fail");
    CHECK(q.values[(size_t) P::osc(0, P::OscLevel)] == 1.f, "clamped");
    CHECK(! q.fromText("\x00\x01garbage", nullptr), "garbage");
    // Where the Mouth and the Grinder stand in a sound that does not know them
    {
        using namespace P;
        auto load = [&](const std::string& lines) { Patch x; std::string e; CHECK(x.fromText("ichor 1\nsound = 2\n" + lines, &e), "%s", e.c_str()); return x; };
        auto keys = [](const Patch& x) { std::string r; for (int u : x.fxOrder) (r += r.empty() ? "" : " ") += fxKey(u); return r; };
        auto expect = [&](const char* what, const std::string& lines, const std::string& want) {
            const auto x = load(lines); const auto have = keys(x); CHECK(have == want, "%s: %s, not %s", what, have.c_str(), want.c_str());
            CHECK(keys(load(x.toText().substr(8))) == have, "%s: another order after saving", what);
        };
        const std::string rest = "hyper crush filter disp dist2 filter2 flanger phaser chorus shift trem comp ";
        expect("before the delay", "fx.order = dist, delay, reverb, util", "dist mouth grind delay reverb util " + rest + "eq");
        expect("before the reverb, not after the EQ", "fx.order = reverb, dist, eq", "mouth grind reverb dist eq hyper crush filter disp dist2 filter2 flanger phaser chorus shift trem comp delay util");
        expect("a list without time effects: as it was", "fx.order = dist, eq", "dist eq hyper crush filter disp mouth grind dist2 filter2 flanger phaser chorus shift trem comp delay reverb util");
        expect("no list: as it was", "fx.delay.on = On", keys(Patch()));
        // whatever can already be heard at its place stays there, whichever line comes first
        const std::string old = "dist delay reverb hyper crush filter disp mouth grind dist2 filter2 flanger phaser chorus shift trem comp eq util";
        expect("both on", "fx.mouth.on = On\nfx.order = dist, delay, reverb\nfx.grind.on = On", old);
        expect("switched on by a route", "fx.order = dist, delay, reverb\nmod = macro1 -> fx.mouth.on : 1\nmod = macro2 -> fx.grind.on : 1", old);
        expect("only the Grinder on", "fx.order = dist, delay, reverb\nfx.grind.on = On", "dist mouth delay reverb hyper crush filter disp grind dist2 filter2 flanger phaser chorus shift trem comp eq util");
        expect("saved by 1.2.0 with both off", "fx.order = dist, delay, reverb, hyper, crush, filter, disp, mouth, grind, dist2, filter2, flanger, phaser, chorus, shift, trem, comp, eq, util", old);
        expect("the player put the Mouth last", "fx.order = dist, delay, reverb, mouth", "dist grind delay reverb mouth hyper crush filter disp dist2 filter2 flanger phaser chorus shift trem comp eq util");
    }
    std::printf("%d params, %d failures\n", kNumParams, fails);
    return fails != 0;
}
