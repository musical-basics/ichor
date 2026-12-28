#include "ControlsDetail.h"

namespace ui {

using namespace ichor;
using namespace detail;
using juce::String;

namespace {

constexpr int kRowHeight = 26, kHeaderHeight = 20, kScrollBar = 8;

struct Columns { juce::Rectangle<int> num, source, amount, value, dest, aux, bipolar, remove; };

Columns columnsFor(juce::Rectangle<int> r) {
    const int w = r.getWidth(), gap = w < 620 ? 4 : 8;
    auto share = [w](float part, int lo, int hi) { return juce::jlimit(lo, hi, (int) ((float) w * part)); };
    Columns c;
    c.num = r.removeFromLeft(w < 620 ? 19 : 22);
    c.source = r.removeFromLeft(share(0.15f, 78, 140)); r.removeFromLeft(gap);
    c.remove = r.removeFromRight(20); r.removeFromRight(gap / 2);
    c.bipolar = r.removeFromRight(28); r.removeFromRight(gap);
    c.aux = r.removeFromRight(share(0.12f, 60, 116)); r.removeFromRight(gap);
    c.dest = r.removeFromRight(share(0.27f, 132, 270)); r.removeFromRight(gap);
    c.value = r.removeFromRight(46); r.removeFromRight(gap / 2);
    c.amount = r;
    return c;
}

} // namespace

struct MatrixView::Row final : public juce::Component, public juce::DragAndDropTarget, private FrameClock::Listener {
    // Same look as a ModChip: name plus live level.
    struct SourceCell final : public juce::Component, public juce::SettableTooltipClient {
        explicit SourceCell(Row& r) : row(r) {}
        void paint(juce::Graphics& g) override {
            const auto& t = row.ctx.theme;
            const auto r = getLocalBounds().toFloat();
            if (row.route.source == SrcNone) {
                g.beginTransparencyLayer(isMouseOver() ? 0.9f : 0.45f);
                t.paintChoice(g, r, "Source", isMouseOver(), t.accent);
                g.endTransparencyLayer();
            }
            else t.paintChip(g, r, getWidth() >= 110 ? sourceName(row.ctx, row.route.source) : String(modSourceInfo(row.route.source).shortName),
                             row.ctx.selection.source() == row.route.source, isMouseOver(), row.level, row.uses, t.sourceColour(row.route.source));
        }
        void mouseDrag(const juce::MouseEvent& e) override { dragSource(row.ctx, *this, row.route.source, e); }
        void mouseUp(const juce::MouseEvent& e) override {
            if (e.mouseWasDraggedSinceMouseDown() || ! getLocalBounds().contains(e.getPosition())) return;
            juce::PopupMenu m;
            addSourceItems(m, row.ctx, *this, row.route.source, [this](int s) { row.edit([s](ModRoute& r) { r.source = s; }); }, true);
            showMenu(m, *this, row.route.source + 1);
        }
        void mouseEnter(const juce::MouseEvent&) override { repaint(); }
        void mouseExit(const juce::MouseEvent&) override { repaint(); }
        Row& row;
    };

    Row(Ctx& c, int s) : ctx(c), slot(s), source(*this), amount(c, P::amt(s), c.theme.accent, false),
                         dest(c, PushButton::Kind::Choice, c.theme.accent), aux(c, PushButton::Kind::Choice, c.theme.accent),
                         bipolar(c, PushButton::Kind::Button, c.theme.accent), remove(c, PushButton::Kind::IconOnly, c.theme.warn) {
        for (juce::Component* x : { (juce::Component*) &source, (juce::Component*) &amount, (juce::Component*) &dest, (juce::Component*) &aux, (juce::Component*) &bipolar, (juce::Component*) &remove })
            addAndMakeVisible(x);
        dest.onClick = [this] {
            juce::PopupMenu m;
            addDestinationItems(m, ctx, dest, route.dest, [this](int d) { edit([d](ModRoute& r) { r.dest = d; }); });
            showMenu(m, dest);
        };
        aux.onClick = [this] {
            juce::PopupMenu m;
            m.addSectionHeader("Scale the amount by");
            addSourceItems(m, ctx, aux, route.aux, [this](int a) { edit([a](ModRoute& r) { r.aux = a; }); }, true);
            showMenu(m, aux);
        };
        bipolar.onClick = [this] { edit([](ModRoute& r) { r.bipolar = ! r.bipolar; }); };
        bipolar.setTooltip("Bipolar: move both ways around the setting");
        remove.setIcon(Icon::Close);
        remove.setTooltip("Remove this route");
        remove.onClick = [this] { ctx.proc.clearRoute(slot); refresh(); };
        refresh();
        ctx.clock.add(this);
    }
    ~Row() override { ctx.clock.remove(this); }

