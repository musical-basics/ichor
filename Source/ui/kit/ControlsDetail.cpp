#include "ControlsDetail.h"
#include "ui/Layout.h"

namespace ui::detail {

using namespace ichor;
using juce::String;
using Rect = juce::Rectangle<float>;

namespace {

std::function<void()> guarded(juce::Component& owner, std::function<void()> f) {
    return [safe = juce::Component::SafePointer<juce::Component>(&owner), fn = std::move(f)] { if (safe != nullptr && fn) fn(); };
}

juce::PopupMenu::Item item(const String& text, juce::Component& owner, std::function<void()> f, bool ticked = false, bool enabled = true, int id = -1) {
    return juce::PopupMenu::Item(text).setID(id).setTicked(ticked).setEnabled(enabled).setAction(guarded(owner, std::move(f)));
}

struct Group { const char* title; std::vector<int> items; bool newColumn; };

int find(const NameList& n, const char* name) {
    const auto it = std::find(n.begin(), n.end(), name);
    return it == n.end() ? -1 : (int) (it - n.begin());
}

// Groups given by explicit member names; anything appended to the list later lands in "More".
struct NamedGroup { const char* title; std::vector<const char*> names; bool newColumn; };
std::vector<Group> resolve(const NameList& all, const std::vector<NamedGroup>& groups) {
    std::vector<Group> out;
    std::vector<bool> used(all.size(), false);
    for (const auto& g : groups) {
        Group r { g.title, {}, g.newColumn };
        for (const char* n : g.names) if (const int i = find(all, n); i >= 0) { r.items.push_back(i); used[(size_t) i] = true; }
        if (! r.items.empty()) out.push_back(std::move(r));
    }
    Group rest { "More", {}, true };
    for (size_t i = 0; i < all.size(); ++i) if (! used[i]) rest.items.push_back((int) i);
    if (! rest.items.empty()) out.push_back(std::move(rest));
    return out;
}

// Groups that are consecutive runs, given by the name each one starts with.
std::vector<Group> runs(const NameList& all, const std::vector<std::pair<const char*, const char*>>& starts) {
    std::vector<Group> out;
    for (int i = 0; i < (int) all.size(); ++i) {
        for (const auto& s : starts) if (all[(size_t) i] == s.second) out.push_back({ s.first, {}, true });
        if (out.empty()) out.push_back({ "", {}, true });
        out.back().items.push_back(i);
    }
    return out;
}

std::vector<Group> groupsFor(const NameList& n) {
    if (&n == &wavetableNames())
        return runs(n, { { "Analog", "Init Shapes" }, { "Digital", "FM 1-1" }, { "Vocal", "Vowels" }, { "Organic", "Drawbar Organ" }, { "Spectral", "Harmonic Series" } });
    if (&n == &filterNames())
        return resolve(n, { { "Low pass", { "LP 6", "LP 12", "LP 24", "Ladder 12", "Ladder 24", "Diode Acid", "Grit LP" }, true },
                            { "High pass", { "HP 12", "HP 24", "Grit HP" }, true },
                            { "Band / Notch", { "BP 12", "BP 24", "Notch", "Dual Notch", "Peak", "SVF Morph" }, false },
                            { "Comb / Phase", { "Comb +", "Comb -", "Flange", "Phaser 8" }, true },
                            { "Special", { "Vowel", "Talkbox", "Downsample", "Ring Mod" }, false } });
    if (&n == &warpNames())
        return resolve(n, { { "Phase", { "Off", "Sync", "Sync Soft", "Bend +", "Bend -", "Bend +/-", "PWM", "Asym +", "Asym -", "Asym +/-" }, true },
                            { "Shape", { "Flip", "Mirror", "Quantize", "Fold", "Sine Remap" }, true },
                            { "FM from", { "FM A", "FM B", "FM C", "FM Sub", "FM Noise" }, true },
                            { "AM from", { "AM A", "AM B", "AM C" }, true },
                            { "Ring mod from", { "RM A", "RM B", "RM C" }, false } });
    if (&n == &divisionNames()) {
        std::vector<Group> g { { "Straight", {}, true }, { "Dotted", {}, true }, { "Triplet", {}, true } };
        for (int i = 0; i < (int) n.size(); ++i) g[n[(size_t) i].back() == '.' ? 1u : (n[(size_t) i].back() == 'T' ? 2u : 0u)].items.push_back(i);
        return g;
    }
    return {};
}

} // namespace

juce::Component& overlayHost(juce::Component& c) {
    if (auto* l = c.findParentComponentOfClass<Layout>()) return *l;
    return *c.getTopLevelComponent();
}

static juce::PopupMenu::Options optionsFor(juce::Component& target) {
    return juce::PopupMenu::Options().withTargetComponent(target).withDeletionCheck(target).withStandardItemHeight(22);
}
void showMenu(juce::PopupMenu& m, juce::Component& target, int visibleItem) {
    m.setLookAndFeel(&target.getLookAndFeel());
    auto o = optionsFor(target);
    if (visibleItem != 0) o = o.withItemThatMustBeVisible(visibleItem);
    m.showMenuAsync(o);
}
void showMenuAt(juce::PopupMenu& m, juce::Component& target, juce::Rectangle<int> area) {
    m.setLookAndFeel(&target.getLookAndFeel());
    m.showMenuAsync(optionsFor(target).withTargetScreenArea(target.localAreaToGlobal(area)));
}

// ---- text ----
String paramTitle(int p) { return String(paramDef(p).name); }
String valueText(int p, float norm) { return String(formatValue(p, toPlain(p, norm))); }
bool playsOwnTable(Ctx& ctx, int osc) {
    if (ctx.proc.param(P::oscMore(osc, P::OmOwn)).getValue() < 0.5f) return false;
    const auto t = ctx.proc.ownTable(osc); return t != nullptr && t->valid();
}
String tableName(Ctx& ctx, int osc) {
    if (playsOwnTable(ctx, osc)) if (const auto t = ctx.proc.ownTable(osc)) return t->name.empty() ? String("Own table") : String::fromUTF8(t->name.c_str());
    return valueText(P::osc(osc, P::OscTable), ctx.proc.param(P::osc(osc, P::OscTable)).getValue());
}
bool leaveOwnTable(Ctx& ctx, int param) {
    for (int o = 0; o < kNumOsc; ++o) if (param == P::osc(o, P::OscTable) && playsOwnTable(ctx, o)) { ctx.proc.setParamPlain(P::oscMore(o, P::OmOwn), 0); return true; }
    return false;
}
String depthText(float amount, bool bipolar) {
    const int pc = juce::roundToInt(amount * 100);
    if (bipolar) return String::fromUTF8("\xc2\xb1") + String(std::abs(pc)) + (pc < 0 ? " % inv" : " %");
    return (pc >= 0 ? "+" : "-") + String(std::abs(pc)) + " %";
}
String sourceName(Ctx& ctx, int s) {
    const String base(modSourceInfo(s).name);
    if (s < SrcMacro1 || s > SrcMacro8) return base;
    const auto given = ctx.proc.macroName(s - SrcMacro1).trim();
    return given.isEmpty() || given == base ? base : given + " (M" + String(s - SrcMacro1 + 1) + ")";
}
bool isCentred(int p) { const auto& d = paramDef(p); return d.min < 0 && std::abs(d.min + d.max) < 1e-6f; }
bool defaultsToBipolar(int source, int dest) {
    const auto u = paramDef(dest).unit;
    return source >= SrcLfo1 && source <= SrcLfo8 && isCentred(dest) && u != Unit::Db;
}
int routeBetween(Ctx& ctx, int source, int dest) {
    for (const int s : ctx.proc.routesTo(dest)) if (ctx.proc.route(s).source == source) return s;
    return -1;
}

std::optional<float> parseTyped(int p, String t, float currentPlain) {
    t = t.trim().replaceCharacter(',', '.');
    const auto& d = paramDef(p);
    const bool bare = t.isNotEmpty() && t.containsOnly("0123456789.+-") && ! d.choices && d.curve != Curve::Bool;
    if (bare) {
        const float v = t.getFloatValue();
        switch (d.unit) {
            case Unit::Percent: case Unit::Bipolar: t << "%"; break;
            case Unit::Pan: return juce::jlimit(d.min, d.max, v / 50.f);
            case Unit::Sec: if (currentPlain < 1.f) t << "ms"; break;
            case Unit::Hz:  if (d.min >= 20.f && v < d.min && v > 0) t << "khz"; break;
            case Unit::None: case Unit::Db: case Unit::Semi: case Unit::Cents: case Unit::Octave: case Unit::Degrees: case Unit::Ratio: case Unit::Times: break;
        }
    }
    return parseValue(p, t.toStdString());
}

float textWidth(const juce::Font& f, const String& t) { return juce::GlyphArrangement::getStringWidth(f, t); }

void drawFit(juce::Graphics& g, const String& t, Rect r, juce::Font f, juce::Justification j, float minScale) {
    if (t.isEmpty() || r.getWidth() < 2 || ! g.clipRegionIntersects(r.expanded(3.f).getSmallestIntegerContainer())) return;      // laying out text costs more than most drawing
    const float full = juce::GlyphArrangement::getStringWidth(f, t), room = r.getWidth();
    if (full > room) {
        f.setHorizontalScale(juce::jmax(minScale, room / full));
        if (juce::GlyphArrangement::getStringWidth(f, t) > room + 1.f) { g.setFont(f); g.drawText(t, r, j, true); return; }
    }
    // laid out by hand: Graphics::drawText drops the last glyph when a text fits exactly
    juce::GlyphArrangement line;
    line.addLineOfText(f, t, 0, 0);
    line.justifyGlyphs(0, line.getNumGlyphs(), r.getX(), r.getY(), r.getWidth(), r.getHeight(), j);
    line.draw(g);
}

void dragSource(Ctx& ctx, juce::Component& from, int source, const juce::MouseEvent& e) {
    if (source == SrcNone || ! e.mods.isLeftButtonDown() || e.getDistanceFromDragStart() < 4) return;
    auto* dnd = juce::DragAndDropContainer::findParentDragContainerFor(&from);
    if (dnd == nullptr || dnd->isDragAndDropActive()) return;
    ctx.selection.setSource(source);
    // The drag image lives in the unscaled editor, the chip in a zoomed layout.
    const auto* editor = dynamic_cast<juce::Component*>(dnd);
    const float zoom = editor != nullptr ? juce::Component::getApproximateScaleFactorForComponent(&from) / juce::jmax(0.01f, juce::Component::getApproximateScaleFactorForComponent(editor)) : 1.f;
    const Rect chip(0, 0, 66, 22);
    juce::Image img(juce::Image::ARGB, juce::roundToInt(chip.getWidth() * zoom * 2), juce::roundToInt(chip.getHeight() * zoom * 2), true);
    {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(zoom * 2));
        ctx.theme.paintChip(g, chip, modSourceInfo(source).shortName, true, false, 1, 0, ctx.theme.sourceColour(source));
    }
    img.multiplyAllAlphas(0.88f);
    dnd->startDragging(String(ModChip::kDragPrefix) + String(source), &from, juce::ScaledImage(img, 2.0), false, nullptr, &e.source);
}

