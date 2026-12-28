#include "ControlsDetail.h"
#include <atomic>

namespace ui {

using namespace ichor;
using namespace detail;
using juce::String;
using Rect = juce::Rectangle<float>;

// ================================================================ PresetBar
struct PresetBar::Impl final : private juce::AudioProcessorListener {
    Impl(PresetBar& o)
        : owner(o), prev(o.ctx, PushButton::Kind::IconOnly, o.ctx.theme.accent), next(o.ctx, PushButton::Kind::IconOnly, o.ctx.theme.accent),
          star(o.ctx, PushButton::Kind::IconOnly, o.ctx.theme.env), save(o.ctx, PushButton::Kind::IconOnly, o.ctx.theme.accent),
          init(o.ctx, PushButton::Kind::Button, o.ctx.theme.accent) {
        owner.ctx.proc.addListener(this);
    }
    ~Impl() override { owner.ctx.proc.removeListener(this); }

    // Either can come from the audio thread.
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { touched.store(true, std::memory_order_relaxed); }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override { touched.store(true, std::memory_order_relaxed); }

    void refresh() {
        auto& pm = owner.ctx.proc.presets();
        const int i = pm.current();
        const bool known = juce::isPositiveAndBelow(i, (int) pm.all().size());
        const bool fav = known && pm.isFavourite(i);
        name = pm.currentName();
        category = known ? pm.all()[(size_t) i].category : String();
        edited = pm.isEdited();
        star.setIcon(fav ? Icon::StarFilled : Icon::Star);
        star.set({}, fav);
        star.setEnabled(known);
        owner.repaint();
    }