    void edit(const std::function<void(ModRoute&)>& change) {
        auto r = ctx.proc.route(slot);
        const bool was = r.active();
        change(r);
        if (! was && r.active()) {          // a route that has just become complete should be audible
            if (std::abs(ctx.proc.param(P::amt(slot)).plain()) < 0.005f) ctx.proc.setParamPlain(P::amt(slot), 0.25f);
            r.bipolar = defaultsToBipolar(r.source, r.dest);
        }
        ctx.proc.setRoute(slot, r);
        refresh();
    }

    void refresh() {
        route = ctx.proc.route(slot);
        const auto colour = route.source != SrcNone ? ctx.theme.sourceColour(route.source) : ctx.theme.accent;
        amount.setTint(colour);
        amount.setDimmed(! route.active());
        dest.setTint(colour);
        dest.set(route.dest >= 0 ? paramTitle(route.dest) : String("Destination"), false, route.dest < 0);
        dest.setTooltip(route.dest >= 0 ? paramTitle(route.dest) : String());
        aux.set(route.aux != SrcNone ? String(modSourceInfo(route.aux).shortName) : String::fromUTF8("\xe2\x80\x93"), false, route.aux == SrcNone);
        aux.setTooltip(route.aux != SrcNone ? "Amount scaled by " + sourceName(ctx, route.aux) : String("Scale the amount by a second source"));
        bipolar.setTint(colour);
        bipolar.set("BI", route.bipolar, ! route.active());
        remove.setVisible(route.source != SrcNone || route.dest >= 0);
        uses = route.source != SrcNone ? (int) ctx.proc.routesFrom(route.source).size() : 0;
        source.setTooltip(route.source != SrcNone ? sourceName(ctx, route.source) : String());
        repaint();
        source.repaint();
    }

    void frame() override {
        if (route.source != SrcNone) {
            const float raw = ctx.proc.synth().ui.source[(size_t) route.source].load(std::memory_order_relaxed);
            const float v = std::round(juce::jlimit(0.f, 1.f, modSourceInfo(route.source).bipolar ? 0.5f + 0.5f * raw : raw) * 80.f) / 80.f;
            if (std::abs(v - level) > 1e-4f) { level = v; source.repaint(); }
        }
        const float a = ctx.proc.param(P::amt(slot)).getValue();
        if (std::abs(a - shownAmount) > 1e-5f) { shownAmount = a; repaint(columnsFor(getLocalBounds()).value); }
    }

    void resized() override {
        const auto c = columnsFor(getLocalBounds());
        auto put = [](juce::Component& x, juce::Rectangle<int> a) { x.setBounds(a.reduced(0, 2)); };
        put(source, c.source); put(amount, c.amount); put(dest, c.dest); put(aux, c.aux); put(bipolar, c.bipolar);
        remove.setBounds(c.remove.withSizeKeepingCentre(18, 18));
    }