// ---- menus ----
void addSourceItems(juce::PopupMenu& m, Ctx& ctx, juce::Component& owner, int current, std::function<void(int)> pick, bool withNone) {
    auto add = [&](int s) { m.addItem(item(sourceName(ctx, s), owner, [pick, s] { pick(s); }, s == current, true, s + 1).setColour(ctx.theme.sourceColour(s))); };
    m.addSectionHeader("Envelopes"); for (int s = SrcEnv1; s <= SrcEnv4; ++s) add(s);
    m.addSectionHeader("Step patterns"); for (int s = SrcStep1; s <= SrcStep4; ++s) add(s);
    m.addSectionHeader("Per note"); for (int s : { (int) SrcRandom, (int) SrcAlternate, (int) SrcConstant }) add(s);
    m.addColumnBreak();
    m.addSectionHeader("LFOs"); for (int s = SrcLfo1; s <= SrcLfo8; ++s) add(s);
    m.addColumnBreak();
    m.addSectionHeader("Macros"); for (int s = SrcMacro1; s <= SrcMacro8; ++s) add(s);
    m.addColumnBreak();
    m.addSectionHeader("Playing"); for (int s = SrcVelocity; s <= SrcAftertouch; ++s) add(s);
    if (withNone) { m.addSeparator(); m.addItem(item("None", owner, [pick] { pick(SrcNone); }, current == SrcNone, true, 1)); }
}