    PresetBar& owner;
    PushButton prev, next, star, save, init;
    std::unique_ptr<Overlay> overlay;
    std::atomic<bool> touched { false };
    int sinceCheck = 0;
    String name, category; bool edited = false;
    juce::Rectangle<int> field;
};

PresetBar::PresetBar(Ctx& c) : ctx(c), impl(std::make_unique<Impl>(*this)) {
    auto& i = *impl;
    i.prev.setIcon(Icon::Left); i.next.setIcon(Icon::Right); i.save.setIcon(Icon::Save);
    i.prev.setTooltip("Previous preset"); i.next.setTooltip("Next preset"); i.star.setTooltip("Favourite");
    i.save.setTooltip("Save as a user preset"); i.init.setTooltip("Start from the initial patch");
    i.init.set("INIT");
    i.prev.onClick = [this] { ctx.proc.presets().step(-1); };
    i.next.onClick = [this] { ctx.proc.presets().step(1); };
    i.star.onClick = [this] { auto& pm = ctx.proc.presets(); if (const int p = pm.current(); juce::isPositiveAndBelow(p, (int) pm.all().size())) pm.setFavourite(p, ! pm.isFavourite(p)); };
    i.save.onClick = [this] {
        auto panel = std::make_unique<SavePanel>(ctx, [this] { Overlay::closeAsync(impl->overlay, *this); });
        auto* p = panel.get();
        Overlay::open(impl->overlay, ctx.theme, *this, std::move(panel), { SavePanel::kWidth, SavePanel::kHeight });
        p->focusName();
    };
    i.init.onClick = [this] {
        auto& pm = ctx.proc.presets();
        if (! pm.isEdited()) { pm.loadInit(); return; }
        juce::PopupMenu m;
        m.addSectionHeader("Unsaved changes will be lost");
        m.addItem("Load the initial patch", [safe = SafePointer<PresetBar>(this)] { if (safe) safe->ctx.proc.presets().loadInit(); });
        m.addItem("Keep the current sound", [] {});
        showMenu(m, impl->init);
    };
    onBrowse = [this] {
        auto browser = std::make_unique<PresetBrowser>(ctx);
        browser->onClose = [this] { Overlay::closeAsync(impl->overlay, *this); };
        Overlay::open(impl->overlay, ctx.theme, *this, std::move(browser), { 780, 520 });
    };
    for (auto* b : { &i.prev, &i.next, &i.star, &i.save, &i.init }) addAndMakeVisible(b);
    setRepaintsOnMouseActivity(true);
    ctx.proc.presets().addChangeListener(this);
    ctx.clock.add(this);
    i.refresh();
}
PresetBar::~PresetBar() {
    ctx.clock.remove(this);
    ctx.proc.presets().removeChangeListener(this);
}
void PresetBar::changeListenerCallback(juce::ChangeBroadcaster*) { impl->refresh(); }
void PresetBar::frame() {
    // Comparing whole patches is not free, so only after something changed and a few times a second at most.
    if (++impl->sinceCheck < 10 || ! impl->touched.exchange(false, std::memory_order_relaxed)) return;
    impl->sinceCheck = 0;
    if (const bool e = ctx.proc.presets().isEdited(); e != impl->edited) { impl->edited = e; repaint(); }
}
void PresetBar::resized() {
    auto& i = *impl;
    auto r = getLocalBounds();
    const int b = juce::jlimit(16, 26, r.getHeight());
    i.prev.setBounds(r.removeFromLeft(b));
    i.next.setBounds(r.removeFromLeft(b));
    r.removeFromLeft(3);
    const bool wide = r.getWidth() >= 200;
    i.init.setVisible(wide);
    if (wide) { i.init.setBounds(r.removeFromRight(38).withSizeKeepingCentre(38, juce::jmin(22, r.getHeight()))); r.removeFromRight(3); }
    i.save.setBounds(r.removeFromRight(b));
    i.star.setBounds(r.removeFromRight(b));
    r.removeFromRight(3);
    i.field = r;
}
void PresetBar::paint(juce::Graphics& g) {
    const auto& t = ctx.theme;
    const auto f = impl->field.toFloat();
    const bool hover = isMouseOver() && impl->field.contains(getMouseXYRelative());
    g.setColour(hover ? t.display.brighter(0.08f) : t.display); g.fillRoundedRectangle(f, juce::jmin(t.corner, f.getHeight() * 0.4f));
    g.setColour(hover ? t.accent.withAlpha(0.7f) : t.line); g.drawRoundedRectangle(f.reduced(0.5f), juce::jmin(t.corner, f.getHeight() * 0.4f), 1);
    auto in = f.reduced(f.getWidth() > 110 ? 9.f : 6.f, 0);
    if (f.getWidth() > 110) { paintIcon(g, Icon::Down, in.removeFromRight(9).withSizeKeepingCentre(9, 9), hover ? t.text : t.textDim); in.removeFromRight(7); }
    const auto cf = t.font(10.5f);
    if (impl->category.isNotEmpty() && in.getWidth() > 170) {
        const auto tag = in.removeFromRight(textWidth(cf, impl->category) + 2);
        g.setColour(t.textDim); drawFit(g, impl->category, tag, cf, juce::Justification::centredRight);
        in.removeFromRight(8);
    }
    const auto nf = t.font(juce::jlimit(11.f, 14.f, f.getHeight() * 0.5f), Weight::Medium);
    if (impl->edited) {
        // sits right after the name, or at the end of the field when the name is long
        const float w = juce::jmin(textWidth(nf, impl->name), in.getWidth() - 12);
        g.setColour(t.accent); g.fillEllipse(Rect(5.5f, 5.5f).withCentre({ in.getX() + w + 8, in.getCentreY() + 0.5f }));
        in = in.withWidth(w + 1);
    }
    g.setColour(t.text); drawFit(g, impl->name, in, nf, juce::Justification::centredLeft);
}
void PresetBar::mouseUp(const juce::MouseEvent& e) {
    if (! impl->field.contains(e.getPosition()) || ! impl->field.contains(e.getMouseDownPosition())) return;
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu m;
        m.addItem("Reload preset", ctx.proc.presets().current() >= 0, false, [safe = SafePointer<PresetBar>(this)] { if (safe) safe->ctx.proc.presets().load(safe->ctx.proc.presets().current()); });
        m.addItem("Show user presets in Finder", [] { const auto f = PresetManager::userFolder(); f.createDirectory(); f.startAsProcess(); });
        m.addItem("Rescan user presets", [safe = SafePointer<PresetBar>(this)] { if (safe) safe->ctx.proc.presets().rescan(); });
        showMenuAt(m, *this, impl->field);
    }
    else if (onBrowse) onBrowse();
}

