#include "ControlsDetail.h"

namespace ui {

using namespace ichor;
using namespace detail;
using juce::String;
using Rect = juce::Rectangle<float>;

namespace {

constexpr std::array<const char*, P::kNumFx> kShortNames { "HYPER", "DIST", "FLANGER", "PHASER", "CHORUS", "DELAY", "COMP", "REVERB", "EQ", "FILTER", "CRUSH", "TREM", "SHIFT", "UTILITY",
                                                                 "DIST 2", "FILTER 2", "DISPERSE", "MOUTH", "GRINDER" };

constexpr int kCaption = 20, kGroupGap = 14, kRowGap = 6;
constexpr float kMaxDial = 84.f, kMaxCell = 118.f;

enum class Show { Always, DistFilterOn, EqLowGain, EqHighGain, MouthMoves, MouthHits };
struct Ctl {
    enum Kind { Dial, Rate, Pick, Switch } kind; int p; int div = -1, sync = -1; const char* label = ""; Show show = Show::Always; bool multibandOnly = false; const char* tight = nullptr;   // tight: label or prefix when group captions are gone
};
struct GroupSpec { const char* title; std::vector<Ctl> selectors, dials; };

Ctl dial(int p, const char* label = "", Show s = Show::Always, const char* tight = nullptr) { return { Ctl::Dial, p, -1, -1, label, s, false, tight }; }
Ctl band(int p) { return { Ctl::Dial, p, -1, -1, "", Show::Always, true }; }
Ctl rate(int hz, int sync, int div, const char* label = "") { return { Ctl::Rate, hz, div, sync, label, Show::Always, false }; }
Ctl pick(int p, const char* prefix = nullptr) { return { Ctl::Pick, p, -1, -1, "", Show::Always, false, prefix }; }
Ctl pickIf(int p, Show s, const char* prefix = nullptr) { return { Ctl::Pick, p, -1, -1, "", s, false, prefix }; }
Ctl flip(int p, const char* label) { return { Ctl::Switch, p, -1, -1, label, Show::Always, false }; }

// Local parameter numbers; Mix is always the last group.
std::vector<GroupSpec> specFor(int unit) {
    using namespace P;
    const GroupSpec mix { "", {}, { dial(FxMix) } };
    switch (fxKind(unit)) {
        case FxHyper:   return { { "HYPER", {}, { dial(HypRate), dial(HypDetune), dial(HypVoices) } }, { "DIMENSION", {}, { dial(HypDimSize, "SIZE", Show::Always, "DIM SIZE"), dial(HypDimMix, "AMOUNT", Show::Always, "DIM MIX") } }, mix };
        case FxDist:    return { { "DRIVE", { pick(DistMode) }, { dial(DistDrive), dial(DistBias), dial(DistKeep), dial(DistOut) } },
                                 { "FILTER", { pick(DistFilt, "Filter: ") }, { dial(DistFreq, "", Show::DistFilterOn), dial(DistMorph, "", Show::DistFilterOn), dial(DistQ, "", Show::DistFilterOn) } }, mix };
        case FxFlanger: return { { "MOTION", { flip(FlaSync, "SYNC") }, { rate(FlaRate, FlaSync, FlaDiv), dial(FlaDepth), dial(FlaStereo) } }, { "DELAY LINE", {}, { dial(FlaDelay), dial(FlaFeedback) } }, mix };
        case FxPhaser:  return { { "MOTION", { flip(PhaSync, "SYNC") }, { rate(PhaRate, PhaSync, PhaDiv), dial(PhaDepth), dial(PhaStereo) } }, { "SWEEP", {}, { dial(PhaFreq), dial(PhaFeedback), dial(PhaStages) } }, mix };
        case FxChorus:  return { { "MOTION", { flip(ChoSync, "SYNC") }, { rate(ChoRate, ChoSync, ChoDiv), dial(ChoDepth) } }, { "VOICES", {}, { dial(ChoDelay1), dial(ChoDelay2), dial(ChoFeedback), dial(ChoTone) } }, mix };
        case FxDelay:   return { { "TIME", { flip(DelSync, "SYNC") }, { rate(DelTimeL, DelSync, DelDivL, "LEFT"), rate(DelTimeR, DelSync, DelDivR, "RIGHT") } },
                                 { "REPEATS", { pick(DelMode) }, { dial(DelFeedback), dial(DelWidth), dial(DelDuck) } }, { "TONE", {}, { dial(DelLowCut), dial(DelHighCut) } }, mix };
        case FxComp:    return { { "DYNAMICS", {}, { dial(CompThresh), dial(CompRatio), dial(CompAttack), dial(CompRelease), dial(CompGain) } },
                                 { "BANDS", { flip(CompMulti, "MULTI") }, { band(CompLow), band(CompMid), band(CompHigh) } }, mix };
        case FxReverb:  return { { "SPACE", { pick(RevType) }, { dial(RevSize), dial(RevDecay), dial(RevPredelay) } }, { "TONE", {}, { dial(RevLowCut), dial(RevDamp) } },
                                 { "MOTION", {}, { dial(RevWidth), dial(RevModRate), dial(RevModDepth, "DEPTH") } }, mix };
        case FxEq:      return { { "LOW", { pick(EqLowType) }, { dial(EqLowFreq, "", Show::Always, "LOW"), dial(EqLowGain, "", Show::EqLowGain, "LO dB"), dial(EqLowQ, "", Show::Always, "LO Q") } },
                                 { "MID", {}, { dial(EqMidFreq, "", Show::Always, "MID"), dial(EqMidGain, "", Show::Always, "MID dB"), dial(EqMidQ, "", Show::Always, "MID Q") } },
                                 { "HIGH", { pick(EqHighType) }, { dial(EqHighFreq, "", Show::Always, "HIGH"), dial(EqHighGain, "", Show::EqHighGain, "HI dB"), dial(EqHighQ, "", Show::Always, "HI Q") } }, mix };
        case FxFilter:  return { { "FILTER", { pick(FfType) }, { dial(FfCutoff), dial(FfRes), dial(FfDrive), dial(FfVar) } }, mix };
        case FxCrush:   return { { "CRUSH", {}, { dial(CruBits), dial(CruRate), dial(CruJitter) } }, { "TONE", {}, { dial(CruTone) } }, mix };
        case FxTrem:    return { { "MOTION", { flip(TreSync, "SYNC"), pick(TreMode) }, { rate(TreRate, TreSync, TreDiv), dial(TreDepth), dial(TreShape), dial(TreStereo) } }, mix };
        case FxShift:   return { { "SHIFT", { pick(ShiMode) }, { dial(ShiFreq), dial(ShiFeedback), dial(ShiStereo) } }, mix };
        case FxUtil:    return { { "STEREO", {}, { dial(UtiWidth), dial(UtiBassMono), dial(UtiPan) } }, { "OUTPUT", {}, { dial(UtiGain) } }, mix };
        case FxDisp:    return { { "SMEAR", {}, { dial(DisFreq), dial(DisAmount), dial(DisPinch) } }, mix };
        case FxMouth:   return { { "ORDER", { pick(MouClock), pickIf(MouDiv, Show::MouthMoves), pickIf(MouRestart, Show::MouthHits) }, { dial(MouCount), dial(MouPos, "PLACE"), dial(MouGlide) } },
                                 { "THROAT", {}, { dial(MouSize, "SIZE"), dial(MouSharp), dial(MouDrive), dial(MouBody), dial(MouOut) } }, mix };
        case FxGrind:   return { { "STAGES", { pick(GriType1), pick(GriType2), pick(GriType3) }, { dial(GriDrive1), dial(GriDrive2), dial(GriDrive3) } },
                                 { "BETWEEN", { pick(GriFilt, "Filter: ") }, { dial(GriFreq), dial(GriRes), dial(GriSpread), dial(GriUp), dial(GriDown), dial(GriTime), dial(GriTilt) } },
                                 { "", {}, { dial(GriKeep), dial(GriOut) } }, mix };
        default:        return { mix };
    }
}

} // namespace

// Rounds the edges, not position and size, so that neighbours share an edge instead of overlapping by a pixel.
static juce::Rectangle<int> wholePixels(Rect r) { return juce::Rectangle<int>::leftTopRightBottom(juce::roundToInt(r.getX()), juce::roundToInt(r.getY()), juce::roundToInt(r.getRight()), juce::roundToInt(r.getBottom())); }

// ================================================================ FxPanel
struct FxPanel::Impl final : private FrameClock::Listener {
    struct Item { Ctl spec; std::unique_ptr<juce::Component> comp; };
    struct Group { String title; std::vector<Item> selectors, dials; juce::Rectangle<int> area; int captionWidth = 0; };

