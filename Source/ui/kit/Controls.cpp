#include "ControlsDetail.h"
#include "ui/Layout.h"
#include <atomic>
#include <map>

namespace ui {

using namespace ichor;
using namespace detail;
using juce::String;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;

namespace {

// Guarantees every beginChangeGesture has its end, whatever interrupts the drag.
class Gesture {
public:
    ~Gesture() { end(); }
    void begin(IchorParam& p) { if (param == &p) return; end(); param = &p; p.beginChangeGesture(); }
    void set(float norm) { if (param != nullptr && std::abs(param->getValue() - norm) > 1e-7f) param->setValueNotifyingHost(norm); }
    void end() { if (auto* p = std::exchange(param, nullptr)) p->endChangeGesture(); }
    bool active() const { return param != nullptr; }
private:
    IchorParam* param = nullptr;
};

int sourceFrom(const juce::DragAndDropTarget::SourceDetails& d) {
    const auto s = d.description.toString();
    if (! s.startsWith(ModChip::kDragPrefix)) return SrcNone;
    const int v = s.substring((int) std::strlen(ModChip::kDragPrefix)).getIntValue();
    return v > SrcNone && v < kNumSources ? v : (int) SrcNone;
}

// First candidate that fits without heavy squeezing, else the last one.
String pickFitting(const juce::StringArray& candidates, const juce::Font& f, float width, float squeeze = 0.8f) {
    for (const auto& c : candidates) if (textWidth(f, c) * squeeze <= width) return c;
    return candidates[candidates.size() - 1];
}
String withoutVowels(const String& s) {
    String r;
    for (int i = 0; i < s.length(); ++i) if (i == 0 || s[i - 1] == ' ' || ! String("AEIOUaeiou").containsChar(s[i])) r << String::charToString(s[i]);
    return r;
}
// For narrow controls: a readable short form instead of cutting a label off.
String shortened(const String& s) {
    static const std::map<String, String> m {
        { "CUTOFF", "CUT" }, { "DETUNE", "DET" }, { "STEREO", "STER" }, { "DEPTH", "DEP" }, { "DELAY", "DLY" }, { "DELAY 1", "DLY 1" }, { "DELAY 2", "DLY 2" },
        { "DIM SIZE", "SIZE" }, { "DIM MIX", "DIM" }, { "BASS MONO", "MONO" }, { "LP-BP-HP", "MORPH" }, { "SPIN DEP", "DEP" }, { "LO CUT", "LOW" }, { "HI CUT", "HIGH" },
        { "UNISON", "UNI" }, { "VOICES", "VOI" }, { "VOLUME", "VOL" }, { "THRESH", "THR" }, { "AMOUNT", "AMT" }, { "WT POS", "POS" }, { "PATTERN", "PATT" }, { "LEVEL", "LVL" },
        { "WIDTH", "WID" }, { "STAGES", "STG" }, { "JITTER", "JITT" }, { "WARP 1", "WRP 1" }, { "WARP 2", "WRP 2" },
        // names of modes, for labels that show the current choice
        { "SYNC SOFT", "SOFT" }, { "BEND +", "BEND+" }, { "BEND -", "BEND-" }, { "BEND +/-", String::fromUTF8("BEND\xc2\xb1") }, { "ASYM +", "ASYM+" }, { "ASYM -", "ASYM-" },
        { "ASYM +/-", String::fromUTF8("ASYM\xc2\xb1") }, { "MIRROR", "MIRR" }, { "QUANTIZE", "QUANT" }, { "SINE REMAP", "REMAP" }, { "FM NOISE", "FM NOI" },
        { "LADDER 12", "LAD 12" }, { "LADDER 24", "LAD 24" }, { "DIODE ACID", "ACID" }, { "SVF MORPH", "MORPH" }, { "DUAL NOTCH", "NOTCH 2" }, { "COMB +", "COMB+" }, { "COMB -", "COMB-" },
        { "FLANGE", "FLNG" }, { "PHASER 8", "PHASE 8" }, { "TALKBOX", "TALK" }, { "DOWNSAMPLE", "SAMPLE" }, { "RING MOD", "RING" },
        { "SOFT CLIP", "SOFT" }, { "HARD CLIP", "HARD" }, { "DIODE 1", "DIO 1" }, { "DIODE 2", "DIO 2" }, { "LINEAR FOLD", "LINEAR" }, { "SINE FOLD", "SINE F" }, { "ZERO-SQUARE", "ZERO SQ" },
        { "RECTIFY", "RECT" }, { "SINE SHAPE", "SINE" }, { "EXCITER", "EXCITE" }, { "PING-PONG", "PING" }, { "SHIMMER", "SHIM" }, { "LOW SHELF", "LO SHELF" }, { "HIGH SHELF", "HI SHELF" },
        { "HIGH PASS", "HI PASS" }, { "LOW PASS", "LO PASS" }, { "TREMOLO", "TREM" }, { "AUTO-PAN", "PAN" }, { "TRANCE GATE", "GATE" }, { "FREQ SHIFT", "SHIFT" },
        { "BITCRUSHER", "CRUSH" }, { "DISTORTION", "DIST" }, { "COMPRESSOR", "COMP" }, { "EQUALIZER", "EQ" }, { "FREQ SHIFTER", "SHIFT" }, { "TREMOLO / GATE", "TREM" }, { "HYPER / DIMENSION", "HYPER" } };
    const auto it = m.find(s);
    return it != m.end() ? it->second : withoutVowels(s);
}
String fitLabel(const String& wanted, const String& standard, const juce::Font& f, float width) {
    return pickFitting({ wanted, shortened(wanted), standard, shortened(standard), withoutVowels(shortened(standard)) }, f, width - 3);
}
juce::StringArray valueForms(const String& full) {
    juce::StringArray r { full };
    r.addIfNotAlreadyThere(full.removeCharacters(" "));
    r.addIfNotAlreadyThere(full.replace(" kHz", "k").replace(" Hz", "").replace(" dB", "").replace(" %", "%").replace(" deg", String::fromUTF8("\xc2\xb0")).removeCharacters(" "));
    return r;
}

} // namespace

// ================================================================ ParamWidget
struct ParamWidget::Impl {
    struct Shown { int slot; ModRoute route; float amount; };
    enum class Drag { None, Value, Depth };