// ================================================================ PresetBrowser
struct PresetBrowser::Impl final : public juce::ListBoxModel, public juce::KeyListener {
    enum Filter { All, Favourites, FirstCategory };

    struct Row final : public juce::Component {
        explicit Row(Impl& i) : impl(i) { setRepaintsOnMouseActivity(true); }
        juce::Rectangle<int> starArea() const { return { 4, 0, 24, getHeight() }; }
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override {
            const int p = impl.presetAt(row);
            if (p < 0) return;
            if (starArea().contains(e.getPosition())) { impl.pm().setFavourite(p, ! impl.favourite[(size_t) p]); impl.rebuild(); }
            else impl.audition(row, true);
        }
        void mouseDoubleClick(const juce::MouseEvent& e) override { if (! starArea().contains(e.getPosition())) impl.close(); }
        Impl& impl; int row = -1;
    };

    // Filter names with counts, painted as one component.
    struct Column final : public juce::Component {
        explicit Column(Impl& i) : impl(i) {}
        int rowHeight() const { return juce::jlimit(18, 26, getHeight() / juce::jmax(1, impl.filters.size())); }
        void paint(juce::Graphics& g) override {
            const auto& t = impl.ctx.theme;
            const int h = rowHeight();
            for (int i = 0; i < impl.filters.size(); ++i) {
                const auto r = juce::Rectangle<int>(0, i * h, getWidth(), h).toFloat().reduced(1);
                const bool on = i == impl.filter;
                if (on || i == hover) { g.setColour(on ? t.raised.interpolatedWith(t.accent, 0.22f) : t.raised.withMultipliedAlpha(0.6f)); g.fillRoundedRectangle(r, juce::jmin(4.f, t.corner)); }
                auto in = r.reduced(8, 0);
                g.setColour(t.textDim); g.setFont(t.numberFont(10.f)); g.drawText(String(impl.counts[(size_t) i]), in.removeFromRight(24), juce::Justification::centredRight, false);
                if (i == Favourites) { paintIcon(g, Icon::StarFilled, in.removeFromLeft(11).withSizeKeepingCentre(11, 11), t.env); in.removeFromLeft(5); }
                g.setColour(on ? t.text : t.text.withMultipliedAlpha(0.8f));
                drawFit(g, impl.filters[i], in, t.font(12.f, on ? Weight::Medium : Weight::Regular), juce::Justification::centredLeft);
            }
        }
        void mouseDown(const juce::MouseEvent& e) override { if (const int i = e.y / rowHeight(); juce::isPositiveAndBelow(i, impl.filters.size())) { impl.filter = i; impl.refilter(); repaint(); } }
        void mouseMove(const juce::MouseEvent& e) override { if (const int i = e.y / rowHeight(); i != hover) { hover = i; repaint(); } }
        void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
        Impl& impl; int hover = -1;
    };

    struct Glass final : public juce::Component {
        explicit Glass(const Theme& t) : theme(t) { setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override { paintIcon(g, Icon::Search, getLocalBounds().toFloat(), theme.textDim); }
        const Theme& theme;
    };

