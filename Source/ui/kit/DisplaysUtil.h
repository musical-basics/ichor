// Private helpers shared by the Displays*.cpp files. Not part of the kit's API.
#pragma once
#include "Displays.h"
#include <complex>

#if JUCE_CLANG
 #pragma clang diagnostic ignored "-Wfloat-equal"      // exact comparison is what change detection needs
 #pragma clang diagnostic ignored "-Wswitch-enum"
#endif

namespace ui::detail { bool behindPanel(const juce::Component&); }

namespace ui::disp {

using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;
using juce::Colour;
using juce::Graphics;
using juce::jlimit;
using juce::jmax;
using juce::jmin;
using juce::Path;
using juce::String;

inline Colour mix(Colour a, Colour b, float t) { return a.interpolatedWith(b, jlimit(0.f, 1.f, t)); }
// Clamp whose limits come from the widget's size: meets in the middle when there is no room between them.
inline float within(float lo, float hi, float v) { return hi < lo ? 0.5f * (lo + hi) : jlimit(lo, hi, v); }
inline float line(const Theme& t, float w) { return w * jlimit(0.7f, 2.f, t.stroke); }
inline juce::PathStrokeType pen(float w) { return { w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded }; }
// For translucent lines: macOS strokes long paths in pieces, and the colour doubles to a dot where two pieces meet. One filled outline has no seams.
inline void strokeSheer(Graphics& g, const Path& p, float w) { Path outline; pen(w).createStrokedPath(outline, p, {}, 2.f); g.fillPath(outline); }
inline void dot(Graphics& g, Pt c, float r) { g.fillEllipse(c.x - r, c.y - r, 2 * r, 2 * r); }
inline void ring(Graphics& g, Pt c, float r, float w) { g.drawEllipse(c.x - r, c.y - r, 2 * r, 2 * r, w); }

// Colour of a graph whose section is switched off.
inline Colour dimmed(const Theme& t, Colour c) { return mix(mix(c, t.textDim, 0.6f), t.display, 0.5f); }

// True while the component is on the current page and not hidden behind the preset browser. Ignores the editor's own flag, which is off in offline screenshots.
inline bool onPage(const juce::Component& c) {
    if (c.getWidth() < 4 || c.getHeight() < 4) return false;
    for (const juce::Component* p = &c; p->getParentComponent() != nullptr; p = p->getParentComponent()) if (! p->isVisible()) return false;
    return ! detail::behindPanel(c);
}

// Collapsed layouts can give a graph next to no room; then only its background is drawn.
inline bool tooSmall(Graphics& g, const Theme& t, Rect all) {
    if (all.getWidth() >= 24.f && all.getHeight() >= 24.f) return false;
    if (! all.isEmpty()) t.paintDisplay(g, all);
    return true;
}
// A plot area that is never empty, so positions can always be divided by its size.
inline Rect plotIn(Rect all, float left, float top, float right, float bottom) {
    return { all.getX() + left, all.getY() + top, jmax(8.f, all.getWidth() - left - right), jmax(8.f, all.getHeight() - top - bottom) };
}

// Paints the themed background and clips everything after it to the display's rounded shape.
class Screen {
public:
    Screen(Graphics& gr, const Theme& t, Rect all) : state(gr) {
        t.paintDisplay(gr, all);
        const auto in = all.reduced(1.f);
        if (t.corner < 1.f) gr.reduceClipRegion(in.getSmallestIntegerContainer());
        else { Path p; p.addRoundedRectangle(in, jmin(t.corner, 0.5f * jmin(in.getWidth(), in.getHeight()))); gr.reduceClipRegion(p); }
    }
private:
    Graphics::ScopedSaveState state;
};

// ---- parameters ----
inline const ichor::Engine::Telemetry& telemetry(Ctx& c) { return c.proc.synth().ui; }
inline float baseNorm(Ctx& c, int i) { return c.proc.synth().getParamNorm(i); }
inline float liveNorm(Ctx& c, int i) { return jlimit(0.f, 1.f, baseNorm(c, i) + telemetry(c).modOffset[(size_t) i].load(std::memory_order_relaxed)); }
inline float basePlain(Ctx& c, int i) { return ichor::toPlain(i, baseNorm(c, i)); }
inline float livePlain(Ctx& c, int i) { return ichor::toPlain(i, liveNorm(c, i)); }
inline bool isOn(Ctx& c, int i) { return basePlain(c, i) >= 0.5f; }
inline String valueText(Ctx& c, int i) { return String::fromUTF8(ichor::formatValue(i, basePlain(c, i)).c_str()); }

// One host gesture on one parameter. Ends itself if the widget disappears mid-drag.
class Gesture {
public:
    Gesture() = default;
    ~Gesture() { end(); }
    void begin(IchorParam& p) { if (param == &p) return; end(); param = &p; p.beginChangeGesture(); }
    void set(float norm) { norm = jlimit(0.f, 1.f, norm); if (param != nullptr && norm != param->getValue()) param->setValueNotifyingHost(norm); }
    void end() { if (auto* p = std::exchange(param, nullptr)) p->endChangeGesture(); }
    bool active() const { return param != nullptr; }
private:
    IchorParam* param = nullptr;
    JUCE_DECLARE_NON_COPYABLE(Gesture)
};
inline void setOnce(Ctx& c, int i, float norm) { Gesture g; g.begin(c.proc.param(i)); g.set(norm); }
inline void resetParam(Ctx& c, int i) { setOnce(c, i, ichor::defaultNorm(i)); }
inline float fine(const juce::MouseEvent& e) { return e.mods.isShiftDown() ? 0.12f : 1.f; }
float wheelStep(const juce::MouseEvent&, const juce::MouseWheelDetails&);      // normalised change for one wheel event

// ---- drawing ----
// Value bubble while dragging: next to the point, or in the far top corner of graphs too small to spare the room.
void paintReadout(Graphics&, const Theme&, const String& text, Pt at, Rect bounds);
void paintHandle(Graphics&, const Theme&, Pt, float radius, Colour, bool hot);

// Where a component's coordinates land on the physical pixel grid. CoreGraphics copies an image that sits exactly on the
// grid about ten times faster than it draws a gradient or a shifted image, so everything cached here is kept on the grid.
struct PixelGrid {
    PixelGrid(Graphics&, const juce::Component&);
    Pt snap(Pt p) const { return { (std::floor(origin.x + p.x * scale + 0.01f) - origin.x) / scale, (std::floor(origin.y + p.y * scale + 0.01f) - origin.y) / scale }; }
    juce::AffineTransform place(Pt snapped) const { return juce::AffineTransform::scale(1.f / scale).translated(snapped.x, snapped.y); }
    float scale = 1; Pt origin;                                               // origin in physical pixels
};

// Vertical gradient fills from cached images. Shared by every graph in the process through SharedResourcePointer; message thread only.
class Shades {
public:
    struct Ramp { Colour top, middle, bottom; float y0, y1; };                 // middle sits halfway
    static Ramp ramp(Colour top, float y0, Colour bottom, float y1) { return { top, mix(top, bottom, 0.5f), bottom, y0, y1 }; }
    void fill(Graphics&, const juce::Component&, const Path&, const Ramp&);
private:
    struct Entry { uint32_t a, m, b; int w, h; uint32_t used; juce::Image image; };
    std::vector<Entry> entries; uint32_t clock = 0;
};
using SharedShades = juce::SharedResourcePointer<Shades>;

constexpr float kLowHz = 20.f, kHighHz = 20000.f;
inline float hzToX(float hz, Rect r) { return r.getX() + r.getWidth() * std::log(hz / kLowHz) / std::log(kHighHz / kLowHz); }
inline float xToHz(float x, Rect r) { return kLowHz * std::pow(kHighHz / kLowHz, (x - r.getX()) / r.getWidth()); }
void paintFrequencyGrid(Graphics&, const Theme&, Rect plot);

// ---- live output spectrum: log-spaced columns, fast rise, slow fall ----
class Spectrum {
public:
    static constexpr int kColumns = 200;
    // Reads the newest audio. Returns true when the picture has changed.
    bool update(const ichor::Engine::Telemetry&, double sampleRate);
    // Outline from left to right; levels are drawn with a 3 dB/octave tilt so a balanced mix looks level.
    Path outline(Rect plot, float topDb, float bottomDb) const;
private:
    static constexpr int kOrder = 12, kSize = 1 << kOrder;
    static constexpr float kFloor = -120.f;
    std::array<float, kColumns> level = filled();
    std::vector<std::complex<float>> bins;
    uint32_t lastWrite = 0;
    bool quiet = true;
    static std::array<float, kColumns> filled() { std::array<float, kColumns> a; a.fill(kFloor); return a; }
};

} // namespace ui::disp