    std::atomic<bool> dirty { false };        // set from any thread, consumed by frame()
    std::vector<Shown> routes;
    float live = 0;
    bool hover = false; int hoverFrames = 0;
    int dropSource = SrcNone;
    Drag drag = Drag::None; bool moved = false;
    float accum = 0; Pt last;
    int depthSource = SrcNone, depthSlot = -1;
    float wheel = 0; int wheelFrames = 0;
    String message; int messageFrames = 0;
    Gesture gesture;
    std::unique_ptr<Bubble> bubble;
    std::unique_ptr<TextEntry> entry;

    void say(const String& t) { message = t; messageFrames = 45; }
};

ParamWidget::ParamWidget(Ctx& c, int p, juce::Colour t) : ctx(c), index(p), tint(t), impl(std::make_unique<Impl>()) {
    setTitle(paramTitle(p));
    param().addListener(this);
    ctx.clock.add(this);
    ctx.proc.structureChanged.addChangeListener(this);
    refreshRoutes();
}
ParamWidget::~ParamWidget() {
    ctx.proc.structureChanged.removeChangeListener(this);
    ctx.clock.remove(this);
    param().removeListener(this);
}

void ParamWidget::setParam(int p) {
    if (p == index) return;
    impl->gesture.end();
    impl->drag = Impl::Drag::None;
    impl->entry.reset();
    param().removeListener(this);
    index = p;
    param().addListener(this);
    setTitle(paramTitle(p));
    refreshRoutes();
    updateBubble();
    repaint();
}

bool ParamWidget::isHovered() const { return impl->hover; }
bool ParamWidget::isAdjusting() const { return impl->drag == Impl::Drag::Value; }

KnobState ParamWidget::state() const {
    KnobState s;
    s.value = param().getValue();
    s.modulated = ! impl->routes.empty();
    s.live = s.modulated ? juce::jlimit(0.f, 1.f, s.value + ctx.proc.synth().ui.modOffset[(size_t) index].load(std::memory_order_relaxed)) : s.value;
    s.bipolar = isCentred(index);
    s.hover = impl->hover;
    s.dragging = impl->drag != Impl::Drag::None;
    s.enabled = ! dimmed && isEnabled();
    s.dropTarget = impl->dropSource != SrcNone;
    s.own = tint;
    s.colour = s.dropTarget ? ctx.theme.sourceColour(impl->dropSource) : tint;
    s.arcs.reserve(impl->routes.size());
    for (const auto& r : impl->routes) s.arcs.push_back({ ctx.proc.param(P::amt(r.slot)).plain(), ctx.theme.sourceColour(r.route.source), r.route.bipolar });
    return s;
}

// ---- keeping up with the outside world ----
void ParamWidget::parameterValueChanged(int, float) { impl->dirty.store(true, std::memory_order_release); }

void ParamWidget::changeListenerCallback(juce::ChangeBroadcaster*) { refreshRoutes(); }

void ParamWidget::refreshRoutes() {
    std::vector<Impl::Shown> now;
    for (const int s : ctx.proc.routesTo(index)) now.push_back({ s, ctx.proc.route(s), ctx.proc.param(P::amt(s)).getValue() });
    const auto same = [](const Impl::Shown& a, const Impl::Shown& b) { return a.slot == b.slot && a.route == b.route; };
    const bool changed = now.size() != impl->routes.size() || ! std::equal(now.begin(), now.end(), impl->routes.begin(), same);
    impl->routes = std::move(now);
    if (changed) repaint();
}

void ParamWidget::frame() {
    auto& i = *impl;
    bool changed = i.dirty.exchange(false, std::memory_order_acquire), moved = false;
    if (! i.routes.empty()) {
        for (auto& r : i.routes) {
            const float a = ctx.proc.param(P::amt(r.slot)).getValue();
            if (std::abs(a - r.amount) > 1e-5f) { r.amount = a; changed = true; }
        }
        const float live = ctx.proc.synth().ui.modOffset[(size_t) index].load(std::memory_order_relaxed);
        if (std::abs(live - i.live) > 0.003f) { i.live = live; moved = true; }
    }
    if (i.wheelFrames > 0 && --i.wheelFrames == 0 && i.drag == Impl::Drag::None) i.gesture.end();
    bool bubble = changed || moved;
    if (i.hover && i.hoverFrames < 12) bubble = ++i.hoverFrames == 12 || bubble;
    if (i.messageFrames > 0 && --i.messageFrames == 0) { i.message.clear(); bubble = true; }
    if (changed) repaint();
    else if (moved) repaint(liveArea());
    if (bubble) updateBubble();
}

void ParamWidget::updateBubble() {
    auto& i = *impl;
    String text; auto colour = tint;
    if (i.message.isNotEmpty()) { text = i.message; colour = ctx.theme.warn; }
    else if (i.dropSource != SrcNone) { text = sourceName(ctx, i.dropSource) + String::fromUTF8(" \xe2\x86\x92 ") + paramTitle(index); colour = ctx.theme.sourceColour(i.dropSource); }
    else if (i.drag == Impl::Drag::Depth) {
        const float a = i.depthSlot >= 0 ? ctx.proc.param(P::amt(i.depthSlot)).plain() : 0.f;
        text = sourceName(ctx, i.depthSource) + "  " + depthText(a, i.depthSlot >= 0 && ctx.proc.route(i.depthSlot).bipolar);
        colour = ctx.theme.sourceColour(i.depthSource);
    }
    else if (! showsValue() && (isAdjusting() || i.wheelFrames > 0 || (i.hover && i.hoverFrames >= 12))) text = String(paramDef(index).label) + "  " + valueText(index, param().getValue());

    const bool hidden = getPeer() != nullptr && ! isShowing();
    if (text.isEmpty() || hidden) { if (i.bubble) i.bubble->setVisible(false); return; }
    if (! i.bubble) i.bubble = std::make_unique<Bubble>(ctx.theme);
    i.bubble->show(*this, text, colour);
}

String ParamWidget::getTooltip() {
    if (impl->drag != Impl::Drag::None || impl->entry) return {};
    String s = SettableTooltipClient::getTooltip();
    if (s.isNotEmpty()) s << "\n";
    s << paramTitle(index) << ": " << valueText(index, param().getValue());
    if (index == P::gloMore(P::GmVary)) s << "\nOn: random starts and the RANDOM source are new for every note, every time it plays.\nOff: they belong to the note's place in the song, so an export sounds like what you heard.";
    if (index >= P::AnewBase && index < P::KeepBase) s << "\nOn: the wave begins at its PHASE again on every struck note, so every stroke starts alike.\nOff: where notes touch or overlap in Mono or Legato, the wave runs on.";
    if (index == P::fx(P::FxDist, P::DistKeep) || index == P::fx(P::FxDist2, P::DistKeep)) s << "\nWhat lies below this keeps its level and its phase, whatever DRIVE, BIAS and OUT do. Its new partials are heard above the line.\n20 Hz: off.";
    for (const auto& r : impl->routes) {
        s << "\n" << sourceName(ctx, r.route.source) << "  " << depthText(ctx.proc.param(P::amt(r.slot)).plain(), r.route.bipolar);
        if (r.route.aux != SrcNone) s << String::fromUTF8("  \xc3\x97 ") << sourceName(ctx, r.route.aux);
    }
    return s;
}

// ---- mouse ----
Pt ParamWidget::dragScale() const {
    const auto& d = paramDef(index);
    const float pixels = d.stepped() ? juce::jlimit(110.f, 320.f, (d.max - d.min) * 9.f) : 200.f;
    return { 1.f / pixels, 1.f / pixels };
}

void ParamWidget::mouseDown(const juce::MouseEvent& e) {
    auto& i = *impl;
    i.gesture.end(); i.wheelFrames = 0;
    if (e.mods.isPopupMenu()) { showContextMenu(); return; }
    if (! e.mods.isLeftButtonDown() || ! isEnabled()) return;
    i.last = e.position; i.moved = false;
    if (e.mods.isAltDown()) {
        i.depthSource = ctx.selection.source();
        if (! paramDef(index).modulatable) i.say("Can't be modulated");
        else if (i.depthSource == SrcNone) i.say("Select a modulation source first");
        else {
            i.drag = Impl::Drag::Depth;
            i.depthSlot = routeBetween(ctx, i.depthSource, index);
            i.accum = i.depthSlot >= 0 ? ctx.proc.param(P::amt(i.depthSlot)).plain() : 0.f;
        }
    } else {
        i.drag = Impl::Drag::Value;
        i.accum = param().getValue();
        i.gesture.begin(param());
    }
    repaint(); updateBubble();
}

void ParamWidget::mouseDrag(const juce::MouseEvent& e) {
    auto& i = *impl;
    if (i.drag == Impl::Drag::None) return;
    const Pt d(e.position.x - i.last.x, i.last.y - e.position.y);
    i.last = e.position;
    if (d.isOrigin()) return;
    if (! i.moved) {
        i.moved = true;
        e.source.enableUnboundedMouseMovement(true, true);      // keeps going when the cursor hits the screen edge
    }
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.f;
    if (i.drag == Impl::Drag::Value) {
        const Pt k = dragScale();
        i.accum = juce::jlimit(0.f, 1.f, i.accum + (d.x * k.x + d.y * k.y) * fine);
        i.gesture.set(paramDef(index).stepped() ? toNorm(index, toPlain(index, i.accum)) : i.accum);
    } else {
        i.accum = juce::jlimit(-1.f, 1.f, i.accum + (d.x + d.y) * fine / 150.f);
        if (i.depthSlot < 0) {
            i.depthSlot = ctx.proc.addRoute(i.depthSource, index, i.accum, defaultsToBipolar(i.depthSource, index));
            if (i.depthSlot < 0) { i.drag = Impl::Drag::None; i.say("The matrix is full"); }
            else refreshRoutes();
        }
        if (i.depthSlot >= 0) { auto& a = ctx.proc.param(P::amt(i.depthSlot)); i.gesture.begin(a); i.gesture.set(toNorm(P::amt(i.depthSlot), i.accum)); }
    }
    repaint(); updateBubble();
}

void ParamWidget::mouseUp(const juce::MouseEvent&) {
    auto& i = *impl;
    if (i.drag == Impl::Drag::None) return;
    i.drag = Impl::Drag::None;
    i.gesture.end();
    repaint(); updateBubble();
}

void ParamWidget::mouseDoubleClick(const juce::MouseEvent& e) {
    if (e.mods.isLeftButtonDown() && ! e.mods.isAltDown() && isEnabled()) setValue(param().getDefaultValue());
}
void ParamWidget::mouseEnter(const juce::MouseEvent&) { impl->hover = true; impl->hoverFrames = 0; repaint(); }
void ParamWidget::mouseExit(const juce::MouseEvent&) {
    impl->hover = false;
    if (impl->drag == Impl::Drag::None) { impl->wheelFrames = 0; impl->gesture.end(); }     // don't hold a wheel gesture open while another widget may start one
    repaint(); updateBubble();
}

void ParamWidget::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    auto& i = *impl;
    // Inside something that scrolls, the wheel belongs to the scrolling.
    auto* vp = findParentComponentOfClass<juce::Viewport>();
    const bool scrolls = vp != nullptr && (vp->canScrollVertically() || vp->canScrollHorizontally());
    if (scrolls || ! isEnabled()) { Component::mouseWheelMove(e, w); return; }
    if (i.drag != Impl::Drag::None || e.mods.isAnyMouseButtonDown()) return;
    const float d = (std::abs(w.deltaY) >= std::abs(w.deltaX) ? w.deltaY : -w.deltaX) * (w.isReversed ? -1.f : 1.f);
    if (std::abs(d) < 1e-6f) return;
    i.gesture.begin(param());
    i.wheelFrames = 9;
    if (paramDef(index).stepped()) {
        if (w.isInertial) return;                               // a flick must not run through a whole list
        if (i.wheel * d < 0) i.wheel = 0;
        i.wheel += w.isSmooth ? d : (d > 0 ? 1.f : -1.f);
        const float threshold = w.isSmooth ? 0.12f : 1.f;
        const int n = (int) (i.wheel / threshold);
        if (n == 0) return;
        i.wheel = 0;
        if (leaveOwnTable(ctx, index)) return;
        const auto& def = paramDef(index);
        i.gesture.set(toNorm(index, juce::jlimit(def.min, def.max, param().plain() + (n > 0 ? 1.f : -1.f))));
    } else {
        i.gesture.set(juce::jlimit(0.f, 1.f, param().getValue() + d * (e.mods.isShiftDown() ? 0.015f : 0.15f)));
    }
    repaint(); updateBubble();
}