void addDestinationItems(juce::PopupMenu& m, Ctx&, juce::Component& owner, int current, std::function<void(int)> pick) {
    struct Section { String name; juce::PopupMenu menu; bool ticked = false; };
    std::vector<Section> sections;
    for (int first = 0; first < kNumParams;) {
        const auto& name = paramDef(first).section;
        int end = first; while (end < kNumParams && paramDef(end).section == name) ++end;
        // "Osc A Cutoff" reads as "Cutoff" inside the "Osc A" submenu
        String prefix(paramDef(first).name);
        for (int i = first; i < end; ++i) {
            const String n(paramDef(i).name);
            while (prefix.isNotEmpty() && ! n.startsWith(prefix)) prefix = prefix.dropLastCharacters(1);
        }
        prefix = prefix.upToLastOccurrenceOf(" ", true, false);
        Section s { String(name), {}, false };
        for (int i = first; i < end; ++i) {
            if (! paramDef(i).modulatable) continue;
            String n = String(paramDef(i).name).substring(prefix.length());
            if (n.isEmpty() || juce::CharacterFunctions::isDigit(n[0])) n = String(paramDef(i).name);
            s.menu.addItem(item(n, owner, [pick, i] { pick(i); }, i == current, true, i + 1));
            s.ticked = s.ticked || i == current;
        }
        if (s.menu.getNumItems() > 0) sections.push_back(std::move(s));
        first = end;
    }
    // Sections that come in numbers fold into one entry.
    auto family = [&](const char* title, const char* start, int strip) {
        juce::PopupMenu sub; bool any = false, ticked = false;
        for (auto& s : sections) if (s.name.startsWith(start)) { sub.addSubMenu(s.name.substring(strip), s.menu, true, juce::Image(), s.ticked); any = true; ticked = ticked || s.ticked; }
        if (any) m.addSubMenu(title, sub, true, juce::Image(), ticked);
    };
    auto single = [&](const char* name, const char* title) {
        for (auto& s : sections) if (s.name == name) m.addSubMenu(title, s.menu, true, juce::Image(), s.ticked);
    };
    for (const char* o : { "Osc A", "Osc B", "Osc C", "Sub", "Noise", "Main Filter" }) single(o, o);
    m.addSeparator();
    family("Envelopes", "Env ", 0); family("LFOs", "LFO ", 0); family("Step patterns", "Steps ", 0); single("Macros", "Macros"); single("Mod Matrix", "Matrix amounts");
    m.addSeparator();
    family("Effects", "FX ", 3); single("Arpeggiator", "Arpeggiator"); single("Global", "Global");
}