    Impl(FxPanel& o) : owner(o), ctx(o.ctx), unit(o.unit) {
        for (auto& gs : specFor(unit)) {
            Group g; g.title = gs.title;
            for (const auto& c : gs.selectors) g.selectors.push_back(make(c));
            for (const auto& c : gs.dials) g.dials.push_back(make(c));
            groups.push_back(std::move(g));
        }
        if (owner.header) { power = std::make_unique<Toggle>(ctx, P::fx(unit, P::FxOn), ctx.theme.fx); owner.addAndMakeVisible(*power); }
        ctx.clock.add(this);
    }
    ~Impl() override { ctx.clock.remove(this); }

    Item make(const Ctl& c) {
        const auto tint = ctx.theme.fx;
        auto id = [this](int p) { return P::fx(unit, p); };
        std::unique_ptr<juce::Component> w;
        switch (c.kind) {
            case Ctl::Dial:   w = std::make_unique<Knob>(ctx, id(c.p), tint, c.label); break;
            case Ctl::Rate:   w = std::make_unique<RateKnob>(ctx, id(c.p), id(c.div), id(c.sync), tint, c.label); break;
            case Ctl::Pick:   w = std::make_unique<Choice>(ctx, id(c.p), tint); break;
            case Ctl::Switch: w = std::make_unique<Toggle>(ctx, id(c.p), tint, c.label); break;
        }
        owner.addAndMakeVisible(*w);
        return { c, std::move(w) };
    }