void ParamWidget::setValue(float norm) {
    if (impl->gesture.active()) { impl->accum = norm; impl->gesture.set(norm); }
    else { Gesture g; g.begin(param()); g.set(norm); }
    repaint(); updateBubble();
}
void ParamWidget::step(int delta) {
    if (leaveOwnTable(ctx, index)) return;
    const auto& d = paramDef(index);
    const int n = (int) (d.max - d.min) + 1;
    int v = juce::roundToInt(param().plain() - d.min) + delta;
    v = d.curve == Curve::Choice ? ((v % n) + n) % n : juce::jlimit(0, n - 1, v);
    setValue(toNorm(index, d.min + (float) v));
}

// ---- modulation sources dropped on the widget ----
bool ParamWidget::isInterestedInDragSource(const SourceDetails& d) { return isEnabled() && paramDef(index).modulatable && sourceFrom(d) != SrcNone; }
void ParamWidget::itemDragEnter(const SourceDetails& d) { impl->dropSource = sourceFrom(d); repaint(); updateBubble(); }
void ParamWidget::itemDragExit(const SourceDetails&) { impl->dropSource = SrcNone; repaint(); updateBubble(); }
void ParamWidget::itemDropped(const SourceDetails& d) {
    const int s = sourceFrom(d);
    impl->dropSource = SrcNone;
    if (s != SrcNone && routeBetween(ctx, s, index) < 0 && ctx.proc.addRoute(s, index, 0.25f, defaultsToBipolar(s, index)) < 0) impl->say("The matrix is full");
    refreshRoutes();
    ctx.selection.setSource(s);
    repaint(); updateBubble();
}