    explicit Impl(PresetBrowser& o)
        : owner(o), ctx(o.ctx), searchField(ctx.theme), search(searchField.editor), column(*this), glass(ctx.theme), closeButton(ctx, PushButton::Kind::IconOnly, ctx.theme.accent), saveButton(ctx, PushButton::Kind::Button, ctx.theme.accent),
          favButton(ctx, PushButton::Kind::Button, ctx.theme.env), deleteButton(ctx, PushButton::Kind::Button, ctx.theme.warn), keepButton(ctx, PushButton::Kind::Button, ctx.theme.accent) {
        search.setFont(ctx.theme.font(13.f));
        search.setIndents(26, 0);
        search.setTextToShowWhenEmpty("Search name, category, author, description", ctx.theme.textDim);
        search.onTextChange = [this] { refilter(); };
        search.addKeyListener(this);
        list.setModel(this);
        list.setRowHeight(24);
        list.setWantsKeyboardFocus(false);
        list.getViewport()->setWantsKeyboardFocus(false);
        list.getViewport()->setScrollBarThickness(8);
        list.setOutlineThickness(0);
        list.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        closeButton.setIcon(Icon::Close); closeButton.setTooltip("Close (Return or Escape)");
        closeButton.onClick = [this] { close(); };
        saveButton.set(String::fromUTF8("Save as\xe2\x80\xa6"));
        saveButton.onClick = [this] {
            auto panel = std::make_unique<SavePanel>(ctx, [this] { Overlay::closeAsync(overlay, owner); });
            auto* p = panel.get();
            Overlay::open(overlay, ctx.theme, owner, std::move(panel), { SavePanel::kWidth, SavePanel::kHeight });
            p->focusName();
        };
        favButton.onClick = [this] { if (const int p = pm().current(); valid(p)) { pm().setFavourite(p, ! favourite[(size_t) p]); rebuild(); } };
        deleteButton.onClick = [this] {
            const int p = pm().current();
            if (! valid(p) || pm().all()[(size_t) p].factory) return;
            if (! confirming) { setConfirming(true); return; }
            const int row = rowOf(p);
            if (const auto r = pm().deleteUser(p); r.failed()) { error = r.getErrorMessage(); setConfirming(false); return; }
            setConfirming(false);
            rebuild();
            if (! shown.empty()) audition(juce::jmin(juce::jmax(0, row), (int) shown.size() - 1), false);     // move on to its neighbour
        };
        deleteButton.setTooltip("Move this user preset to the Trash");
        keepButton.set("Keep"); keepButton.onClick = [this] { setConfirming(false); };
        for (juce::Component* c : { (juce::Component*) &searchField, (juce::Component*) &list, (juce::Component*) &column, (juce::Component*) &closeButton,
                                    (juce::Component*) &saveButton, (juce::Component*) &favButton, (juce::Component*) &deleteButton, (juce::Component*) &keepButton, (juce::Component*) &glass })
            owner.addAndMakeVisible(c);
    }
    ~Impl() override { search.removeKeyListener(this); list.setModel(nullptr); }

    PresetManager& pm() const { return ctx.proc.presets(); }
    bool valid(int preset) const { return juce::isPositiveAndBelow(preset, (int) pm().all().size()) && preset < (int) favourite.size(); }
    int presetAt(int row) const { return juce::isPositiveAndBelow(row, (int) shown.size()) && valid(shown[(size_t) row]) ? shown[(size_t) row] : -1; }
    int rowOf(int preset) const { const auto it = std::find(shown.begin(), shown.end(), preset); return it == shown.end() ? -1 : (int) (it - shown.begin()); }
    void close() { if (owner.onClose) { const auto f = owner.onClose; f(); } }

    void setConfirming(bool c) { confirming = c; updateDetail(); }