void addChoiceItems(juce::PopupMenu& m, juce::Component& owner, int p, int current, std::function<void(int)> pick) {
    const auto* names = paramDef(p).choices;
    if (names == nullptr) return;
    auto add = [&](int i) { m.addItem(item(String((*names)[(size_t) i]), owner, [pick, i] { pick(i); }, i == current, true, i + 1)); };
    const auto groups = groupsFor(*names);
    if (groups.empty()) { for (int i = 0; i < (int) names->size(); ++i) add(i); return; }
    bool first = true;
    for (const auto& g : groups) {
        if (! first && g.newColumn) m.addColumnBreak();
        first = false;
        m.addSectionHeader(g.title);
        for (const int i : g.items) add(i);
    }
}

juce::PopupMenu routeMenu(Ctx& ctx, juce::Component& owner, int slot, std::function<void()> editDepth) {
    const auto shown = ctx.proc.route(slot);
    // The slot may hold something else by the time an item is chosen (preset change while the menu is open).
    auto edit = [&ctx, slot, shown](std::function<void(ModRoute)> f) { return [&ctx, slot, shown, fn = std::move(f)] { if (ctx.proc.route(slot) == shown) fn(shown); }; };
    juce::PopupMenu m;
    if (editDepth) m.addItem(item(String::fromUTF8("Set depth\xe2\x80\xa6"), owner, edit([f = std::move(editDepth)](const ModRoute&) { f(); })));
    m.addItem(item("Invert", owner, edit([&ctx, slot](const ModRoute&) { ctx.proc.setParamPlain(P::amt(slot), -ctx.proc.param(P::amt(slot)).plain()); })));
    m.addItem(item("Bipolar", owner, edit([&ctx, slot](ModRoute r) { r.bipolar = ! r.bipolar; ctx.proc.setRoute(slot, r); }), shown.bipolar));
    juce::PopupMenu aux;
    addSourceItems(aux, ctx, owner, shown.aux, [&ctx, slot, shown](int s) { if (ctx.proc.route(slot) == shown) { auto r = shown; r.aux = s; ctx.proc.setRoute(slot, r); } }, true);
    m.addSubMenu(shown.aux == SrcNone ? String("Scale by") : "Scale by: " + sourceName(ctx, shown.aux), aux, true, juce::Image(), shown.aux != SrcNone);
    m.addSeparator();
    m.addItem(item("Remove", owner, edit([&ctx, slot](const ModRoute&) { ctx.proc.clearRoute(slot); })));
    return m;
}