// ---- menu ----
void ParamWidget::editText(int p) {
    TextEntry::open(impl->entry, ctx.theme, *this, valueText(p, ctx.proc.param(p).getValue()), [this, p](const String& t) {
        if (const auto v = parseTyped(p, t, ctx.proc.param(p).plain())) ctx.proc.setParamPlain(p, *v);
        else { impl->say(String::fromUTF8("Not a value: \xe2\x80\x9c") + t.substring(0, 24) + String::fromUTF8("\xe2\x80\x9d")); updateBubble(); }
    });
}

void ParamWidget::showContextMenu() {
    const auto& d = paramDef(index);
    const juce::Component::SafePointer<ParamWidget> safe(this);
    juce::PopupMenu m;
    m.addSectionHeader(paramTitle(index) + "   " + valueText(index, param().getValue()));
    if (d.choices == nullptr && d.curve != Curve::Bool) m.addItem(String::fromUTF8("Enter value\xe2\x80\xa6"), [safe] { if (safe) safe->editText(safe->index); });
    m.addItem("Reset to " + valueText(index, param().getDefaultValue()), [safe] { if (safe) safe->setValue(safe->param().getDefaultValue()); });
    if (d.modulatable) {
        const int target = index;
        juce::PopupMenu add;
        addSourceItems(add, ctx, *this, SrcNone, [safe, target](int s) {
            if (! safe) return;
            auto& c = safe->ctx;
            if (routeBetween(c, s, target) < 0 && c.proc.addRoute(s, target, 0.25f, defaultsToBipolar(s, target)) < 0) { safe->impl->say("The matrix is full"); safe->updateBubble(); }
            c.selection.setSource(s);
        });
        m.addSubMenu("Add modulation from", add);
        if (! impl->routes.empty()) m.addSectionHeader("Modulated by");
        for (const auto& r : impl->routes) {
            const int slot = r.slot;
            auto sub = routeMenu(ctx, *this, slot, [safe, slot] { if (safe) safe->editText(P::amt(slot)); });
            juce::PopupMenu::Item it(sourceName(ctx, r.route.source) + "   " + depthText(ctx.proc.param(P::amt(slot)).plain(), r.route.bipolar));
            it.subMenu = std::make_unique<juce::PopupMenu>(std::move(sub));
            it.colour = ctx.theme.sourceColour(r.route.source);
            m.addItem(std::move(it));
        }
        if (impl->routes.size() > 1) m.addItem("Remove all modulation", [safe, target] { if (safe) for (const int s : safe->ctx.proc.routesTo(target)) safe->ctx.proc.clearRoute(s); });
    }
    showMenu(m, *this);
}

void ParamWidget::paintRouteDots(juce::Graphics& g, Rect r) const {
    if (impl->dropSource != SrcNone) {
        const auto c = ctx.theme.sourceColour(impl->dropSource);
        g.setColour(c.withAlpha(0.2f)); g.fillRoundedRectangle(r, juce::jmin(ctx.theme.corner, r.getHeight() * 0.5f));
        g.setColour(c); g.drawRoundedRectangle(r.reduced(0.75f), juce::jmin(ctx.theme.corner, r.getHeight() * 0.5f), 1.5f);
    }
    float x = r.getRight() - 4.5f;
    for (size_t i = 0; i < juce::jmin<size_t>(4, impl->routes.size()); ++i, x -= 5.5f) {
        g.setColour(ctx.theme.sourceColour(impl->routes[i].route.source));
        g.fillEllipse(Rect(3.6f, 3.6f).withCentre({ x, r.getY() + 4.f }));
    }
}