    void paint(juce::Graphics& g) override {
        const auto& t = ctx.theme;
        const auto c = columnsFor(getLocalBounds());
        const auto all = getLocalBounds().toFloat();
        if (drop) { g.setColour(t.sourceColour(dropSource).withAlpha(0.18f)); g.fillRect(all); }
        else if (route.active() && ctx.selection.source() == route.source) { g.setColour(t.sourceColour(route.source).withAlpha(0.07f)); g.fillRect(all); }
        g.setColour(t.line.withMultipliedAlpha(0.35f)); g.fillRect(all.withTop(all.getBottom() - 1));
        g.setColour(t.textDim.withMultipliedAlpha(route.active() ? 1.f : 0.55f)); g.setFont(t.numberFont(10.f));
        drawFit(g, String(slot + 1), c.num.withTrimmedRight(4).toFloat(), t.numberFont(10.f), juce::Justification::centredRight);
        if (route.active()) {
            g.setColour(t.text);
            drawFit(g, depthText(ctx.proc.param(P::amt(slot)).plain(), route.bipolar), c.value.toFloat(), t.numberFont(11.f), juce::Justification::centredRight);
        }
    }

    // a source chip can be dropped anywhere on the row
    static int sourceOf(const SourceDetails& d) {
        const auto s = d.description.toString();
        return s.startsWith(ModChip::kDragPrefix) ? juce::jlimit(0, kNumSources - 1, s.substring((int) std::strlen(ModChip::kDragPrefix)).getIntValue()) : (int) SrcNone;
    }
    bool isInterestedInDragSource(const SourceDetails& d) override { return sourceOf(d) != SrcNone; }
    void itemDragEnter(const SourceDetails& d) override { drop = true; dropSource = sourceOf(d); repaint(); }
    void itemDragExit(const SourceDetails&) override { drop = false; repaint(); }
    void itemDropped(const SourceDetails& d) override { drop = false; const int s = sourceOf(d); edit([s](ModRoute& r) { r.source = s; }); }

    Ctx& ctx; const int slot;
    ModRoute route; float level = 0, shownAmount = -1; bool drop = false; int dropSource = SrcNone, uses = 0;
    SourceCell source; Fader amount; PushButton dest, aux, bipolar, remove;
};

MatrixView::MatrixView(Ctx& c) : ctx(c) {
    for (int i = 0; i < kNumModSlots; ++i) {
        rows.push_back(std::make_unique<Row>(ctx, i));
        content.addAndMakeVisible(*rows.back());
    }
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(kScrollBar);
    addAndMakeVisible(viewport);
    ctx.proc.structureChanged.addChangeListener(this);
    ctx.selection.addChangeListener(this);
}
MatrixView::~MatrixView() {
    ctx.selection.removeChangeListener(this);
    ctx.proc.structureChanged.removeChangeListener(this);
}
void MatrixView::changeListenerCallback(juce::ChangeBroadcaster*) { for (auto& r : rows) r->refresh(); }
void MatrixView::paint(juce::Graphics& g) {
    const auto& t = ctx.theme;
    const auto c = columnsFor(getLocalBounds().removeFromTop(kHeaderHeight).withTrimmedRight(kScrollBar + 2));
    g.setColour(t.textDim); g.setFont(t.font(10.f, Weight::Medium));
    for (const auto& [name, area] : { std::pair("SOURCE", c.source), std::pair("AMOUNT", c.amount.getUnion(c.value)), std::pair("DESTINATION", c.dest), std::pair("SCALE BY", c.aux) })
        g.drawText(name, area.withTrimmedLeft(4), juce::Justification::centredLeft, false);
    g.setColour(t.line.withMultipliedAlpha(0.7f)); g.fillRect(0, kHeaderHeight - 1, getWidth(), 1);
}
void MatrixView::resized() {
    viewport.setBounds(getLocalBounds().withTrimmedTop(kHeaderHeight));
    const int w = juce::jmax(1, getWidth() - kScrollBar - 2);
    content.setSize(w, kRowHeight * (int) rows.size());
    for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds(0, (int) i * kRowHeight, w, kRowHeight);
}

} // namespace ui