    // Presets, favourites or the current one changed.
    void rebuild() {
        const auto& all = pm().all();
        text.clear(); favourite.clear();
        juce::StringArray cats;
        for (const auto& n : categoryNames()) if (n != "User") cats.add(String(n));
        for (int i = 0; i < (int) all.size(); ++i) {
            const auto& p = all[(size_t) i];
            text.add((p.name + "\n" + p.category + "\n" + p.author + "\n" + p.description).toLowerCase());
            favourite.push_back(pm().isFavourite(i));
            if (p.category.isNotEmpty() && p.category != "User") cats.addIfNotAlreadyThere(p.category);
        }
        const String selected = juce::isPositiveAndBelow(filter, filters.size()) ? filters[filter] : String();
        filters = { "All", "Favourites" };
        filters.addArray(cats);
        filters.add("User");
        filter = juce::jmax(0, filters.indexOf(selected));
        counts.assign((size_t) filters.size(), 0);
        for (int i = 0; i < (int) all.size(); ++i) for (int f = 0; f < filters.size(); ++f) if (inFilter(i, f)) ++counts[(size_t) f];
        column.repaint();
        refilter();
    }
    bool inFilter(int preset, int f) const {
        const auto& p = pm().all()[(size_t) preset];
        if (f == All) return true;
        if (f == Favourites) return favourite[(size_t) preset];
        if (f == filters.size() - 1) return ! p.factory || p.category == "User";       // "User": everything you saved
        return p.category == filters[f];
    }
    void refilter() {
        const auto words = juce::StringArray::fromTokens(search.getText().toLowerCase(), " ", "\"");
        shown.clear();
        for (int i = 0; i < text.size(); ++i) {
            if (! valid(i) || ! inFilter(i, filter)) continue;
            bool ok = true;
            for (const auto& w : words) ok = ok && (w.isEmpty() || text[i].contains(w));
            if (ok) shown.push_back(i);
        }
        list.updateContent();
        list.repaint();
        showCurrent();
        updateDetail();
        owner.repaint();
    }
    void showCurrent() {
        const int row = rowOf(pm().current());
        if (row != lastRow) { lastRow = row; if (row >= 0) reveal(row); }
    }
    // Leaves the list alone if the row can be seen with some neighbours, else centres it.
    void reveal(int row) {
        auto* v = list.getViewport();
        const int h = list.getRowHeight(), view = v->getHeight(), top = v->getViewPositionY(), y = row * h;
        if (y >= top + 2 * h && y + h <= top + view - 2 * h) return;
        v->setViewPosition(0, juce::jlimit(0, juce::jmax(0, (int) shown.size() * h - view), y + h / 2 - view / 2));
    }
    void audition(int row, bool evenIfCurrent) {
        const int p = presetAt(row);
        if (p < 0) return;
        list.scrollToEnsureRowIsOnscreen(row);
        lastRow = row;
        if (p != pm().current() || (evenIfCurrent && pm().isEdited())) { pm().load(p); setConfirming(false); }
        list.repaint();
        updateDetail();
        owner.repaint();
    }
    void updateDetail() {
        const int p = pm().current();
        const bool known = valid(p), user = known && ! pm().all()[(size_t) p].factory;
        if (! user) confirming = false;
        favButton.setVisible(known && ! confirming);
        if (known) favButton.set(favourite[(size_t) p] ? "Favourite" : "Add favourite", favourite[(size_t) p]);
        deleteButton.setVisible(user);
        deleteButton.set(confirming ? "Move to Trash" : "Delete", confirming);
        keepButton.setVisible(confirming);
        owner.repaint();
    }

    bool handleKey(const juce::KeyPress& k) {
        const int page = juce::jmax(1, list.getNumRowsOnScreen() - 1), n = (int) shown.size();
        const int row = rowOf(pm().current());
        auto go = [&](int to) { if (n > 0) audition(juce::jlimit(0, n - 1, to), false); return true; };
        if (k == juce::KeyPress::downKey) return go(row < 0 ? 0 : row + 1);
        if (k == juce::KeyPress::upKey) return go(row < 0 ? n - 1 : row - 1);
        if (k == juce::KeyPress::pageDownKey) return go(row + page);
        if (k == juce::KeyPress::pageUpKey) return go(row - page);
        if (k == juce::KeyPress::returnKey) { if (owner.onClose) { close(); return true; } return false; }
        if (k == juce::KeyPress::escapeKey) {
            if (confirming) { setConfirming(false); return true; }
            if (search.getText().isNotEmpty()) { search.clear(); refilter(); return true; }
            if (owner.onClose) { close(); return true; }
            return false;
        }
        if (k == juce::KeyPress('f', juce::ModifierKeys::commandModifier, 0)) { search.grabKeyboardFocus(); return true; }
        return false;
    }
    bool keyPressed(const juce::KeyPress& k, juce::Component*) override { return handleKey(k); }