// ================================================================ Knob
Knob::Knob(Ctx& c, int p, juce::Colour t, const String& l) : ParamWidget(c, p, t), customLabel(l) {}
void Knob::setParam(int p) { ParamWidget::setParam(p); }
void Knob::setLabel(const String& l) { if (l != customLabel) { customLabel = l; repaint(); } }

namespace {
constexpr float kLabelHeight = 13.f, kLabelOverlap = 0.08f, kMinLabelledHeight = 30.f;
float labelSize(float dial) { return juce::jlimit(10.f, 12.f, 9.2f + dial * 0.03f); }
}

Rect Knob::dial() const {
    const auto b = getLocalBounds().toFloat();
    if (! showLabel || b.getHeight() < kMinLabelledHeight) return b.withSizeKeepingCentre(juce::jmin(b.getWidth(), b.getHeight()), juce::jmin(b.getWidth(), b.getHeight()));
    // the arc is open at the bottom, so the label may move up into its square a little
    const float d = juce::jmin(b.getWidth(), (b.getHeight() - kLabelHeight) / (1 - kLabelOverlap));
    const float total = d * (1 - kLabelOverlap) + kLabelHeight;
    return { b.getCentreX() - d * 0.5f, (b.getHeight() - total) * 0.5f, d, d };
}
bool Knob::showsValue() const {
    if (! showLabel || (float) getHeight() < kMinLabelledHeight) return false;
    const auto forms = valueForms(valueText(index, param().getValue()));
    return textWidth(ctx.theme.numberFont(labelSize(dial().getWidth())), forms[forms.size() - 1]) * 0.78f <= (float) getWidth();
}
// Modulation moves the dial only; the label starts two pixels into its area, so it needn't be laid out again.
Rect Knob::labelArea() const { const auto d = dial(); return { 0, d.getY() + d.getHeight() * (1 - kLabelOverlap), (float) getWidth(), kLabelHeight }; }
juce::Rectangle<int> Knob::liveArea() const {
    const auto r = dial().expanded(2.f).getSmallestIntegerContainer();
    return ! showLabel || (float) getHeight() < kMinLabelledHeight ? r : r.withBottom(juce::jmin(r.getBottom(), (int) std::floor(labelArea().getY() + 1.f)));
}
void Knob::paint(juce::Graphics& g) {
    const auto d = dial();
    const auto s = state();
    ctx.theme.paintKnob(g, d, s);
    if (! showLabel || (float) getHeight() < kMinLabelledHeight) return;
    const auto area = labelArea();
    if (! g.clipRegionIntersects(area.withTrimmedTop(2).getSmallestIntegerContainer())) return;
    const float size = labelSize(d.getWidth());
    if ((s.hover || isAdjusting()) && showsValue()) {
        const auto f = ctx.theme.numberFont(size);
        g.setColour(s.enabled ? ctx.theme.text : ctx.theme.textDim);
        drawFit(g, pickFitting(valueForms(valueText(index, param().getValue())), f, area.getWidth(), 0.9f), area, f, juce::Justification::centred);
    } else {
        const auto f = ctx.theme.font(size, Weight::Medium);
        const String standard(paramDef(index).label);
        g.setColour(ctx.theme.textDim.withMultipliedAlpha(s.enabled ? 1.f : 0.6f));
        drawFit(g, fitLabel(customLabel.isEmpty() ? standard : customLabel, standard, f, area.getWidth()), area.reduced(1.5f, 0), f, juce::Justification::centred);
    }
}

// ================================================================ Fader
Fader::Fader(Ctx& c, int p, juce::Colour t, bool v, const String& l) : ParamWidget(c, p, t), vertical(v), label(l) {}

Rect Fader::track(Rect* labelArea, Rect* valueArea) const {
    auto b = getLocalBounds().toFloat();
    Rect l, v;
    if (label.isNotEmpty()) {
        if (vertical) l = v = b.removeFromBottom(juce::jmin(kLabelHeight, b.getHeight() * 0.3f));
        else if (b.getHeight() >= 26) { l = b.removeFromTop(kLabelHeight); v = l.removeFromRight(juce::jmin(58.f, l.getWidth() * 0.5f)); }
        else {
            l = b.removeFromLeft(juce::jmin(textWidth(ctx.theme.font(10.5f, Weight::Medium), label) + 6, b.getWidth() * 0.35f));
            if (b.getWidth() > 110) v = b.removeFromRight(50);
        }
    }
    if (labelArea != nullptr) *labelArea = l;
    if (valueArea != nullptr) *valueArea = v;
    return b;
}
bool Fader::showsValue() const { Rect v; track(nullptr, &v); return v.getWidth() >= 34; }
Pt Fader::dragScale() const {
    const float k = 1.f / juce::jmax(20.f, ctx.theme.faderTravel(track(), vertical));
    return vertical ? Pt(0, k) : Pt(k, 0);
}
void Fader::paint(juce::Graphics& g) {
    Rect l, v;
    const auto t = track(&l, &v);
    const auto s = state();
    ctx.theme.paintFader(g, t, s, vertical);
    if (label.isEmpty()) return;
    const auto nf = ctx.theme.numberFont(10.5f);
    const auto value = [&] { return pickFitting(valueForms(valueText(index, param().getValue())), nf, v.getWidth(), 0.9f); };
    const bool swap = vertical && (s.hover || isAdjusting()) && showsValue();
    if (! swap) { g.setColour(ctx.theme.textDim); drawFit(g, label, l, ctx.theme.font(10.5f, Weight::Medium), vertical ? juce::Justification::centred : juce::Justification::centredLeft); }
    if (swap || (! vertical && ! v.isEmpty())) {
        g.setColour(s.hover || s.dragging ? ctx.theme.text : ctx.theme.textDim.interpolatedWith(ctx.theme.text, 0.4f));
        drawFit(g, value(), v, nf, vertical ? juce::Justification::centred : juce::Justification::centredRight);
    }
}