    float value(int p) const { return ctx.proc.param(P::fx(unit, p)).plain(); }
    bool visible(const Item& i) const {
        switch (i.spec.show) {
            case Show::Always: return true;
            case Show::DistFilterOn: return value(P::DistFilt) > 0.5f;
            case Show::EqLowGain: return value(P::EqLowType) < 1.5f;        // a high pass has no gain
            case Show::EqHighGain: return value(P::EqHighType) < 1.5f;
            case Show::MouthMoves: return value(P::MouClock) > 0.5f;            // by hand there is nothing to time
            case Show::MouthHits: return value(P::MouClock) > 0.5f && value(P::MouClock) < 1.5f;
        }
        return true;
    }
    // Everything that changes which controls are shown or dimmed.
    int stateBits() const {
        int b = value(P::FxOn) >= 0.5f ? 1 : 0;
        if (P::fxKind(unit) == P::FxDist && value(P::DistFilt) > 0.5f) b |= 2;
        if (P::fxKind(unit) == P::FxComp && value(P::CompMulti) >= 0.5f) b |= 2;
        if (unit == P::FxMouth) { if (value(P::MouClock) > 0.5f) b |= 2; if (value(P::MouClock) > 0.5f && value(P::MouClock) < 1.5f) b |= 4; }
        if (unit == P::FxEq) { if (value(P::EqLowType) < 1.5f) b |= 2; if (value(P::EqHighType) < 1.5f) b |= 4; }
        return b;
    }
    void frame() override { if (stateBits() != bits) { layout(); owner.repaint(); } }

    void layout();
    void layoutGroups(juce::Rectangle<int>, const std::vector<int>& breaks);
    void layoutCompact(juce::Rectangle<int> body, juce::Rectangle<int> headerSpace);
    float dialFor(float cellW, float cellH) const { return juce::jmin(cellW - 4, (cellH - 13.f) / 0.92f, maxDial); }
    float compactDial(juce::Rectangle<int> body, int numDials, int& rows) const;
    int selectorWidth(const Item& i) const {
        if (i.spec.kind != Ctl::Pick) return 46;
        const auto f = ctx.theme.font(10.f, Weight::Medium);
        float w = 0;
        for (const auto& n : *paramDef(P::fx(unit, i.spec.p)).choices) w = juce::jmax(w, textWidth(f, String(n)));
        return juce::jlimit(48, 110, (int) w + 30) + (static_cast<Choice*>(i.comp.get())->prefix.isEmpty() ? 0 : 30);
    }
    static float units(const Group& g) {
        float s = 0; for (const auto& i : g.selectors) s += i.spec.kind == Ctl::Pick ? 1.6f : 0.9f;
        return juce::jmax((float) g.dials.size(), s, 1.f);
    }