// ---- bubble ----
Bubble::Bubble(const Theme& t) : theme(t) { setInterceptsMouseClicks(false, false); setAlwaysOnTop(true); }
void Bubble::show(juce::Component& anchor, const String& t, juce::Colour c) {
    auto& host = overlayHost(anchor);
    if (getParentComponent() != &host) host.addChildComponent(this);
    if (t != text || c != colour) { text = t; colour = c; repaint(); }
    const auto lines = juce::StringArray::fromLines(text);
    float w = 0; for (const auto& l : lines) w = juce::jmax(w, textWidth(theme.numberFont(11.5f), l));
    const int width = (int) std::ceil(w) + 24, height = 7 + 14 * lines.size();
    const auto a = host.getLocalArea(&anchor, anchor.getLocalBounds());
    juce::Rectangle<int> r(a.getCentreX() - width / 2, a.getY() - height - 4, width, height);
    if (r.getY() < 2) r.setY(a.getBottom() + 4);
    setBounds(r.constrainedWithin(host.getLocalBounds().reduced(2)));
    setVisible(true);
    toFront(false);
}
void Bubble::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat().reduced(0.5f);
    const float corner = juce::jmin(4.f, theme.corner);
    g.setColour(theme.bg.interpolatedWith(theme.raised, 0.6f)); g.fillRoundedRectangle(r, corner);
    g.setColour(theme.line.brighter(0.25f)); g.drawRoundedRectangle(r, corner, 1);
    g.setColour(colour); g.fillRoundedRectangle(r.getX() + 5, r.getY() + 5, 3, r.getHeight() - 10, 1.5f);
    g.setColour(theme.text); g.setFont(theme.numberFont(11.5f));
    const auto lines = juce::StringArray::fromLines(text);
    for (int i = 0; i < lines.size(); ++i) g.drawText(lines[i], Rect(13, 3.5f + 14.f * (float) i, (float) getWidth() - 16, 14), juce::Justification::centredLeft, false);
}

// ---- inline text entry ----
TextEntry::TextEntry(const Theme& theme, const String& initial, std::function<void(const String&)> c) : commit(std::move(c)) {
    editor.setFont(theme.numberFont(12.5f));
    editor.setText(initial, false);
    editor.setJustification(juce::Justification::centred);
    editor.setSelectAllWhenFocused(true);
    editor.setPopupMenuEnabled(false);
    editor.onReturnKey = [this] { finish(true); };
    editor.onEscapeKey = [this] { finish(false); };
    editor.onFocusLost = [this] { finish(false); };
    addAndMakeVisible(editor);
    setAlwaysOnTop(true);
}
TextEntry::~TextEntry() { finished = true; }
void TextEntry::resized() { editor.setBounds(getLocalBounds()); }
void TextEntry::open(std::unique_ptr<TextEntry>& slot, const Theme& theme, juce::Component& anchor, const String& initial, std::function<void(const String&)> commit) {
    slot = std::make_unique<TextEntry>(theme, initial, std::move(commit));
    slot->slot = &slot;
    auto& host = overlayHost(anchor);
    host.addAndMakeVisible(*slot);
    const auto a = host.getLocalArea(&anchor, anchor.getLocalBounds());
    const int w = juce::jlimit(84, 180, a.getWidth());
    slot->setBounds(a.withSizeKeepingCentre(w, 24).constrainedWithin(host.getLocalBounds().reduced(2)));
    slot->toFront(false);
    if (slot->isShowing()) slot->editor.grabKeyboardFocus();
    slot->editor.selectAll();
}
void TextEntry::finish(bool ok) {
    if (finished) return;
    finished = true;
    const auto text = editor.getText();
    const auto f = std::move(commit);
    juce::MessageManager::callAsync([safe = SafePointer<TextEntry>(this)] { if (safe != nullptr && safe->slot != nullptr) safe->slot->reset(); });
    setVisible(false);
    if (ok && f) f(text);
}