// ================================================================ Toggle
Toggle::Toggle(Ctx& c, int p, juce::Colour t, const String& s) : ParamWidget(c, p, t), text(s) {}
void Toggle::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const bool fade = dimmed || ! isEnabled();
    if (fade) g.beginTransparencyLayer(0.5f);
    ctx.theme.paintToggle(g, r, text, param().getValue() >= 0.5f, isHovered(), tint);
    if (fade) g.endTransparencyLayer();
    paintRouteDots(g, r);
}
void Toggle::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) { ParamWidget::mouseDown(e); return; }
    if (e.mods.isLeftButtonDown() && isEnabled()) setValue(param().getValue() >= 0.5f ? 0.f : 1.f);
}

// ================================================================ Choice
Choice::Choice(Ctx& c, int p, juce::Colour t, bool a) : ParamWidget(c, p, t), arrows(a) {}
int Choice::tableOf() const { for (int o = 0; o < kNumOsc; ++o) if (index == P::osc(o, P::OscTable)) return o; return -1; }
void Choice::frame() {
    if (const int o = tableOf(); o >= 0) if (const bool now = playsOwnTable(ctx, o); now != own) { own = now; repaint(); }
    ParamWidget::frame();
}
int Choice::arrowWidth() const { return arrows && getWidth() >= 56 ? juce::jlimit(12, 20, getHeight()) : 0; }
void Choice::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat();
    const bool fade = dimmed || ! isEnabled();
    if (fade) g.beginTransparencyLayer(0.5f);
    const float aw = (float) arrowWidth();
    if (aw > 0) {
        const auto left = r.removeFromLeft(aw), right = r.removeFromRight(aw);
        const auto m = getMouseXYRelative().toFloat();
        const float s = juce::jlimit(8.f, 11.f, r.getHeight() * 0.5f);
        for (const auto& [area, icon] : { std::pair(left, Icon::Left), std::pair(right, Icon::Right) })
            paintIcon(g, icon, area.withSizeKeepingCentre(s, s), isHovered() && area.contains(m) ? ctx.theme.text : ctx.theme.textDim);
    }
    ctx.theme.paintChoice(g, r, prefix + (tableOf() >= 0 ? tableName(ctx, tableOf()) : valueText(index, param().getValue())), isHovered(), tint);
    if (fade) g.endTransparencyLayer();
    paintRouteDots(g, r);
}
void Choice::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) { ParamWidget::mouseDown(e); return; }
    if (! e.mods.isLeftButtonDown() || ! isEnabled()) return;
    if (const int aw = arrowWidth(); aw > 0) {
        if (e.x < aw) { step(-1); return; }
        if (e.x >= getWidth() - aw) { step(1); return; }
    }
    if (paramDef(index).choices == nullptr) return;
    const int current = juce::roundToInt(param().plain());
    juce::PopupMenu m;
    const int osc = tableOf();
    const auto mine = osc >= 0 ? ctx.proc.ownTable(osc) : nullptr;
    const bool playing = osc >= 0 && playsOwnTable(ctx, osc);
    if (mine != nullptr && mine->valid()) {                      // a table that came with the sound stands above the built-in ones
        m.addSectionHeader("THIS SOUND");
        m.addItem(juce::PopupMenu::Item(mine->name.empty() ? String("Own table") : String::fromUTF8(mine->name.c_str())).setID(kOwnTableItem).setTicked(playing)
                      .setAction([self = juce::Component::SafePointer<Choice>(this), osc] { if (self != nullptr) self->ctx.proc.setParamPlain(P::oscMore(osc, P::OmOwn), 1); }));
    }
    addChoiceItems(m, *this, index, playing ? -1 : current, [this](int i) { leaveOwnTable(ctx, index); setValue(toNorm(index, (float) i)); });
    showMenu(m, *this, playing ? kOwnTableItem : current + 1);
}

// ================================================================ NumberBox
NumberBox::NumberBox(Ctx& c, int p, juce::Colour t, const String& l) : ParamWidget(c, p, t), label(l) { setMouseCursor(juce::MouseCursor::UpDownResizeCursor); }
void NumberBox::paint(juce::Graphics& g) {
    const auto& t = ctx.theme;
    const auto s = state();
    auto r = getLocalBounds().toFloat();
    const String name = label.isEmpty() ? String(paramDef(index).label) : label;
    const bool below = r.getHeight() >= 30;
    Rect lab;
    if (below) lab = r.removeFromBottom(kLabelHeight);
    else if (r.getWidth() >= 54) lab = r.withTrimmedLeft(6).withWidth(r.getWidth() * 0.5f - 4);

    const float c = juce::jmin(t.corner, r.getHeight() * 0.3f);
    if (! s.enabled) g.beginTransparencyLayer(0.5f);
    g.setColour(t.display); g.fillRoundedRectangle(r, c);
    g.setColour(s.dropTarget || s.dragging ? s.colour : (s.hover ? t.line.brighter(0.4f) : t.line.withMultipliedAlpha(0.8f)));
    g.drawRoundedRectangle(r.reduced(0.5f), c, s.dropTarget ? 1.6f : 1.f);

    if (! lab.isEmpty()) {
        const auto f = t.font(10.f, Weight::Medium);
        g.setColour(t.textDim);
        drawFit(g, fitLabel(name, String(paramDef(index).label), f, lab.getWidth()), lab, f, below ? juce::Justification::centred : juce::Justification::centredLeft);
    }
    const auto& d = paramDef(index);
    const float plain = param().plain();
    String v = d.curve == Curve::Int || d.unit == Unit::Cents ? String(juce::roundToInt(plain)) : valueForms(valueText(index, param().getValue()))[1];
    if (d.min < 0 && d.unit != Unit::Pan && plain >= 0.5f && ! v.startsWith("+")) v = "+" + v;
    const auto f = t.numberFont(juce::jlimit(10.5f, 15.f, r.getHeight() * 0.6f));
    g.setColour(s.dragging ? s.colour.brighter(0.3f) : t.text);
    const bool inside = ! below && ! lab.isEmpty();
    drawFit(g, v, inside ? r.withTrimmedLeft(r.getWidth() * 0.5f).withTrimmedRight(6) : r.reduced(3, 0), f, inside ? juce::Justification::centredRight : juce::Justification::centred);

    if (s.modulated) {      // where modulation is taking the value right now, along the bottom edge
        const float x0 = r.getX() + 4, w = r.getWidth() - 8, a = juce::jmin(s.value, s.live), b = juce::jmax(s.value, s.live);
        g.setColour(s.arcs.front().colour);
        g.fillRect(Rect(x0 + a * w, r.getBottom() - 2.6f, juce::jmax(2.f, (b - a) * w), 1.6f));
    }
    if (! s.enabled) g.endTransparencyLayer();
}

