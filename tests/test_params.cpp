// Parameters are for good: the ones that were released keep their place, name, default, range, curve and lists. The stored table is the judge, never the source.
#include "params_table.h"
#include "core/Patch.h"
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace ichor;
static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL  "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string joined(const NameList* n) { std::string s; if (n != nullptr) for (const auto& c : *n) (s += s.empty() ? "" : "|") += c; return s; }
// The last digits of exp and pow differ between processors; nothing else may.
static bool same(float a, float b) { return std::abs(a - b) <= 2e-6f * std::max(std::abs(a), std::abs(b)); }

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--new") == 0) {
        for (int i = stored::kCount; i < kNumParams; ++i) {
            const auto& d = paramDef(i);
            std::printf("%s | %s | curve %d | unit %d | %.9g .. %.9g, default %.9g | exponent %.9g | modulatable %d | at 0.25, 0.5, 0.8: %.9g %.9g %.9g | %s\n", d.id.c_str(), d.name.c_str(), (int) d.curve, (int) d.unit, (double) d.min, (double) d.max, (double) d.def,
                        (double) d.exponent, d.modulatable, (double) toPlain(i, 0.25f), (double) toPlain(i, 0.5f), (double) toPlain(i, 0.8f), joined(d.choices).c_str());
        }
        return 0;
    }
    CHECK(kNumParams >= stored::kCount, "%d parameters are gone", stored::kCount - kNumParams);
    if (kNumParams > stored::kCount) std::printf("note: %d parameters are newer than the table; add them when they are released (--new)\n", kNumParams - stored::kCount);

    const Patch init;
    for (int i = 0; i < std::min(kNumParams, stored::kCount); ++i) {
        const auto& d = paramDef(i); const auto& s = stored::kRows[i]; const char* id = s.id;
        CHECK(d.id == s.id, "place %d is %s, was %s", i, d.id.c_str(), id);
        if (d.id != s.id) continue;
        CHECK(d.name == s.name, "%s is called '%s', was '%s'", id, d.name.c_str(), s.name);
        CHECK(d.def == s.def, "%s starts at %.9g, did at %.9g", id, (double) d.def, (double) s.def);
        CHECK(same(init.values[(size_t) i], s.def), "%s is %.9g in Init, was %.9g", id, (double) init.values[(size_t) i], (double) s.def);
        CHECK(d.min == s.min && d.max == s.max, "%s goes from %.9g to %.9g, went from %.9g to %.9g", id, (double) d.min, (double) d.max, (double) s.min, (double) s.max);
        CHECK(d.curve == s.curve && d.exponent == s.exponent, "%s has another curve", id);
        CHECK(d.unit == s.unit, "%s has another unit", id);
        CHECK(d.modulatable == s.modulatable, "%s can%s be modulated, which is new", id, d.modulatable ? "" : "not");
        CHECK(joined(d.choices) == (s.list >= 0 ? stored::kLists[s.list] : ""), "%s offers another list: %s", id, joined(d.choices).c_str());
        const std::pair<float, float> points[] { { 0.25f, s.at25 }, { 0.5f, s.at50 }, { 0.8f, s.at80 } };
        for (const auto& [norm, was] : points) CHECK(same(toPlain(i, norm), was), "%s at %.2f is %.9g, was %.9g", id, (double) norm, (double) toPlain(i, norm), (double) was);
        CHECK(std::abs(toPlain(i, defaultNorm(i)) - s.def) <= 1e-6f * (s.max - s.min), "%s: a host does not come back to the default", id);
    }
    std::printf("%d stored parameters, %d failures\n", stored::kCount, fails);
    return fails != 0;
}