    // ListBoxModel
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow(int row, bool, juce::Component* existing) override {
        auto* r = static_cast<Row*>(existing);
        if (! juce::isPositiveAndBelow(row, getNumRows())) { delete r; return nullptr; }
        if (r == nullptr) r = new Row(*this);
        r->row = row;
        r->repaint();
        return r;
    }

    PresetBrowser& owner; Ctx& ctx;
    juce::StringArray text; std::vector<bool> favourite;       // parallel to PresetManager::all()
    std::vector<int> shown;                                    // rows -> presets
    juce::StringArray filters; std::vector<int> counts; int filter = All;
    int lastRow = -2; bool confirming = false; String error;
    TextField searchField; juce::TextEditor& search; juce::ListBox list; Column column; Glass glass;
    PushButton closeButton, saveButton, favButton, deleteButton, keepButton;
    std::unique_ptr<Overlay> overlay;
    juce::Rectangle<int> detail, listArea; bool side = false;
};

void PresetBrowser::Impl::Row::paint(juce::Graphics& g) {
    const int p = impl.presetAt(row);
    if (p < 0) return;
    const auto& t = impl.ctx.theme;
    const auto& info = impl.pm().all()[(size_t) p];
    const bool current = p == impl.pm().current(), hover = isMouseOver();
    const auto r = getLocalBounds().toFloat().reduced(1, 0.5f);
    if (current || hover) {
        g.setColour(current ? t.accent.withAlpha(0.22f) : t.raised.withMultipliedAlpha(0.7f));
        g.fillRoundedRectangle(r, juce::jmin(4.f, t.corner));
    }
    const bool fav = impl.favourite[(size_t) p];
    if (fav || hover) paintIcon(g, fav ? Icon::StarFilled : Icon::Star, starArea().toFloat().withSizeKeepingCentre(12, 12), fav ? t.env : t.textDim);
    auto in = r.withTrimmedLeft(28).withTrimmedRight(8);
    const auto small = t.font(10.5f);
    if (in.getWidth() > 300) { g.setColour(t.textDim.withMultipliedAlpha(0.85f)); drawFit(g, info.author, in.removeFromRight(110), small, juce::Justification::centredRight); in.removeFromRight(8); }
    if (impl.filter < FirstCategory || impl.filter == impl.filters.size() - 1) { g.setColour(t.textDim); drawFit(g, info.category, in.removeFromRight(46), small, juce::Justification::centredRight); in.removeFromRight(8); }
    g.setColour(current ? t.text : t.text.withMultipliedAlpha(0.88f));
    drawFit(g, info.name, in, t.font(12.5f, current ? Weight::Medium : Weight::Regular), juce::Justification::centredLeft);
}

PresetBrowser::PresetBrowser(Ctx& c) : ctx(c), impl(std::make_unique<Impl>(*this)) {
    setWantsKeyboardFocus(true);
    ctx.proc.presets().addChangeListener(this);
    impl->rebuild();
}
PresetBrowser::~PresetBrowser() { ctx.proc.presets().removeChangeListener(this); }
void PresetBrowser::changeListenerCallback(juce::ChangeBroadcaster*) { impl->rebuild(); }
bool PresetBrowser::keyPressed(const juce::KeyPress& k) { return impl->handleKey(k); }

static void focusSoon(PresetBrowser& b) {
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<PresetBrowser>(&b)] { if (safe != nullptr && safe->isShowing() && ! safe->hasKeyboardFocus(true)) safe->grabKeyboardFocus(); });
}
// Only a pop-up browser takes the keyboard by itself; one that is part of a page waits for a click.
void PresetBrowser::parentHierarchyChanged() { if (onClose && isShowing()) focusSoon(*this); }
void PresetBrowser::visibilityChanged() { if (onClose && isShowing()) focusSoon(*this); }