// ================================================================ RateKnob
RateKnob::RateKnob(Ctx& c, int hzParam, int divParam, int syncParam, juce::Colour t, const String& l)
    : ctx(c), hz(c, hzParam, t, l), div(c, divParam, t, l), sync(syncParam) {
    addChildComponent(hz); addChildComponent(div);
    frame();
    ctx.clock.add(this);
}
RateKnob::~RateKnob() { ctx.clock.remove(this); }
void RateKnob::setParams(int h, int d, int s) { hz.setParam(h); div.setParam(d); sync = s; frame(); }
void RateKnob::resized() { hz.setBounds(getLocalBounds()); div.setBounds(getLocalBounds()); }
void RateKnob::frame() {
    const bool synced = ctx.proc.param(sync).getValue() >= 0.5f;
    if (div.isVisible() == synced && hz.isVisible() != synced) return;
    hz.setVisible(! synced); div.setVisible(synced);
}
void RateKnob::setDimmed(bool d) { hz.setDimmed(d); div.setDimmed(d); }
void RateKnob::setTint(juce::Colour c) { hz.setTint(c); div.setTint(c); }

// ================================================================ ModChip
ModChip::ModChip(Ctx& c, int s) : ctx(c), source(s) {
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    ctx.clock.add(this);
    ctx.selection.addChangeListener(this);
    ctx.proc.structureChanged.addChangeListener(this);
}
ModChip::~ModChip() {
    ctx.proc.structureChanged.removeChangeListener(this);
    ctx.selection.removeChangeListener(this);
    ctx.clock.remove(this);
}
// What a route does, seen from one of its two sources: "Osc A Level", or "scales LFO 1 to Osc A Level".
static String routeText(Ctx& ctx, int slot, int source) {
    const auto r = ctx.proc.route(slot);
    return r.source == source ? paramTitle(r.dest) : "scales " + sourceName(ctx, r.source) + " to " + paramTitle(r.dest);
}
static float level01(Ctx& ctx, int source) {
    const float v = ctx.proc.synth().ui.source[(size_t) source].load(std::memory_order_relaxed);
    return juce::jlimit(0.f, 1.f, modSourceInfo(source).bipolar ? 0.5f + 0.5f * v : v);
}
void ModChip::frame() {
    const float steps = (float) juce::jmax(24, getWidth());         // no finer than the meter can show
    const float v = std::round(level01(ctx, source) * steps) / steps;
    if (std::abs(v - shown) < 1e-4f) return;
    shown = v;
    repaint();
}
void ModChip::paint(juce::Graphics& g) {
    String name(modSourceInfo(source).shortName);
    if (source >= SrcMacro1 && source <= SrcMacro8 && ! shortName && getWidth() >= 64) {
        const auto given = ctx.proc.macroName(source - SrcMacro1).trim();
        if (given.isNotEmpty() && given != String(modSourceInfo(source).name)) name = given;
    }
    if (getWidth() < 48) {                                                // many chips in one line: shorter names instead of cut ones
        if (source >= SrcStep1) name = "ST " + String(source - SrcStep1 + 1);
        else if (source == SrcModWheel) name = "WHL"; else if (source == SrcAftertouch) name = "AFT"; else if (source == SrcConstant) name = "CST"; else if (source == SrcVelocity) name = "VEL"; else if (source == SrcRandom) name = "RND";
    }
    ctx.theme.paintChip(g, getLocalBounds().toFloat(), name, ctx.selection.source() == source, isMouseOver(), juce::jmax(0.f, shown),
                        (int) ctx.proc.routesFrom(source).size(), ctx.theme.sourceColour(source));
}
String ModChip::getTooltip() {
    String s = SettableTooltipClient::getTooltip();
    if (s.isNotEmpty()) s << "\n";
    s << sourceName(ctx, source) << ": drag onto a control to modulate it";
    for (const int slot : ctx.proc.routesFrom(source)) {
        const auto r = ctx.proc.route(slot);
        s << String::fromUTF8("\n\xe2\x86\x92 ") << routeText(ctx, slot, source) << "  " << depthText(ctx.proc.param(P::amt(slot)).plain(), r.bipolar);
    }
    return s;
}
void ModChip::mouseDrag(const juce::MouseEvent& e) { dragSource(ctx, *this, source, e); }
void ModChip::mouseUp(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu m;
        m.addSectionHeader(sourceName(ctx, source));
        const auto slots = ctx.proc.routesFrom(source);
        if (slots.empty()) m.addItem("Not used: drag it onto a control", false, false, [] {});
        for (const int slot : slots) {
            const auto r = ctx.proc.route(slot);
            m.addSubMenu(routeText(ctx, slot, source) + "   " + depthText(ctx.proc.param(P::amt(slot)).plain(), r.bipolar), routeMenu(ctx, *this, slot, {}));
        }
        showMenu(m, *this);
        return;
    }
    if (e.mouseWasDraggedSinceMouseDown() || ! getLocalBounds().contains(e.getPosition())) return;
    ctx.selection.setSource(source);
    if (onClick) onClick();
}