// ---- push button ----
PushButton::PushButton(Ctx& c, Kind k, juce::Colour t) : ctx(c), kind(k), tint(t) {}
void PushButton::set(const String& t, bool a, bool d) {
    if (t == text && a == active && d == dim) return;
    text = t; active = a; dim = d; repaint();
}
void PushButton::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const bool hover = isEnabled() && isMouseOver();
    if (dim || ! isEnabled()) g.beginTransparencyLayer(hover ? 0.85f : 0.5f);
    if (kind == Kind::Choice) ctx.theme.paintChoice(g, r, text, hover, tint);
    else if (kind == Kind::Button) ctx.theme.paintButton(g, r, text, active, hover, tint);
    else {
        const float d = juce::jmin(r.getWidth(), r.getHeight());
        if (hover) { g.setColour(ctx.theme.raised.brighter(0.1f)); g.fillRoundedRectangle(r.reduced(1), juce::jmin(ctx.theme.corner, d * 0.3f)); }
        const float s = juce::jlimit(9.f, 15.f, d * 0.56f);
        paintIcon(g, icon, r.withSizeKeepingCentre(s, s), active ? tint : (hover ? ctx.theme.text : ctx.theme.textDim));
    }
    if (dim || ! isEnabled()) g.endTransparencyLayer();
}
void PushButton::mouseDown(const juce::MouseEvent&) { if (kind == Kind::Choice && isEnabled() && onClick) onClick(); }
void PushButton::mouseUp(const juce::MouseEvent& e) {
    if (kind != Kind::Choice && isEnabled() && getLocalBounds().contains(e.getPosition()) && onClick) { const auto f = onClick; f(); }
}

// ---- text field ----
TextField::TextField(const Theme& t) : theme(t) {
    for (const int id : { juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId, juce::TextEditor::focusedOutlineColourId, juce::TextEditor::shadowColourId })
        editor.setColour(id, juce::Colours::transparentBlack);
    editor.setJustification(juce::Justification::centredLeft);
    editor.setSelectAllWhenFocused(true);
    editor.setPopupMenuEnabled(false);
    addAndMakeVisible(editor);
}
void TextField::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    const float c = juce::jmin(theme.corner, r.getHeight() * 0.4f);
    const bool focus = editor.hasKeyboardFocus(true);
    g.setColour(theme.display); g.fillRoundedRectangle(r, c);
    g.setColour(focus ? theme.accent : theme.line); g.drawRoundedRectangle(r.reduced(0.5f), c, 1);
}

// ---- save form ----
SavePanel::SavePanel(Ctx& c, std::function<void()> done)
    : ctx(c), close(std::move(done)), field(c.theme), name(field.editor), category(c, PushButton::Kind::Choice, c.theme.accent),
      ok(c, PushButton::Kind::Button, c.theme.accent), cancel(c, PushButton::Kind::Button, c.theme.accent) {
    auto& pm = ctx.proc.presets();
    const auto current = pm.currentName();
    if (current != "Init") name.setText(current, false);
    chosen = juce::isPositiveAndBelow(pm.current(), (int) pm.all().size()) ? pm.all()[(size_t) pm.current()].category : String("User");
    if (chosen.isEmpty()) chosen = "User";
    name.setFont(ctx.theme.font(14.f));
    name.setIndents(8, 0);
    name.setTextToShowWhenEmpty("Preset name", ctx.theme.textDim);
    name.setInputRestrictions(60);
    name.onTextChange = [this] { showMessage({}, false); };
    name.onReturnKey = [this] { save(confirming); };
    name.onEscapeKey = [this] { close(); };
    category.set(chosen);
    category.onClick = [this] {
        juce::PopupMenu m;
        for (const auto& n : categoryNames()) m.addItem(item(String(n), *this, [this, n] { chosen = String(n); category.set(chosen); }, String(n) == chosen));
        showMenu(m, category);
    };
    ok.set("Save", true); ok.onClick = [this] { save(confirming); };
    cancel.set("Cancel"); cancel.onClick = [this] { close(); };
    for (juce::Component* x : { (juce::Component*) &field, (juce::Component*) &category, (juce::Component*) &ok, (juce::Component*) &cancel }) addAndMakeVisible(x);
}
void SavePanel::focusName() { if (name.isShowing()) name.grabKeyboardFocus(); }
void SavePanel::showMessage(const String& t, bool offer) {
    if (t == message && offer == confirming) return;
    message = t; confirming = offer;
    ok.setTint(offer ? ctx.theme.warn : ctx.theme.accent);
    ok.set(offer ? "Replace" : "Save", true);
    repaint();
}
void SavePanel::save(bool overwrite) {
    auto& pm = ctx.proc.presets();
    const auto wanted = name.getText().trim();
    const auto r = pm.saveUser(wanted, chosen, overwrite);
    if (r.wasOk()) { close(); return; }
    const bool exists = ! overwrite && PresetManager::userFolder().getChildFile(juce::File::createLegalFileName(wanted) + ".ichor").existsAsFile();
    showMessage(exists ? r.getErrorMessage() + " Replace it?" : r.getErrorMessage(), exists);
}
void SavePanel::paint(juce::Graphics& g) {
    const auto& t = ctx.theme;
    t.paintPanel(g, getLocalBounds().toFloat(), t.accent);
    auto r = getLocalBounds().reduced(16, 12).toFloat();
    g.setColour(t.text); g.setFont(t.font(14.f, Weight::Medium)); g.drawText("Save preset", r.removeFromTop(22), juce::Justification::centredLeft, false);
    g.setColour(t.textDim); g.setFont(t.font(11.f));
    g.drawText("Name", juce::Rectangle<int>(16, 40, 64, 28).toFloat(), juce::Justification::centredLeft, false);
    g.drawText("Category", juce::Rectangle<int>(16, 76, 64, 26).toFloat(), juce::Justification::centredLeft, false);
    if (message.isNotEmpty()) { g.setColour(t.warn); g.setFont(t.font(11.5f)); g.drawFittedText(message, 16, 108, getWidth() - 32, 30, juce::Justification::centredLeft, 2); }
}
void SavePanel::resized() {
    field.setBounds(80, 40, getWidth() - 96, 28);
    category.setBounds(80, 76, juce::jmin(140, getWidth() - 96), 26);
    auto b = getLocalBounds().reduced(16, 14).removeFromBottom(28);
    ok.setBounds(b.removeFromRight(92)); b.removeFromRight(8);
    cancel.setBounds(b.removeFromRight(84));
}