    FxPanel& owner; Ctx& ctx; const int unit;
    std::unique_ptr<Toggle> power;
    std::vector<Group> groups;
    int bits = -1; bool grouped = true;
    float maxDial = kMaxDial;
    juce::Rectangle<int> title;
};

float FxPanel::Impl::compactDial(juce::Rectangle<int> body, int n, int& rows) const {
    float best = -1;
    for (int r = 1; r <= juce::jmin(4, juce::jmax(1, n)); ++r) {
        const float cw = (float) body.getWidth() / (float) ((n + r - 1) / r);
        const float d = juce::jmin(cw - 2, ((float) body.getHeight() / (float) r - 13) / 0.92f, maxDial) - juce::jmax(0.f, 30.f - cw);     // labels crowd below 30 px
        if (d > best) { best = d; rows = r; }
    }
    return best;
}

void FxPanel::Impl::layout() {
    bits = stateBits();
    const bool on = (bits & 1) != 0;

    auto r = owner.getLocalBounds();
    if (r.isEmpty()) return;
    juce::Rectangle<int> head;
    if (owner.header) {
        const bool roomy = r.getHeight() >= 130;
        r.reduce(roomy ? 8 : 5, roomy ? 6 : 3);
        head = r.removeFromTop(roomy ? 24 : 19);
        power->setBounds(head.removeFromLeft(head.getHeight()));
        head.removeFromLeft(5);
        if (roomy) r.removeFromTop(4);
    }
    // Try every way of splitting the groups over up to three rows and keep the one with the largest dials.
    const int n = (int) groups.size();
    float best = 0; std::vector<int> bestBreaks;
    for (int mask = 0; mask < (1 << (n - 1)); ++mask) {
        std::vector<int> ends;
        for (int i = 0; i < n - 1; ++i) if ((mask >> i) & 1) ends.push_back(i + 1);
        ends.push_back(n);
        if (ends.size() > 3) continue;
        const float rowH = ((float) r.getHeight() - (float) (ends.size() - 1) * kRowGap) / (float) ends.size();
        float d = maxDial; int first = 0;
        for (const int end : ends) {
            float u = 0; for (int i = first; i < end; ++i) u += units(groups[(size_t) i]);
            d = juce::jmin(d, dialFor(((float) r.getWidth() - (float) (end - first - 1) * kGroupGap) / u, rowH - kCaption));
            first = end;
        }
        d -= (float) ends.size() * 1.5f;              // prefer fewer rows when it hardly matters
        if (d > best) { best = d; bestBreaks = ends; }
    }
    int dials = 0; for (auto& g : groups) for (auto& i : g.dials) dials += visible(i);
    int rows = 1;
    const float plain = compactDial(r.withTrimmedTop(owner.header ? 0 : 20), dials, rows);
    grouped = best >= 26 && best >= plain * 0.8f;          // captions are worth slightly smaller dials, not tiny ones
    for (auto& g : groups) for (auto& i : g.dials) if (i.spec.tight != nullptr) static_cast<Knob*>(i.comp.get())->setLabel(grouped ? i.spec.label : i.spec.tight);
    for (auto& g : groups) for (auto& i : g.selectors) if (i.spec.tight != nullptr) static_cast<Choice*>(i.comp.get())->prefix = grouped ? "" : i.spec.tight;
    // A dial that has no effect in the current mode is dimmed where it has a fixed place under a caption, and gives up its place in the plain grid.
    for (auto& g : groups)
        for (auto* list : { &g.selectors, &g.dials })
            for (auto& i : *list) {
                const bool dim = ! on || ! visible(i) || (i.spec.multibandOnly && (bits & 2) == 0);
                if (auto* p = dynamic_cast<ParamWidget*>(i.comp.get())) p->setDimmed(dim);
                else if (auto* k = dynamic_cast<RateKnob*>(i.comp.get())) k->setDimmed(dim);
                i.comp->setVisible(grouped || visible(i));
            }
    if (grouped) { title = head; layoutGroups(r, bestBreaks); }
    else layoutCompact(r, head);
}

void FxPanel::Impl::layoutGroups(juce::Rectangle<int> r, const std::vector<int>& ends) {
    const float rowH = ((float) r.getHeight() - (float) (ends.size() - 1) * kRowGap) / (float) ends.size();
    // one dial size and one cell width for the whole panel
    float cell = kMaxCell; int first = 0;
    for (const int end : ends) {
        float u = 0; for (int i = first; i < end; ++i) u += units(groups[(size_t) i]);
        cell = juce::jmin(cell, ((float) r.getWidth() - (float) (end - first - 1) * kGroupGap) / u);
        first = end;
    }
    float widest = 0; first = 0;
    for (const int end : ends) {
        float w = (float) (end - first - 1) * kGroupGap;
        for (int i = first; i < end; ++i) w += units(groups[(size_t) i]) * cell;
        widest = juce::jmax(widest, w);
        first = end;
    }
    const float d = dialFor(cell, rowH - kCaption);
    const float used = juce::jmin(rowH, kCaption + 2 + d * 0.92f + 14);
    const float total = used * (float) ends.size() + (float) (ends.size() - 1) * kRowGap;
    float y = (float) r.getY() + juce::jmax(0.f, ((float) r.getHeight() - total) * 0.5f);
    first = 0;
    const auto cap = ctx.theme.font(10.f, Weight::Medium);
    for (size_t row = 0; row < ends.size(); ++row) {
        float x = (float) r.getX() + ((float) r.getWidth() - widest) * 0.5f;            // rows share their columns
        for (int gi = first; gi < ends[row]; ++gi) {
            auto& g = groups[(size_t) gi];
            const float gw = units(g) * cell;
            g.area = wholePixels({ x, y, gw, used });
            auto line = g.area.withHeight(kCaption).reduced(2, 1);
            // caption on the left, selectors after it; the caption gives way when it's tight
            int want = 0; for (auto& s : g.selectors) want += selectorWidth(s) + 4;
            const int capW = g.title.isEmpty() ? 0 : (int) std::ceil(textWidth(cap, g.title)) + 8;
            g.captionWidth = g.selectors.empty() ? line.getWidth() : (line.getWidth() - capW >= juce::jmin(want, line.getWidth() * 2 / 3) ? capW : 0);
            auto sel = line.withTrimmedLeft(g.selectors.empty() ? 0 : g.captionWidth);
            const float squeeze = juce::jmin(1.f, (float) sel.getWidth() / (float) juce::jmax(1, want));
            for (auto& s : g.selectors) { s.comp->setBounds(sel.removeFromLeft((int) ((float) selectorWidth(s) * squeeze))); sel.removeFromLeft(4); }
            const float dw = gw / (float) juce::jmax<size_t>(1, g.dials.size());
            const float cw = juce::jmin(dw, juce::jmax(d + 16, 60.f));
            for (size_t k = 0; k < g.dials.size(); ++k)
                g.dials[k].comp->setBounds(wholePixels({ x + dw * ((float) k + 0.5f) - cw * 0.5f, y + kCaption + 2, cw, used - kCaption - 2 }));
            x += gw + kGroupGap;
        }
        first = ends[row];
        y += used + kRowGap;
    }
}

void FxPanel::Impl::layoutCompact(juce::Rectangle<int> body, juce::Rectangle<int> head) {
    std::vector<Item*> selectors, dials;
    for (auto& g : groups) {
        g.area = {}; g.captionWidth = 0;
        for (auto& s : g.selectors) selectors.push_back(&s);
        for (auto& k : g.dials) if (visible(k)) dials.push_back(&k);
    }
    // selectors go into the header line, or a line of their own without one
    title = head;
    if (! selectors.empty()) {
        int want = 0; for (auto* s : selectors) want += selectorWidth(*s) + 4;
        auto line = head;
        if (head.isEmpty()) { line = body.removeFromTop(18); body.removeFromTop(2); }
        else {
            const int shortest = (int) std::ceil(textWidth(ctx.theme.font(head.getHeight() >= 23 ? 13.f : 11.f, Weight::Medium), kShortNames[(size_t) unit])) + 9;
            title = line.removeFromLeft(juce::jmax(shortest, line.getWidth() - want)).withTrimmedRight(8);
        }
        const float squeeze = juce::jmin(1.f, (float) line.getWidth() / (float) want);
        for (auto* s : selectors) s->comp->setBounds(line.removeFromLeft((int) ((float) (selectorWidth(*s) + 4) * squeeze)).withTrimmedRight(4).reduced(0, 1));
    }

    // one regular grid; Mix always ends up bottom right
    const int n = juce::jmax(1, (int) dials.size());
    int rows = 1; compactDial(body, n, rows);
    const int cols = (n + rows - 1) / rows;
    const float cw = juce::jmin(kMaxCell, (float) body.getWidth() / (float) cols), full = (float) body.getHeight() / (float) rows;
    const float want = maxDial < kMaxDial ? maxDial * 0.92f + 14 : full;
    const float pitch = juce::jmin(full, want + 8), ch = juce::jmin(pitch, want);
    const float x0 = (float) body.getX() + ((float) body.getWidth() - cw * (float) cols) * 0.5f;
    const float y0 = (float) body.getY() + (full - pitch) * (float) rows * 0.5f;
    for (int i = 0; i < (int) dials.size(); ++i) {
        const int cell = i == n - 1 ? cols * rows - 1 : i;
        dials[(size_t) i]->comp->setBounds(wholePixels({ x0 + cw * (float) (cell % cols), y0 + pitch * (float) (cell / cols), cw, ch }));
    }
}

FxPanel::FxPanel(Ctx& c, int u, bool withHeader) : ctx(c), unit(u), header(withHeader), impl(std::make_unique<Impl>(*this)) {}
FxPanel::~FxPanel() = default;
void FxPanel::resized() { impl->layout(); }
void FxPanel::setMaxDial(float pixels) {
    pixels = juce::jlimit(26.f, kMaxDial, pixels);
    if (juce::approximatelyEqual(pixels, impl->maxDial)) return;
    impl->maxDial = pixels;
    impl->layout();
    repaint();
}
void FxPanel::paint(juce::Graphics& g) {
    const auto& t = ctx.theme;
    const bool on = (impl->bits & 1) != 0;
    if (header) {
        t.paintPanel(g, getLocalBounds().toFloat(), t.fx);
        g.setColour(on ? t.text : t.textDim);
        const auto f = t.font(impl->title.getHeight() >= 23 ? 13.f : 11.f, Weight::Medium);
        const String full(fxName(unit));
        drawFit(g, textWidth(f, full) <= (float) impl->title.getWidth() ? full : String(kShortNames[(size_t) unit]), impl->title.toFloat(), f, juce::Justification::centredLeft);
    }
    if (! impl->grouped) return;
    const auto f = t.font(10.f, Weight::Medium);
    for (size_t i = 0; i < impl->groups.size(); ++i) {
        const auto& gr = impl->groups[i];
        const auto a = gr.area.toFloat();
        if (gr.captionWidth > 0) {
            g.setColour(t.textDim.withMultipliedAlpha(on ? 0.9f : 0.55f));
            drawFit(g, gr.title, a.withHeight((float) kCaption).withWidth((float) gr.captionWidth).translated(4, 0), f, juce::Justification::centredLeft);
        }
        if (i > 0 && std::abs(impl->groups[i - 1].area.getY() - gr.area.getY()) < 2) {
            g.setColour(t.line.withMultipliedAlpha(0.6f));
            g.fillRect(Rect(a.getX() - kGroupGap * 0.5f, a.getY() + 4, 1, a.getHeight() - 8));
        }
    }
}

// ================================================================ FxOrderList
struct FxOrderList::Impl {
    int hover = -1;            // position in the list
    bool hoverPower = false;
    int dragged = -1;          // unit being moved
    bool moving = false;
    juce::Point<int> mouse, grab;
    int onMask = -1;
};

namespace {
struct Grid {
    int cols = 1, rows = 1; float w = 1, h = 1; bool vertical = true;
    Rect cell(int i) const {
        const int c = vertical ? i / rows : i % cols, r = vertical ? i % rows : i / cols;
        return { (float) c * w, (float) r * h, w, h };
    }
    int hit(juce::Point<int> p) const { for (int i = 0; i < P::kNumFx; ++i) if (cell(i).contains(p.toFloat())) return i; return -1; }
    // Where a dragged item would go: an index 0..n between two cells, and the marker line for it.
    int gap(juce::Point<int> p, Rect& marker) const {
        const int lines = vertical ? cols : rows, per = vertical ? rows : cols;
        const float along = vertical ? (float) p.y / h : (float) p.x / w, across = vertical ? (float) p.x / w : (float) p.y / h;
        const int line = juce::jlimit(0, lines - 1, (int) std::floor(across));
        const int count = juce::jmin(per, P::kNumFx - line * per);
        const int at = juce::jlimit(0, count, juce::roundToInt(along));
        const Rect base = cell(line * per);
        marker = vertical ? Rect(base.getX() + 2, juce::jlimit(1.5f, h * (float) per - 1.5f, h * (float) at) - 1.5f, w - 4, 3)
                          : Rect(juce::jlimit(1.5f, w * (float) per - 1.5f, w * (float) at) - 1.5f, base.getY() + 2, 3, h - 4);
        return line * per + at;
    }
};
Grid gridFor(juce::Rectangle<int> b, bool vertical) {
    Grid g; g.vertical = vertical;
    const int n = P::kNumFx;
    const bool split = vertical ? b.getHeight() < n * 17 && b.getWidth() >= 120 : b.getWidth() < n * 47 && b.getHeight() >= 34;
    (vertical ? g.cols : g.rows) = split ? 2 : 1;
    (vertical ? g.rows : g.cols) = split ? (n + 1) / 2 : n;
    g.w = (float) b.getWidth() / (float) g.cols;
    g.h = (float) b.getHeight() / (float) g.rows;
    if (vertical) g.h = juce::jmin(g.h, 40.f);
    return g;
}
bool stacked(Rect cell) { return cell.getHeight() >= 36 && cell.getWidth() < 92; }
Rect powerArea(Rect cell) {
    if (stacked(cell)) return cell.withTrimmedTop(cell.getHeight() * 0.48f);
    return cell.withWidth(juce::jmin(24.f, cell.getWidth() * 0.4f, cell.getHeight() + 4));
}
int onBits(Ctx& ctx) { int m = 0; for (int u = 0; u < P::kNumFx; ++u) if (ctx.proc.param(P::fx(u, P::FxOn)).getValue() >= 0.5f) m |= 1 << u; return m; }
void toggleUnit(Ctx& ctx, int u) { const int p = P::fx(u, P::FxOn); ctx.proc.setParamPlain(p, ctx.proc.param(p).getValue() >= 0.5f ? 0.f : 1.f); }

Rect nameArea(Rect cell) { return cell.withTrimmedLeft(powerArea(cell).getWidth() + 1).withTrimmedRight(cell.getWidth() >= 96 ? 16.f : 4.f); }
juce::Font nameFont(const Theme& t, Rect cell) { return t.font(juce::jlimit(10.f, 12.f, cell.getHeight() * 0.5f), Weight::Medium); }
bool fullNamesFit(const Theme& t, Rect cell) {          // all or nothing, so one list never mixes long and short names
    for (int u = 0; u < P::kNumFx; ++u) if (textWidth(nameFont(t, cell), fxName(u)) * 0.88f > nameArea(cell).getWidth()) return false;
    return ! stacked(cell);
}

void paintUnit(juce::Graphics& g, const Theme& t, Rect cell, int unit, bool fullName, bool on, bool selected, bool hover, bool hoverPower) {
    t.paintFxItem(g, cell.reduced(1.5f), on, selected, hover);
    const Rect p = powerArea(cell);
    const float s = juce::jmin(12.f, p.getHeight() * 0.62f, p.getWidth() * 0.8f);
    paintIcon(g, Icon::Power, p.withSizeKeepingCentre(s, s), on ? t.fx.brighter(hoverPower ? 0.3f : 0.f) : (hoverPower ? t.text : t.textDim.withMultipliedAlpha(0.8f)));
    g.setColour(on || selected ? t.text : t.textDim);
    if (stacked(cell)) drawFit(g, kShortNames[(size_t) unit], cell.withHeight(cell.getHeight() * 0.56f).reduced(4, 0), t.font(10.5f, Weight::Medium), juce::Justification::centred);
    else {
        if (cell.getWidth() >= 96) paintIcon(g, Icon::Grip, cell.withTrimmedRight(5).removeFromRight(11).withSizeKeepingCentre(9, 11), t.textDim.withMultipliedAlpha(hover ? 1.f : 0.45f));
        g.setColour(on || selected ? t.text : t.textDim);
        drawFit(g, fullName ? fxName(unit) : kShortNames[(size_t) unit], nameArea(cell), nameFont(t, cell), juce::Justification::centredLeft);
    }
}
} // namespace

FxOrderList::FxOrderList(Ctx& c, bool v) : ctx(c), vertical(v), impl(std::make_unique<Impl>()) {
    ctx.selection.addChangeListener(this);
    ctx.proc.structureChanged.addChangeListener(this);
    ctx.clock.add(this);
}
FxOrderList::~FxOrderList() {
    ctx.clock.remove(this);
    ctx.proc.structureChanged.removeChangeListener(this);
    ctx.selection.removeChangeListener(this);
}
void FxOrderList::changeListenerCallback(juce::ChangeBroadcaster*) { repaint(); }
void FxOrderList::frame() { if (const int m = onBits(ctx); m != impl->onMask) { impl->onMask = m; repaint(); } }
void FxOrderList::resized() { repaint(); }
Rect FxOrderList::placeOf(int position) const { return gridFor(getLocalBounds(), vertical).cell(position); }

void FxOrderList::paint(juce::Graphics& g) {
    const auto grid = gridFor(getLocalBounds(), vertical);
    const auto& order = ctx.proc.fxOrder();
    const int on = onBits(ctx);
    const bool full = fullNamesFit(ctx.theme, grid.cell(0));
    for (int i = 0; i < P::kNumFx; ++i) {
        const int u = order[(size_t) i];
        const bool ghost = impl->moving && u == impl->dragged;
        if (ghost) g.beginTransparencyLayer(0.3f);
        paintUnit(g, ctx.theme, grid.cell(i), u, full, (on >> u) & 1, ctx.selection.fxUnit() == u, impl->hover == i && ! impl->moving, impl->hover == i && impl->hoverPower && ! impl->moving);
        if (ghost) g.endTransparencyLayer();
    }
    if (! impl->moving) return;
    const Rect ghost = Rect(grid.w, grid.h).withPosition((impl->mouse - impl->grab).toFloat()).constrainedWithin(getLocalBounds().toFloat());
    g.beginTransparencyLayer(0.6f);
    paintUnit(g, ctx.theme, ghost, impl->dragged, full, (on >> impl->dragged) & 1, true, true, false);
    g.endTransparencyLayer();
    // where it will land, always on top
    Rect marker;
    grid.gap(impl->mouse, marker);
    const auto a = marker.getCentre().translated(vertical ? -marker.getWidth() * 0.5f : 0, vertical ? 0 : -marker.getHeight() * 0.5f);
    const auto b = marker.getCentre() + (marker.getCentre() - a);
    g.setColour(ctx.theme.bg); g.fillRoundedRectangle(marker.expanded(1.5f), 3);
    g.setColour(ctx.theme.accent.brighter(0.25f)); g.fillRoundedRectangle(marker, 1.5f);
    for (const auto& end : { a, b }) g.fillEllipse(Rect(7, 7).withCentre(end).constrainedWithin(getLocalBounds().toFloat()));
}

void FxOrderList::mouseDown(const juce::MouseEvent& e) {
    const auto grid = gridFor(getLocalBounds(), vertical);
    const int i = grid.hit(e.getPosition());
    impl->dragged = -1; impl->moving = false;
    if (i < 0) return;
    const int u = ctx.proc.fxOrder()[(size_t) i];
    if (e.mods.isPopupMenu()) {
        const juce::Component::SafePointer<FxOrderList> safe(this);
        auto run = [safe, u](std::function<void(IchorProcessor&, int)> f) { return [safe, u, f] { if (safe) f(safe->ctx.proc, u); }; };
        const bool on = (onBits(ctx) >> u) & 1;
        juce::PopupMenu m;
        m.addSectionHeader(fxName(u));
        m.addItem("On", true, on, [safe, u] { if (safe) toggleUnit(safe->ctx, u); });
        m.addSeparator();
        m.addItem("Move to start", i > 0, false, run([](IchorProcessor& p, int x) { p.moveFx(x, 0); }));
        m.addItem("Move to end", i < P::kNumFx - 1, false, run([](IchorProcessor& p, int x) { p.moveFx(x, P::kNumFx - 1); }));
        m.addSeparator();
        m.addItem("Reset settings", run([](IchorProcessor& p, int x) { for (int k = 1; k < P::kFxCounts[x] + (P::fxKind(x) == P::FxDist); ++k) p.setParamPlain(P::fx(x, k), paramDef(P::fx(x, k)).def); }));
        showMenuAt(m, *this, grid.cell(i).toNearestInt());
        return;
    }
    if (powerArea(grid.cell(i)).contains(e.position)) { toggleUnit(ctx, u); return; }
    ctx.selection.setFxUnit(u);
    impl->dragged = u;
    impl->grab = e.getPosition() - grid.cell(i).getPosition().toInt();
}
void FxOrderList::mouseDrag(const juce::MouseEvent& e) {
    if (impl->dragged < 0 || (! impl->moving && e.getDistanceFromDragStart() < 5)) return;
    impl->moving = true;
    impl->mouse = e.getPosition();
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    repaint();
}
void FxOrderList::mouseUp(const juce::MouseEvent& e) {
    if (impl->moving) {
        const auto& order = ctx.proc.fxOrder();
        const int from = (int) (std::find(order.begin(), order.end(), impl->dragged) - order.begin());
        Rect marker;
        const int gap = gridFor(getLocalBounds(), vertical).gap(e.getPosition(), marker);
        const int to = gap > from ? gap - 1 : gap;
        if (to != from) ctx.proc.moveFx(impl->dragged, to);
    }
    impl->moving = false; impl->dragged = -1;
    setMouseCursor(juce::MouseCursor::NormalCursor);
    repaint();
}
void FxOrderList::mouseMove(const juce::MouseEvent& e) {
    const auto grid = gridFor(getLocalBounds(), vertical);
    const int i = grid.hit(e.getPosition());
    const bool p = i >= 0 && powerArea(grid.cell(i)).contains(e.position);
    if (i != impl->hover || p != impl->hoverPower) { impl->hover = i; impl->hoverPower = p; repaint(); }
}
void FxOrderList::mouseExit(const juce::MouseEvent&) { impl->hover = -1; impl->hoverPower = false; repaint(); }

} // namespace ui