// ================================================================ MacroKnob
MacroKnob::MacroKnob(Ctx& c, int i) : ctx(c), index(i), knob(c, P::macro(i), c.theme.sourceColour(SrcMacro1 + i)), chip(c, SrcMacro1 + i) {
    knob.showLabel = false;
    chip.shortName = true;
    name.setFont(ctx.theme.font(11.f, Weight::Medium));
    name.setJustificationType(juce::Justification::centred);
    name.setMinimumHorizontalScale(0.75f);
    name.setBorderSize({});
    name.setColour(juce::Label::textColourId, ctx.theme.text);
    name.setColour(juce::Label::textWhenEditingColourId, ctx.theme.text);
    name.setColour(juce::Label::backgroundWhenEditingColourId, ctx.theme.display);
    name.setEditable(false, true, false);
    name.setTooltip("Double-click to rename");
    name.onTextChange = [this] {
        const auto t = name.getText().trim();
        ctx.proc.setMacroName(index, t.isEmpty() ? "Macro " + String(index + 1) : t);
    };
    name.setText(ctx.proc.macroName(index), juce::dontSendNotification);
    addAndMakeVisible(knob); addAndMakeVisible(name); addAndMakeVisible(chip);
    ctx.proc.structureChanged.addChangeListener(this);
}
MacroKnob::~MacroKnob() { ctx.proc.structureChanged.removeChangeListener(this); }
void MacroKnob::changeListenerCallback(juce::ChangeBroadcaster*) { if (! name.isBeingEdited()) name.setText(ctx.proc.macroName(index), juce::dontSendNotification); }
void MacroKnob::resized() {
    auto r = getLocalBounds();
    const bool wide = (float) r.getWidth() >= (float) r.getHeight() * 1.5f;
    name.setVisible(wide ? r.getHeight() >= 32 : r.getHeight() >= 62);
    name.setJustificationType(wide ? juce::Justification::centredLeft : juce::Justification::centred);
    if (wide) {
        knob.setBounds(r.removeFromLeft(r.getHeight()));
        r.removeFromLeft(5);
        const int chipH = juce::jlimit(16, 22, r.getHeight() / 2 - 1);
        if (name.isVisible()) { auto col = r.withSizeKeepingCentre(r.getWidth(), juce::jmin(r.getHeight(), chipH + 18)); name.setBounds(col.removeFromTop(16)); chip.setBounds(col.removeFromBottom(chipH)); }
        else chip.setBounds(r.withSizeKeepingCentre(r.getWidth(), juce::jmin(20, r.getHeight())));
    } else {
        chip.setBounds(r.removeFromBottom(17).withSizeKeepingCentre(juce::jmin(r.getWidth(), 72), 17));
        r.removeFromBottom(1);
        if (name.isVisible()) name.setBounds(r.removeFromBottom(15));
        // the dial is open at the bottom, so the name can sit a little higher
        const int d = juce::jmin(r.getWidth(), r.getHeight() + (name.isVisible() ? 3 : 0));
        knob.setBounds(r.getCentreX() - d / 2, r.getBottom() + (name.isVisible() ? 3 : 0) - d, d, d);
        name.toFront(false);
    }
}

// ================================================================ LayoutSwitcher
LayoutSwitcher::LayoutSwitcher(Ctx& c) : ctx(c) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
void LayoutSwitcher::paint(juce::Graphics& g) {
    const String name(layouts()[(size_t) juce::jlimit(0, kNumLayouts - 1, ctx.currentLayout())].name);
    const String full = "Layout: " + name;
    const float room = (float) getWidth() - 30;
    ctx.theme.paintChoice(g, getLocalBounds().toFloat(), textWidth(ctx.theme.font(juce::jlimit(10.f, 14.f, (float) getHeight() * 0.52f), Weight::Medium), full) <= room ? full : name, isMouseOver(), ctx.theme.accent);
}
void LayoutSwitcher::mouseUp(const juce::MouseEvent& e) {
    if (! getLocalBounds().contains(e.getPosition())) return;
    juce::PopupMenu m;
    m.addSectionHeader("Interface layout");
    const int now = ctx.currentLayout();
    for (const int i : kLayoutMenu) {
        const auto& l = layouts()[(size_t) i];
        juce::PopupMenu::Item it(String::fromUTF8(l.name));
        it.itemID = i + 1; it.isTicked = i == now;
        it.shortcutKeyDescription = String::fromUTF8(l.blurb);
        it.action = [safe = juce::Component::SafePointer<LayoutSwitcher>(this), i, now] { if (safe && i != now) safe->ctx.switchLayout(i); };
        m.addItem(std::move(it));
    }
    showMenu(m, *this);
}

// ================================================================ Tabs
Tabs::Tabs(Ctx& c, juce::StringArray n, bool v) : ctx(c), names(std::move(n)), vertical(v) {}
juce::Rectangle<int> Tabs::tabArea(int i) const {
    const int n = juce::jmax(1, names.size());
    if (vertical) { const int h = juce::jmin(40, getHeight() / n); return { 0, i * h, getWidth(), h }; }
    const int x0 = i * getWidth() / n, x1 = (i + 1) * getWidth() / n;
    return { x0, 0, x1 - x0, getHeight() };
}
void Tabs::select(int i, bool notify) {
    if (! juce::isPositiveAndBelow(i, names.size()) || i == index) return;
    index = i;
    repaint();
    if (notify && onChange) onChange(i);
}
void Tabs::paint(juce::Graphics& g) { for (int i = 0; i < names.size(); ++i) ctx.theme.paintTab(g, tabArea(i).toFloat(), names[i], i == index, i == hover); }
void Tabs::mouseDown(const juce::MouseEvent& e) { for (int i = 0; i < names.size(); ++i) if (tabArea(i).contains(e.getPosition())) { select(i); return; } }
void Tabs::mouseMove(const juce::MouseEvent& e) {
    int h = -1;
    for (int i = 0; i < names.size(); ++i) if (tabArea(i).contains(e.getPosition())) h = i;
    if (h != hover) { hover = h; repaint(); }
}
void Tabs::mouseExit(const juce::MouseEvent&) { hover = -1; repaint(); }

} // namespace ui
