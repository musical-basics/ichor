// L0 parameter catalog JSON, L1 strict patch edits, matrix routing by name, and JSON phrase rendering.
#include "../tools/cli_lab.h"
#include "dsp/Engine.h"
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>

using namespace ichor;
using namespace ichor::lab;

static int fails = 0;
#define CHECK(c, ...) do { if (! (c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> lines;
    std::istringstream iss(s);
    for (std::string line; std::getline(iss, line);) lines.push_back(line);
    return lines;
}

static void renderPhrase(const Patch& p, const PhraseData& ph, std::vector<float>& outL, std::vector<float>& outR) {
    constexpr double kSr = 48000.0;
    const double bpm = ph.hasBpm ? ph.bpm : 120.0;
    const double tail = ph.hasTail ? ph.tail : 0.5;
    const float defVel = ph.hasVel ? ph.vel : 0.8f;
    const float wheel = ph.hasWheel ? ph.wheel : 0.f;

    Patch rp = p;
    for (const auto& [m, v] : ph.macros) rp.values[(size_t) P::macro(m)] = v;

    double end = 0.0;
    for (const auto& n : ph.notes) end = std::max(end, n.off);
    const double length = end + tail;
    const int total = (int) (length * kSr);
    outL.assign((size_t) total, 0.f);
    outR.assign((size_t) total, 0.f);

    auto moves = ph.moves;
    std::stable_sort(moves.begin(), moves.end(), [](const PhraseMove& a, const PhraseMove& b) { return a.at < b.at; });

    struct Ev { int t; NoteEvent e; };
    std::vector<Ev> evs { { 0, { 0, NoteEvent::ModWheel, 0, wheel } } };
    for (const auto& n : ph.notes) {
        const float v = n.vel >= 0.f ? n.vel : defVel;
        evs.push_back({ (int) (n.on * kSr), { 0, NoteEvent::On, n.note, v } });
        evs.push_back({ (int) (n.off * kSr), { 0, NoteEvent::Off, n.note, 0.f } });
    }
    for (const auto& m : moves) {
        if (m.param < 0) evs.push_back({ (int) (m.at * kSr), { 0, m.param == -1 ? NoteEvent::PitchBend : NoteEvent::ModWheel, 0, m.value } });
    }
    std::stable_sort(evs.begin(), evs.end(), [](const Ev& x, const Ev& y) { return x.t != y.t ? x.t < y.t : x.e.type == NoteEvent::Off && y.e.type == NoteEvent::On; });

    auto eng = std::make_unique<Engine>();
    eng->prepare(kSr);
    eng->loadPatch(rp);
    auto list = std::make_unique<EventList>();
    Transport t; t.bpm = bpm; t.playing = true;
    size_t k = 0, mi = 0;
    constexpr int block = 256;
    for (int pos = 0, n = 0; pos < total; pos += n) {
        for (; mi < moves.size() && (int) (moves[mi].at * kSr) <= pos; ++mi)
            if (moves[mi].param >= 0) eng->setParamNorm(moves[mi].param, toNorm(moves[mi].param, moves[mi].value));
        n = std::min(block, total - pos);
        if (mi < moves.size()) n = std::min(n, std::max(1, (int) (moves[mi].at * kSr) - pos));
        list->clear();
        while (k < evs.size() && evs[k].t < pos + n) { auto x = evs[k++]; x.e.offset = x.t - pos; list->push(x.e); }
        t.ppq = pos / kSr * bpm / 60.0;
        eng->process(outL.data() + pos, outR.data() + pos, n, *list, t);
    }
}