// ---- overlay ----
Overlay::Overlay(const Theme& t, std::unique_ptr<juce::Component> c, juce::Point<int> size, std::function<void()> f)
    : theme(t), content(std::move(c)), preferred(size), close(std::move(f)) {
    addAndMakeVisible(*content);
    setAlwaysOnTop(true);
    setWantsKeyboardFocus(true);
}
void Overlay::open(std::unique_ptr<Overlay>& slot, const Theme& theme, juce::Component& owner, std::unique_ptr<juce::Component> content, juce::Point<int> size) {
    slot = std::make_unique<Overlay>(theme, std::move(content), size, [&slot, safe = SafePointer<juce::Component>(&owner)] { if (safe != nullptr) closeAsync(slot, *safe); });
    auto& host = overlayHost(owner);
    host.addAndMakeVisible(*slot);
    slot->setBounds(host.getLocalBounds());
    slot->toFront(false);
}
void Overlay::closeAsync(std::unique_ptr<Overlay>& slot, juce::Component& owner) {
    juce::MessageManager::callAsync([&slot, safe = SafePointer<juce::Component>(&owner)] { if (safe != nullptr) slot.reset(); });
}
void Overlay::paint(juce::Graphics& g) { g.fillAll(theme.bg.withAlpha(0.74f)); }
void Overlay::resized() {
    content->setBounds(getLocalBounds().withSizeKeepingCentre(juce::jmin(preferred.x, getWidth() - 32), juce::jmin(preferred.y, getHeight() - 32)));
}
void Overlay::mouseUp(const juce::MouseEvent&) { close(); }
bool Overlay::keyPressed(const juce::KeyPress& k) {
    if (k != juce::KeyPress::escapeKey) return false;
    close(); return true;
}

bool behindPanel(const juce::Component& c) {
    for (const juce::Component *p = &c, *parent = c.getParentComponent(); parent != nullptr; p = parent, parent = parent->getParentComponent()) {
        auto* top = parent->getChildComponent(parent->getNumChildComponents() - 1);        // overlays stay in front
        if (top == p || top == nullptr || ! top->isVisible()) continue;
        if (auto* o = dynamic_cast<Overlay*>(top)) return parent->getLocalArea(&o->panel(), o->panel().getLocalBounds()).contains(parent->getLocalArea(&c, c.getLocalBounds()));
    }
    return false;
}

} // namespace ui::detail