void PresetBrowser::resized() {
    auto& i = *impl;
    auto r = getLocalBounds().reduced(10);
    auto top = r.removeFromTop(28);
    r.removeFromTop(8);
    i.closeButton.setVisible(onClose != nullptr);
    if (onClose) { i.closeButton.setBounds(top.removeFromRight(28)); top.removeFromRight(4); }
    i.saveButton.setBounds(top.removeFromRight(78)); top.removeFromRight(8);
    i.searchField.setBounds(top);
    i.glass.setBounds(top.withWidth(28).withSizeKeepingCentre(14, 14).translated(1, 0));
    i.side = r.getWidth() >= 600;
    i.detail = i.side ? r.removeFromRight(juce::jlimit(180, 240, r.getWidth() * 3 / 10)) : r.removeFromBottom(juce::jmin(92, r.getHeight() / 3));
    if (i.side) r.removeFromRight(10); else r.removeFromBottom(8);
    i.column.setBounds(r.removeFromLeft(juce::jlimit(104, 140, r.getWidth() / 4)));
    r.removeFromLeft(8);
    i.listArea = r;
    i.list.setBounds(r.reduced(3));

    auto d = i.detail.reduced(12, 10);
    if (i.side) {
        i.deleteButton.setBounds(d.removeFromBottom(24)); d.removeFromBottom(6);
        i.favButton.setBounds(d.removeFromBottom(24));
        i.keepButton.setBounds(i.favButton.getBounds());
    } else {
        auto col = d.removeFromRight(104);
        i.favButton.setBounds(col.removeFromTop(22)); col.removeFromTop(4);
        i.keepButton.setBounds(i.favButton.getBounds());
        i.deleteButton.setBounds(col.removeFromTop(22));
    }
    impl->lastRow = -2;
    impl->showCurrent();
}

void PresetBrowser::paint(juce::Graphics& g) {
    auto& i = *impl;
    const auto& t = ctx.theme;
    t.paintPanel(g, getLocalBounds().toFloat(), t.accent);
    g.setColour(t.display.withMultipliedAlpha(0.6f));
    g.fillRoundedRectangle(i.listArea.toFloat(), t.corner);
    g.fillRoundedRectangle(i.detail.toFloat(), t.corner);

    if (i.shown.empty()) {
        g.setColour(t.textDim); g.setFont(t.font(12.f));
        g.drawFittedText(i.search.getText().isNotEmpty() ? "Nothing matches \"" + i.search.getText() + "\"" : (i.filter == Impl::Favourites ? String("Click a star to collect favourites here") : String("No presets here yet")),
                         i.list.getBounds().reduced(20), juce::Justification::centred, 3);
    }

    auto d = i.detail.reduced(12, 10);
    if (i.side) d.removeFromBottom(i.deleteButton.isVisible() ? 60 : 30); else d.removeFromRight(114);
    auto line = [&d](int h) { return d.removeFromTop(h).toFloat(); };
    const int p = i.pm().current();
    g.setColour(t.text);
    drawFit(g, i.pm().currentName(), line(20), t.font(15.f, Weight::Medium), juce::Justification::centredLeft);
    if (! i.valid(p)) return;
    const auto& info = i.pm().all()[(size_t) p];
    g.setColour(t.textDim);
    drawFit(g, info.category + (info.author.isNotEmpty() ? "  /  " + info.author : String()), line(17), t.font(11.f), juce::Justification::centredLeft);
    d.removeFromTop(i.side ? 8 : 2);
    const String body = i.confirming ? "Move \"" + info.name + "\" to the Trash?" : (i.error.isNotEmpty() ? i.error : info.description);
    juce::AttributedString s;
    s.append(body, t.font(12.f), i.confirming || i.error.isNotEmpty() ? t.warn.brighter(0.2f) : t.text.withMultipliedAlpha(0.85f));
    s.setWordWrap(juce::AttributedString::byWord);
    s.setLineSpacing(2);
    const juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(d);
    s.draw(g, d.toFloat());
}

} // namespace ui