int main() {
    // 1. L0 JSON parameter catalog
    const std::string jsonText = paramsToJson();
    JsonValue root;
    std::string err;
    CHECK(parseJson(jsonText, root, err), "params JSON parse: %s", err.c_str());
    CHECK(root.kind == JsonValue::Kind::Object, "root must be object");
    if (root.kind == JsonValue::Kind::Object) {
        const auto* ver = root.find("version");
        const auto* cnt = root.find("count");
        const auto* sv  = root.find("sound_version");
        const auto* srcs = root.find("mod_sources");
        const auto* fxs = root.find("fx_units");
        const auto* params = root.find("params");
        CHECK(ver && ver->kind == JsonValue::Kind::Number && ver->number == kParamListVersion, "version");
        CHECK(cnt && cnt->kind == JsonValue::Kind::Number && cnt->number == kNumParams, "count");
        CHECK(sv && sv->kind == JsonValue::Kind::Number && sv->number == kSound, "sound_version");
        CHECK(srcs && srcs->kind == JsonValue::Kind::Array && srcs->arr.size() == (size_t) (kNumSources - 1), "mod_sources");
        CHECK(fxs && fxs->kind == JsonValue::Kind::Array && fxs->arr.size() == (size_t) P::kNumFx, "fx_units");
        CHECK(params && params->kind == JsonValue::Kind::Array && params->arr.size() == (size_t) kNumParams, "params count");

        if (params && params->kind == JsonValue::Kind::Array && params->arr.size() == (size_t) kNumParams) {
            std::set<std::string> seenIds;
            for (int i = 0; i < kNumParams; ++i) {
                const auto& d = paramDef(i);
                const auto& obj = params->arr[(size_t) i];
                const auto* id = obj.find("id");
                const auto* name = obj.find("name");
                const auto* group = obj.find("group");
                const auto* type = obj.find("type");
                const auto* range = obj.find("range");
                const auto* step = obj.find("step");
                const auto* def = obj.find("default");
                const auto* unit = obj.find("unit");
                const auto* origin = obj.find("origin");
                const auto* ref = obj.find("reference");
                const auto* scale = obj.find("scale");
                const auto* choices = obj.find("choices");
                const auto* mod = obj.find("modulatable");

                CHECK(id && id->kind == JsonValue::Kind::String && id->str == d.id, "id %d", i);
                CHECK(id && seenIds.insert(id->str).second, "unique id %s", d.id.c_str());
                CHECK(name && name->kind == JsonValue::Kind::String && name->str == d.name, "name %s", d.id.c_str());
                CHECK(group && group->kind == JsonValue::Kind::String && group->str == d.section, "group %s", d.id.c_str());
                CHECK(type && type->kind == JsonValue::Kind::String && type->str == paramTypeName(d), "type %s", d.id.c_str());
                CHECK(range && range->kind == JsonValue::Kind::Array && range->arr.size() == 2, "range %s", d.id.c_str());
                if (range && range->arr.size() == 2) {
                    CHECK(std::abs(range->arr[0].number - (double) d.min) <= 1e-4 * std::max(1.0, std::abs((double) d.min)), "min %s", d.id.c_str());
                    CHECK(std::abs(range->arr[1].number - (double) d.max) <= 1e-4 * std::max(1.0, std::abs((double) d.max)), "max %s", d.id.c_str());
                }
                CHECK(step && (d.stepped() ? (step->kind == JsonValue::Kind::Number && step->number == 1.0) : (step->kind == JsonValue::Kind::Null)), "step %s", d.id.c_str());
                CHECK(def != nullptr, "default %s", d.id.c_str());
                if (def) {
                    if (d.curve == Curve::Choice) CHECK(def->kind == JsonValue::Kind::String && def->str == (*d.choices)[(size_t) std::lround(d.def)], "choice def %s", d.id.c_str());
                    else if (d.curve == Curve::Bool) CHECK(def->kind == JsonValue::Kind::Bool && def->boolean == (d.def >= 0.5f), "bool def %s", d.id.c_str());
                    else CHECK(def->kind == JsonValue::Kind::Number && std::abs(def->number - (double) d.def) <= 1e-4 * std::max(1.0, std::abs((double) d.def)), "num def %s", d.id.c_str());
                }
                CHECK(unit && unit->kind == JsonValue::Kind::String && ! unit->str.empty(), "unit %s", d.id.c_str());
                CHECK(origin && (d.curve == Curve::Choice || d.curve == Curve::Bool ? origin->kind == JsonValue::Kind::Null : origin->kind == JsonValue::Kind::Number), "origin %s", d.id.c_str());
                CHECK(ref && ref->kind == JsonValue::Kind::String && ref->str.size() >= 10, "reference %s", d.id.c_str());
                CHECK(scale && scale->kind == JsonValue::Kind::Object && scale->find("kind") && scale->find("formula"), "scale %s", d.id.c_str());
                if (d.curve == Curve::Pow && scale) {
                    const auto* ex = scale->find("exponent");
                    CHECK(ex && ex->kind == JsonValue::Kind::Number && std::abs(ex->number - (double) d.exponent) < 1e-5, "pow exponent %s", d.id.c_str());
                }
                if (d.choices) {
                    CHECK(choices && choices->kind == JsonValue::Kind::Array && choices->arr.size() == d.choices->size(), "choices %s", d.id.c_str());
                } else {
                    CHECK(choices && choices->kind == JsonValue::Kind::Null, "null choices %s", d.id.c_str());
                }
                CHECK(mod && mod->kind == JsonValue::Kind::Bool && mod->boolean == d.modulatable, "modulatable %s", d.id.c_str());
            }
        }
    }

    // 2. Strict L1 value parsing: valid & invalid units, ranges, types
    float v = 0.f;
    CHECK(parseStrictValue(paramIndex("osc1.cutoff"), "850", v, err) && std::abs(v - 850.f) < 1e-4f, "bare Hz");
    CHECK(parseStrictValue(paramIndex("osc1.cutoff"), "1.2 kHz", v, err) && std::abs(v - 1200.f) < 1e-3f, "kHz");
    CHECK(! parseStrictValue(paramIndex("osc1.cutoff"), "500ms", v, err), "wrong unit ms on Hz");
    CHECK(! parseStrictValue(paramIndex("osc1.cutoff"), "10dB", v, err), "wrong unit dB on Hz");
    CHECK(! parseStrictValue(paramIndex("osc1.cutoff"), "50%", v, err), "wrong unit %% on Hz");
    CHECK(! parseStrictValue(paramIndex("osc1.cutoff"), "10", v, err), "below min Hz");
    CHECK(! parseStrictValue(paramIndex("osc1.cutoff"), "25000", v, err), "above max Hz");

    CHECK(parseStrictValue(paramIndex("global.volume"), "-14 dB", v, err) && std::abs(v - (-14.f)) < 1e-4f, "dB");
    CHECK(! parseStrictValue(paramIndex("global.volume"), "-14 Hz", v, err), "wrong unit Hz on dB");
    CHECK(! parseStrictValue(paramIndex("global.volume"), "-70", v, err), "below min dB");
    CHECK(! parseStrictValue(paramIndex("global.volume"), "18", v, err), "above max dB");

    CHECK(parseStrictValue(paramIndex("env1.attack"), "25 ms", v, err) && std::abs(v - 0.025f) < 1e-5f, "ms");
    CHECK(parseStrictValue(paramIndex("env1.attack"), "0.5 s", v, err) && std::abs(v - 0.5f) < 1e-5f, "s");
    CHECK(! parseStrictValue(paramIndex("env1.attack"), "25 Hz", v, err), "wrong unit Hz on Sec");

    CHECK(parseStrictValue(paramIndex("osc1.level"), "50%", v, err) && std::abs(v - 0.5f) < 1e-5f, "percent");
    CHECK(! parseStrictValue(paramIndex("osc1.level"), "120%", v, err), "above max percent");
    CHECK(! parseStrictValue(paramIndex("osc1.level"), "0.5 dB", v, err), "wrong unit dB on percent");

    CHECK(parseStrictValue(paramIndex("osc1.octave"), "-2 oct", v, err) && v == -2.f, "octave");
    CHECK(! parseStrictValue(paramIndex("osc1.octave"), "1.5", v, err), "fractional int");
    CHECK(! parseStrictValue(paramIndex("osc1.octave"), "6", v, err), "out of range int");
    CHECK(! parseStrictValue(paramIndex("osc1.octave"), "2 st", v, err), "wrong unit st on oct");

    CHECK(parseStrictValue(paramIndex("osc1.pan"), "C", v, err) && v == 0.f, "pan C");
    CHECK(parseStrictValue(paramIndex("osc1.pan"), "25 L", v, err) && std::abs(v - (-0.5f)) < 1e-4f, "pan L");
    CHECK(! parseStrictValue(paramIndex("osc1.pan"), "75 L", v, err), "pan out of range");

    CHECK(parseStrictValue(paramIndex("fx.crush.bits"), "6 bits", v, err) && v == 6.f, "bits");
    CHECK(! parseStrictValue(paramIndex("fx.crush.bits"), "6 Hz", v, err), "wrong unit on bits");

    CHECK(parseStrictValue(paramIndex("osc1.table"), "Growl 1", v, err), "choice name");
    CHECK(! parseStrictValue(paramIndex("osc1.table"), "0", v, err), "bare index on choice rejected");
    CHECK(! parseStrictValue(paramIndex("osc1.table"), "NotATable", v, err), "unknown choice");

    CHECK(parseStrictValue(paramIndex("osc1.on"), "Off", v, err) && v == 0.f, "bool Off");
    CHECK(parseStrictValue(paramIndex("osc1.on"), "true", v, err) && v == 1.f, "bool true");
    CHECK(! parseStrictValue(paramIndex("osc1.on"), "maybe", v, err), "bad bool");

    // 3. L1 --expect, --set, single-parameter isolation, and fixed-point save/load/save
    Patch base;
    base.name = "Growl Lab Base";
    base.category = "Bass";
    base.values[(size_t) P::glo(P::GloVolume)] = -17.f;
    base.values[(size_t) P::osc(0, P::OscCutoff)] = 850.f;
    base.values[(size_t) P::osc(0, P::OscFiltOn)] = 1.f;
    base.values[(size_t) P::fx(P::FxDist, P::FxOn)] = 1.f;
    base.values[(size_t) P::fx(P::FxDist, P::DistDrive)] = 0.35f;
    base.routes[0] = { SrcLfo1, P::osc(0, P::OscCutoff), SrcNone, false };
    base.values[(size_t) P::amt(0)] = 0.4f;
    base.routes[1] = { SrcLfo1, P::osc(0, P::OscPos), SrcModWheel, true };
    base.values[(size_t) P::amt(1)] = 0.5f;
    base.lfoShapes[0] = LfoShape::named("sawdown");
    base.macroNames[0] = "GROWL";

    const std::string baseText = canonicalPatchText(base);
    Patch reloadedBase;
    CHECK(reloadedBase.fromText(baseText, &err), "reload canonical base: %s", err.c_str());
    CHECK(canonicalPatchText(reloadedBase) == baseText, "canonical fixed point on base");

    // Expect failure refuses and leaves target untouched
    Patch edited = reloadedBase;
    CHECK(! applyEdits(reloadedBase, edited, { { "global.volume", "-14 dB" } }, { { EditOp::Kind::Set, "global.volume", "-10 dB" } }, err), "unmet expect refuses");
    CHECK(edited.values[(size_t) P::glo(P::GloVolume)] == -17.f, "untouched on refusal");

    // Expect success + single parameter edit (-17 dB -> -14 dB)
    CHECK(applyEdits(reloadedBase, edited, { { "global.volume", "-17 dB" } }, { { EditOp::Kind::Set, "global.volume", "-14 dB" } }, err), "expect+set succeeds: %s", err.c_str());
    for (int i = 0; i < kNumParams; ++i) {
        if (i == P::glo(P::GloVolume)) CHECK(std::abs(edited.values[(size_t) i] - (-14.f)) < 1e-5f, "volume changed");
        else CHECK(edited.values[(size_t) i] == reloadedBase.values[(size_t) i], "param %s unexpectedly changed", paramDef(i).id.c_str());
    }
    CHECK(edited.routes == reloadedBase.routes && edited.lfoShapes == reloadedBase.lfoShapes
          && edited.macroNames == reloadedBase.macroNames && edited.arpSteps == reloadedBase.arpSteps
          && edited.fxOrder == reloadedBase.fxOrder && edited.sound == reloadedBase.sound, "non-param state unchanged");

    // Verify diff between saved texts is strictly 1 line
    const std::string editedText = canonicalPatchText(edited);
    const auto linesA = splitLines(baseText), linesB = splitLines(editedText);
    CHECK(linesA.size() == linesB.size(), "same line count");
    int diffLines = 0;
    for (size_t i = 0; i < std::min(linesA.size(), linesB.size()); ++i) {
        if (linesA[i] != linesB[i]) {
            ++diffLines;
            CHECK(linesA[i] == "global.volume = -17" && linesB[i] == "global.volume = -14", "diff line: '%s' vs '%s'", linesA[i].c_str(), linesB[i].c_str());
        }
    }
    CHECK(diffLines == 1, "expected exactly 1 changed line, got %d", diffLines);

    // Load and save again gives identical file
    Patch editedAgain;
    CHECK(editedAgain.fromText(editedText, &err), "reparse edited");
    CHECK(canonicalPatchText(editedAgain) == editedText, "edited fixed point");

    // 4. Matrix routes by name (add, set depth, remove, refusals)
    Patch mPatch;
    CHECK(applyEdits(reloadedBase, mPatch, {}, {
        { EditOp::Kind::ModAdd, "", "macro1:fx.dist.drive:0.55" },
        { EditOp::Kind::ModAdd, "", "lfo2 -> osc1.warp1amt : 0.35 bi aux=macro2" },
        { EditOp::Kind::ModSet, "", "lfo1:osc1.cutoff:0.65" },
        { EditOp::Kind::ModRemove, "", "lfo1:osc1.pos" }
    }, err), "matrix edits: %s", err.c_str());
    CHECK(mPatch.routes[0] == reloadedBase.routes[0] && std::abs(mPatch.values[(size_t) P::amt(0)] - 0.65f) < 1e-5f, "slot 0 depth updated");
    CHECK(! mPatch.routes[1].active() && mPatch.values[(size_t) P::amt(1)] == 0.f, "slot 1 removed");
    CHECK(mPatch.routes[2].source == SrcMacro1 && mPatch.routes[2].dest == P::fx(P::FxDist, P::DistDrive) && std::abs(mPatch.values[(size_t) P::amt(2)] - 0.55f) < 1e-5f, "slot 2 added");
    CHECK(mPatch.routes[3].source == SrcLfo2 && mPatch.routes[3].dest == P::osc(0, P::OscWarp1Amt) && mPatch.routes[3].bipolar && mPatch.routes[3].aux == SrcMacro2, "slot 3 added");

    // Matrix refusals
    Patch unused;
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModAdd, "", "lfo1:osc1.table:0.5" } }, err), "non-modulatable refused");
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModAdd, "", "lfo9:osc1.cutoff:0.5" } }, err), "unknown src refused");
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModAdd, "", "lfo1:osc1.cutoff:1.5" } }, err), "out of range depth refused");
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModAdd, "", "lfo1:osc1.cutoff:0.5Hz" } }, err), "wrong unit depth refused");
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModAdd, "", "lfo1:osc1.cutoff:0.2" } }, err), "duplicate route refused");
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModSet, "", "lfo3:osc1.cutoff:0.2" } }, err), "missing route on set refused");
    CHECK(! applyEdits(reloadedBase, unused, {}, { { EditOp::Kind::ModRemove, "", "lfo3:osc1.cutoff" } }, err), "missing route on remove refused");

    // Ambiguous route disambiguation via aux=
    Patch ambig;
    CHECK(applyEdits(reloadedBase, ambig, {}, { { EditOp::Kind::ModAdd, "", "lfo1:osc1.cutoff:0.25:aux=modwheel" } }, err), "distinct aux allowed: %s", err.c_str());
    CHECK(! applyEdits(ambig, unused, {}, { { EditOp::Kind::ModSet, "", "lfo1:osc1.cutoff:0.8" } }, err), "ambiguous set refused");
    CHECK(applyEdits(ambig, unused, {}, { { EditOp::Kind::ModSet, "", "lfo1:osc1.cutoff:0.8:aux=modwheel" } }, err), "disambiguated set succeeds: %s", err.c_str());

    // 5. JSON phrase parsing & deterministic rendering
    const std::string phraseSec = R"({
        "bpm": 145,
        "tail": 0.4,
        "vel": 0.9,
        "wheel": 0.2,
        "macros": { "1": 0.3, "macro2": 0.6 },
        "notes": [
            { "note": 29, "start": 0.0, "length": 0.25, "vel": 1.0 },
            { "note": 29, "start": 0.3, "length": 0.2 }
        ],
        "moves": [
            { "at": 0.0, "id": "macro1", "value": 0.1 },
            { "at": 0.15, "id": "macro1", "value": 0.9 },
            { "at": 0.2, "id": "wheel", "value": 0.85 },
            { "at": 0.35, "id": "bend", "value": -0.5 },
            { "at": 0.4, "id": "osc1.cutoff", "value": "1.5 kHz" }
        ]
    })";
    PhraseData ph;
    CHECK(parsePhraseJson(phraseSec, ph, err), "parse valid phrase: %s", err.c_str());
    CHECK(ph.hasBpm && ph.bpm == 145.0 && ph.notes.size() == 2 && ph.moves.size() == 5 && ph.macros.size() == 2, "phrase fields");

    // Beats mode conversion
    const std::string phraseBeats = R"({
        "bpm": 120,
        "unit": "beats",
        "tail": 0.2,
        "notes": [ { "note": 36, "start": 0.5, "length": 1.0 } ],
        "moves": [ { "at": 1.0, "id": "wheel", "value": 0.5 } ]
    })";
    PhraseData phB;
    CHECK(parsePhraseJson(phraseBeats, phB, err), "parse beats phrase: %s", err.c_str());
    CHECK(phB.notes.size() == 1 && std::abs(phB.notes[0].on - 0.25) < 1e-9 && std::abs(phB.notes[0].off - 0.75) < 1e-9, "beats->seconds note");
    CHECK(phB.moves.size() == 1 && std::abs(phB.moves[0].at - 0.5) < 1e-9, "beats->seconds move");

    // Phrase refusals
    PhraseData badPh;
    CHECK(! parsePhraseJson("{ bad json", badPh, err), "bad json refused");
    CHECK(! parsePhraseJson("{\"bpm\": 120, \"unknown_key\": 1}", badPh, err), "unknown key refused");
    CHECK(! parsePhraseJson("{\"bpm\": 5}", badPh, err), "bpm out of range refused");
    CHECK(! parsePhraseJson("{\"notes\": [{\"note\": 200, \"start\": 0, \"length\": 0.5}]}", badPh, err), "note out of range refused");
    CHECK(! parsePhraseJson("{\"notes\": [{\"note\": 36, \"start\": 0, \"length\": 0}]}", badPh, err), "zero length refused");
    CHECK(! parsePhraseJson("{\"moves\": [{\"at\": 0, \"id\": \"nope\", \"value\": 0.5}]}", badPh, err), "unknown move id refused");
    CHECK(! parsePhraseJson("{\"moves\": [{\"at\": 0, \"id\": \"osc1.cutoff\", \"value\": \"500ms\"}]}", badPh, err), "wrong unit in move refused");
    CHECK(! parsePhraseJson("{\"moves\": [{\"at\": 0, \"id\": \"wheel\", \"value\": 1.5}]}", badPh, err), "wheel out of range refused");
    CHECK(! parsePhraseJson("{\"moves\": [{\"at\": 0, \"id\": \"bend\", \"value\": -1.5}]}", badPh, err), "bend out of range refused");

    // Bit-identical double render of the rhythmic growl phrase
    std::vector<float> l1, r1, l2, r2;
    renderPhrase(mPatch, ph, l1, r1);
    renderPhrase(mPatch, ph, l2, r2);
    CHECK(l1 == l2 && r1 == r2, "double render must be bit-identical");
    float peak = 0.f; bool allFinite = true;
    for (size_t i = 0; i < l1.size(); ++i) {
        if (! std::isfinite(l1[i]) || ! std::isfinite(r1[i])) allFinite = false;
        peak = std::max({ peak, std::abs(l1[i]), std::abs(r1[i]) });
    }
    CHECK(allFinite && peak > 0.01f, "phrase rendered audible finite audio (peak=%f)", peak);

    // Verify moves actually change the audio
    PhraseData phNoMoves = ph;
    phNoMoves.moves.clear();
    std::vector<float> l3, r3;
    renderPhrase(mPatch, phNoMoves, l3, r3);
    double diffEnergy = 0.0;
    for (size_t i = 0; i < l1.size(); ++i) {
        const double dl = (double) l1[i] - (double) l3[i], dr = (double) r1[i] - (double) r3[i];
        diffEnergy += dl * dl + dr * dr;
    }
    CHECK(diffEnergy > 1e-3, "moves measurably change rendered phrase (diffEnergy=%g)", diffEnergy);

    std::printf("test_lab: %d params checked, %d failures\n", kNumParams, fails);
    return fails != 0;
}
