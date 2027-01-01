// WHERE the sound changes. From left to right the sound is a stream of light: at every point its cross-section is the measured
// spectrum of the tap there, low at the bottom, high at the top. Everything travels at one speed, so a column shows what its tap
// had (x - spring) / speed ago, and whatever stands above or in it (thread, gate, envelope) is shown at that same moment.
#include "River.h"
#include "dsp/Filter.h"
#include "ui/kit/ControlsDetail.h"
#include "ui/kit/DisplaysUtil.h"
#include <map>

namespace ui::viz {
namespace {

using namespace ichor;
using juce::Colour;
using juce::Graphics;
using juce::jlimit;
using juce::jmax;
using juce::jmin;
using juce::String;
using Rect = juce::Rectangle<float>;
using Pt = juce::Point<float>;

constexpr size_t z(int i) { return (size_t) i; }
constexpr size_t z(int64_t i) { return (size_t) i; }

constexpr double kStep = 1.0 / 75;                                   // one spectrum of the history: 12 px of stream
constexpr int kKept = 128;                                           // spectra kept, 1.7 s; the whole river is about one second long
constexpr int kFine = 4, kMoments = kKept * kFine;                   // modulation is kept four times as fine
constexpr int kSprings = kNumOsc + 3;                                // A, B, C, sub, noise, strike
constexpr float kCrisp = 0.7f;
constexpr float kDb = 66.f;                                          // glow() 0..1 covers this many dB

struct Ink { float r = 0, g = 0, b = 0; };
Ink ink(Colour c, float k = 1.f) { return { (float) c.getRed() * k, (float) c.getGreen() * k, (float) c.getBlue() * k }; }
float smooth(float t) { t = jlimit(0.f, 1.f, t); return t * t * (3 - 2 * t); }

// Opaque pixels, drawn into directly: thousands of short translucent paths would cost ten times as much.
struct Canvas {
    uint32_t* px = nullptr; int w = 0, h = 0; float s = 1;
    void dab(int x, int y, const Ink& c, float a) const {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.003f) return;
        a = jmin(1.f, a);
        uint32_t& p = px[z(y) * z(w) + z(x)];
        const float r = (float) ((p >> 16) & 255), g = (float) ((p >> 8) & 255), b = (float) (p & 255);
        p = 0xff000000u | (uint32_t) (r + (c.r - r) * a + 0.5f) << 16 | (uint32_t) (g + (c.g - g) * a + 0.5f) << 8 | (uint32_t) (b + (c.b - b) * a + 0.5f);
    }
    // A line y = f(x) or x = f(y). All arguments are in picture units; f and alpha take them too.
    template <class F, class A> void along(float x0, float x1, float width, const Ink& c, F&& f, A&& alpha) const {
        const float half = width * s * 0.5f; const int from = (int) std::ceil(x0 * s - 0.5f), to = (int) std::floor(x1 * s - 0.5f);
        float a = f((float) from / s) * s;
        for (int x = from; x <= to; ++x) {
            const float b = f((float) (x + 1) / s) * s, lo = jmin(a, b) - half, hi = jmax(a, b) + half, k = alpha(((float) x + 0.5f) / s);
            if (k > 0.003f) for (int y = (int) std::floor(lo); (float) y < hi; ++y) dab(x, y, c, k * (jmin(hi, (float) y + 1) - jmax(lo, (float) y)));
            a = b;
        }
    }
    template <class F, class A> void down(float y0, float y1, float width, const Ink& c, F&& f, A&& alpha) const {
        const float half = width * s * 0.5f; const int from = (int) std::ceil(y0 * s - 0.5f), to = (int) std::floor(y1 * s - 0.5f);
        float a = f((float) from / s) * s;
        for (int y = from; y <= to; ++y) {
            const float b = f((float) (y + 1) / s) * s, lo = jmin(a, b) - half, hi = jmax(a, b) + half, k = alpha(((float) y + 0.5f) / s);
            if (k > 0.003f) for (int x = (int) std::floor(lo); (float) x < hi; ++x) dab(x, y, c, k * (jmin(hi, (float) x + 1) - jmax(lo, (float) x)));
            a = b;
        }
    }
    void block(float x0, float y0, float x1, float y1, const Ink& c, float a) const {
        x0 *= s; x1 *= s; y0 *= s; y1 *= s;
        for (int y = (int) std::floor(y0); (float) y < y1; ++y) for (int x = (int) std::floor(x0); (float) x < x1; ++x)
            dab(x, y, c, a * (jmin(x1, (float) x + 1) - jmax(x0, (float) x)) * (jmin(y1, (float) y + 1) - jmax(y0, (float) y)));
    }
    void spot(Pt at, float radius, const Ink& c, float a) const {
        const float cx = at.x * s, cy = at.y * s, r = radius * s;
        for (int y = (int) (cy - r - 1); (float) y < cy + r + 1; ++y) for (int x = (int) (cx - r - 1); (float) x < cx + r + 1; ++x)
            dab(x, y, c, a * jlimit(0.f, 1.f, r + 0.5f - std::hypot((float) x + 0.5f - cx, (float) y + 0.5f - cy)));
    }
};

const char* fxShort(int u) {
    static constexpr const char* n[P::kNumFx] { "Hyper", "Distort", "Flanger", "Phaser", "Chorus", "Delay", "Comp", "Reverb", "EQ", "Filter", "Crush", "Trem", "Shift", "Utility", "Distort 2", "Filter 2", "Disperse", "Mouth", "Grinder" };
    return n[u];
}

class River final : public Visual, public RiverMap {
public:
    River(Ctx& c, Watch& w) : Visual(c, w) {
        light.assign(z(kNumTaps * kKept * kBands), 0.f); share.assign(z(kMixes * kKept * kSprings * kBands), 0.f); tint.assign(z(kMixes * kKept * 3 * kBands), 0.f);
        moments.resize(z(kMoments));
        for (int i = 0; i < 512; ++i) { const float part = 1.f / (1.f + std::exp2((float) i / -1024.f * kDb * 0.33219281f)); together[z(i)] = { part, -3.0103f / kDb * std::log2(part) }; }
        for (int i = 0; i < 1024; ++i) {
            const float g = (float) i / 1023.f;
            body[z(i)] = jmin(1.f, 1.28f * std::pow(g, 1.42f)); hot[z(i)] = 0.8f * smooth((g - 0.6f) / 0.5f);
        }
    }

    // ---------------------------------------------------------------- for the tests
    std::vector<Place> places() const override {
        std::vector<Place> v;
        for (const auto& s : stations) v.push_back({ s.name.isNotEmpty() ? s.name : s.type, s.in, s.out, s.x, s.left, s.right, s.top, s.bottom });
        return v;
    }
    Rect water(int tap) const override {
        Rect best;
        for (const auto& r : ribbons) {
            float from = r.x0; int now = r.tap;
            auto stretch = [&](float to) {
                if (now == tap) for (size_t i = 0; i + 1 < r.course.size(); ++i) {
                    const auto& a = r.course[i]; const auto& b = r.course[i + 1];
                    if (std::abs(a.top - b.top) + std::abs(a.bottom - b.bottom) > 0.5f) continue;
                    const float l = jmax(from, a.x), e = jmin(to, b.x);
                    if (e - l > best.getWidth()) best = { l, a.top, e - l, a.bottom - a.top };
                }
            };
            for (const int i : r.stations) { const auto& s = stations[z(i)]; stretch(s.left); from = s.right; now = s.out; }
            stretch(r.x1);
        }
        return best;
    }
    float spring() const override { return kX0; }

    // ---------------------------------------------------------------- every frame
    void structureChanged() override { key.clear(); }
    void shown(bool on) override { mouse = { -1, -1 }; if (on) { behind = 0; still = 0; drain(); key.clear(); } }

    void advance() override {
        if (auto now = wanted(); now != key) { key = std::move(now); lay(); }
        watchHands();
        if (follow() || lively > 0) {
            for (auto& s : stations) shape(s);
            catchWaves();
            fresh = false; repaint(stage());
        }
        else for (auto& s : stations) if (s.kind == KFilter && shape(s)) { fresh = false; repaint(stage()); }      // a knob turned in silence
        caption();
    }

    void mouseMove(const juce::MouseEvent& e) override { sync(); point(e.position); }
    void mouseEnter(const juce::MouseEvent& e) override { sync(); point(e.position); }
    void mouseExit(const juce::MouseEvent&) override { sync(); point({ -1, -1 }); }
    void mouseDown(const juce::MouseEvent& e) override { sync(); point(e.position); if (const int p = editOf(focus); p != kNoParam && onEdit) onEdit(p); }

private:
    enum Mix { MixFilter, MixMain, MixDirect, MixOut, kMixes };
    enum Kind { KFilter, KAmp, KEffect, KVolume };
    static constexpr float kX0 = 112.f, kX1 = 942.f;

    struct Bend { float x, top, bottom; };
    struct Ribbon { int tap, mix; std::vector<Bend> course; std::vector<int> stations; float x0, x1; int into = 0; };      // mix: Mix, or kMixes + spring; into: the Mix it ends in
    struct Station {
        Kind kind; int index; String name, type; int in, out;                                               // index: 0..2 oscillator filters, 3 the main one; an effect; amp: 0 main, 1 direct
        float x = 0, left = 0, right = 0, top = 0, bottom = 0, perDb = 1;
        std::array<float, kBands> lean {};                                                                    // dB it adds at each band, as drawn
        FilterParams drawn; bool known = false; float gain = 0;
        Station(Kind k, int i, const String& n, const String& t, int from, int to) : kind(k), index(i), name(n), type(t), in(from), out(to) {}
    };
    struct Spring { int id, route; String name, type; float top = 0, bottom = 0; };
    struct Moment { std::array<float, kNumSources> src {}, fxSrc {}; std::array<float, kNumModSlots> pull {}; std::array<FilterParams, 4> filter; float gain = 0; bool sounding = false; };
    struct Drop { int station, spring, onto; std::vector<int> slots; float offset = 0; };                   // where a thread ends: a gate, a spring, or the thread of another source
    struct Lane { int source; std::vector<Drop> drops; float y = 0, end = 0; bool global = false; };
    struct Focus { enum Kind { None, Spring, Station, Thread, Water } kind = None; int index = 0; bool operator==(const Focus&) const = default; };      // Thread: a ModSource. Water: a ribbon
    struct Hand { float value = 0; int left = 0; bool known = false; };                                     // left: frames its thread still shows
    struct Wave { std::array<float, 97> v {}; float size = 0; double at = 0; };

    // ---- what is on ----
    static int tapBefore(int s) { return s < kNumOsc ? TapOsc + s : (int) TapSub + s - kNumOsc; }
    static int tapAfterOwn(int s) { return s < kNumOsc ? TapOscOut + s : tapBefore(s); }
    static int ofRest(int s, int ofSub, int ofNoise, int ofStrike) { return s == kNumOsc ? P::sub(ofSub) : (s == kNumOsc + 1 ? P::noise(ofNoise) : P::strike(ofStrike)); }      // the springs that are no oscillators
    bool springOn(int s) const { return isOn(s < kNumOsc ? P::osc(s, P::OscOn) : ofRest(s, P::SubOn, P::NoiOn, P::StrOn)); }
    int routeOf(int s) const { return asInt(ctx.proc.param(s < kNumOsc ? P::osc(s, P::OscRoute) : ofRest(s, P::SubRoute, P::NoiRoute, P::StrRoute)).plain()); }
    Colour springColour(int s) const { return s < kNumOsc ? ctx.theme.osc[z(s)] : (s == kNumOsc ? ctx.theme.sub : (s == kNumOsc + 1 ? ctx.theme.noise : ctx.theme.accent)); }
    String choice(int p) const { return detail::valueText(p, ctx.proc.param(p).getValue()); }

    std::vector<int> wanted() const {                                 // everything the course depends on
        std::vector<int> v;
        for (int s = 0; s < kSprings; ++s) { v.push_back(springOn(s)); v.push_back(routeOf(s)); }
        for (int i = 0; i < kNumOsc; ++i) { v.push_back(isOn(P::osc(i, P::OscFiltOn))); v.push_back(asInt(ctx.proc.param(P::osc(i, P::OscFiltType)).plain())); v.push_back(detail::playsOwnTable(ctx, i) ? -1 : asInt(ctx.proc.param(P::osc(i, P::OscTable)).plain())); }
        for (int p : { P::sub(P::SubShape), P::noise(P::NoiType), P::strike(P::StrType), P::filt(P::FltOn), P::filt(P::FltType) }) v.push_back(asInt(ctx.proc.param(p).plain()));
        for (int u : ctx.proc.fxOrder()) v.push_back(isOn(P::fx(u, P::FxOn)) ? u : -1);
        v.push_back(getWidth()); v.push_back(getHeight());
        return v;
    }

    // ---------------------------------------------------------------- the course
    void lay() {
        const auto fx = activeFx();
        const bool gate = isOn(P::filt(P::FltOn));
        springs.clear(); stations.clear(); ribbons.clear();
        int nFilter = 0, nFx = 0, nDirect = 0, own = 0;
        for (int route = RouteFilter; route <= RouteDirect; ++route) for (int s = 0; s < kSprings; ++s) {
            if (! springOn(s) || routeOf(s) != route) continue;
            (route == RouteFilter ? nFilter : (route == RouteFx ? nFx : nDirect))++;
            own += s < kNumOsc && isOn(P::osc(s, P::OscFiltOn));
            springs.push_back({ s, route, s < kNumOsc ? "Osc " + String::charToString((juce::juce_wchar) ('A' + s)) : (s == kNumOsc ? "Sub" : (s == kNumOsc + 1 ? "Noise" : "Strike")),
                                s < kNumOsc ? detail::tableName(ctx, s) : choice(ofRest(s, P::SubShape, P::NoiType, P::StrType)) });
        }
        const int n = (int) springs.size(), nf = (int) fx.size();
        const bool mainGate = gate && nFilter > 0, main = nFilter + nFx > 0 || nf > 0 || n == 0, direct = nDirect > 0;

        chooseLanes();
        const float top = kTop + lanesHeight + 18.f, bottom = (float) stage().getHeight() - 32.f, room = bottom - top, mid = (top + bottom) * 0.5f;

        // widths from left to right: least, wanted, and how much of what is left over each takes
        struct Slot { float least, want, grow; float w = 0; };
        enum { Run, Own, AfterOwn, Join, Before, Gate, After, Meet, FxRun, Fx, Tail, Leave, Out, kSlots };
        std::array<Slot, kSlots> a {};
        a[Run] = { 40, 84, 1.f };
        if (own > 0) { a[Own] = { 26.f + 12.f * (float) (own - 1), 46.f + 14.f * (float) (own - 1), 0.1f }; a[AfterOwn] = { 12, 30, 0.4f }; }
        if (mainGate) { a[Join] = { 46, 84, 0.3f }; a[Before] = { 8, 26, 0.4f }; a[Gate] = { 34, 58, 0.15f }; a[After] = { 14, 46, 0.8f }; }
        a[Meet] = { 46, 84, 0.3f };
        a[FxRun] = { 18, 56, 1.f };
        a[Fx] = { 30.f * (float) nf, 74.f * (float) nf, 0.45f * (float) nf };
        if (nf > 0) a[Tail] = { 10, 24, 0.1f };
        if (direct) a[Leave] = { 40, 76, 0.2f };
        a[Out] = { 44, 72, 0.4f };
        float fixed = 0; for (int i = 0; i < kSlots; ++i) if (i != Fx) fixed += a[z(i)].least;
        a[Fx].least = jmin(a[Fx].least, kX1 - kX0 - fixed);              // all nineteen effects at once: they move closer together rather than out of the picture
        float least = 0, want = 0, grow = 0; for (const auto& s : a) { least += s.least; want += s.want; grow += s.grow; }
        const float all = kX1 - kX0;
        for (auto& s : a) s.w = want <= all ? s.want + (all - want) * s.grow / grow : s.least + (s.want - s.least) * jlimit(0.f, 1.f, (all - least) / (want - least));
        std::array<float, kSlots + 1> x {}; x[0] = kX0; for (int i = 0; i < kSlots; ++i) x[z(i + 1)] = x[z(i)] + a[z(i)].w;

        // heights: at the springs, past the main gate, and after the amp
        const float gap1 = own > 0 ? 20.f : 14.f, h1 = n > 0 ? jmin(118.f, (room - gap1 * (float) (n - 1)) / (float) n) : 0.f;
        float y = mid - 0.5f * (h1 * (float) n + gap1 * (float) (n - 1));
        for (auto& s : springs) { s.top = y; s.bottom = y + h1; y += h1 + gap1; }
        constexpr float kSide = 42.f, kNames = 36.f;
        const Bend mainSpan { 0, top, main && direct ? bottom - kSide - kNames : bottom }, directSpan { 0, main ? bottom - kSide : top, bottom }, outSpan { 0, top, bottom };
        const int others = mainGate ? nFx + nDirect : 0;
        const float gap2 = 20.f, ho = others > 0 ? jlimit(18.f, h1, (room * 0.52f - gap2 * (float) others) / (float) others) : 0.f;
        const Bend filterSpan { 0, top, others > 0 ? bottom - (float) others * (ho + gap2) : (direct ? mainSpan.bottom : bottom) };

        const float amp = x[Meet + 1], volume = x[Out], leave = x[Leave];
        auto at = [](float px, const Bend& b) { return Bend { px, b.top, b.bottom }; };
        int gated = 0, other = 0;
        for (const auto& s : springs) {
            Ribbon r { s.id < kNumOsc && isOn(P::osc(s.id, P::OscFiltOn)) ? tapBefore(s.id) : tapAfterOwn(s.id), kMixes + s.id, {}, {}, kX0, amp, 0 };
            const Bend lane { 0, s.top, s.bottom };
            r.course.push_back(at(kX0, lane));
            if (s.id < kNumOsc && isOn(P::osc(s.id, P::OscFiltOn))) {
                Station f(KFilter, s.id, {}, choice(P::osc(s.id, P::OscFiltType)), tapBefore(s.id), tapAfterOwn(s.id));
                const float wide = a[Own].w - (own > 1 ? jmin(14.f, a[Own].w * 0.25f) * (float) (own - 1) : 0.f), aside = own > 1 ? (a[Own].w - wide) / (float) (own - 1) : 0.f;
                place(f, x[Own] + aside * (float) gated++, wide, s.top, s.bottom);
                r.stations.push_back((int) stations.size()); stations.push_back(f);
            }
            if (mainGate) {
                r.course.push_back(at(x[Join], lane));
                if (s.route == RouteFilter) { r.course.push_back(at(x[Join + 1], filterSpan)); r.x1 = x[Join + 1]; r.into = MixFilter; ribbons.push_back(std::move(r)); continue; }
                const float t = filterSpan.bottom + gap2 + (ho + gap2) * (float) other++;
                r.course.push_back({ x[Join + 1], t, t + ho });
            }
            r.course.push_back({ x[Meet], r.course.back().top, r.course.back().bottom });
            r.course.push_back(at(amp, s.route == RouteDirect ? directSpan : mainSpan)); r.into = s.route == RouteDirect ? MixDirect : MixMain;
            ribbons.push_back(std::move(r));
        }
        if (mainGate) {
            Ribbon r { TapMainIn, MixFilter, { at(x[Join + 1], filterSpan), at(x[Meet], filterSpan), at(amp, mainSpan) }, {}, x[Join + 1], amp, 0 };
            Station f(KFilter, 3, "Main filter", choice(P::filt(P::FltType)), TapMainIn, TapMainOut);
            place(f, x[Gate], a[Gate].w, filterSpan.top, filterSpan.bottom);
            r.stations.push_back((int) stations.size()); stations.push_back(f);
            ribbons.push_back(std::move(r));
        }
        if (main) {
            Station s(KAmp, 0, "Amp", {}, mainGate ? (int) TapMainOut : (int) TapMainIn, TapFxIn);
            s.x = amp; s.left = amp - 7; s.right = amp + 7; s.top = mainSpan.top; s.bottom = mainSpan.bottom; stations.push_back(s);
            Ribbon r { TapFxIn, MixMain, { at(amp, mainSpan) }, {}, amp, volume, 0 };
            const float pitch = nf > 0 ? a[Fx].w / (float) nf : 0.f;
            int before = TapFxIn;
            for (int i = 0; i < nf; ++i) {
                Station e(KEffect, fx[z(i)], fxShort(fx[z(i)]), {}, before, tapAfter(fx[z(i)]));
                const float wide = jmin(52.f, pitch * 0.62f);
                e.x = x[Fx] + pitch * ((float) i + 0.35f); e.left = e.x - wide * 0.5f; e.right = e.x + wide * 0.5f; e.top = mainSpan.top; e.bottom = mainSpan.bottom; e.perDb = wide * 0.5f / 24.f;
                r.stations.push_back((int) stations.size()); stations.push_back(e); before = e.out;
            }
            lastMain = before;
            if (direct) { r.course.push_back(at(leave, mainSpan)); r.course.push_back(at(volume, outSpan)); } else r.course.push_back(at(volume, mainSpan));
            ribbons.push_back(std::move(r));
        }
        if (direct) {
            Station s(KAmp, 1, main ? String() : String("Amp"), {}, TapDirect, TapDirect);
            s.x = amp; s.left = amp - 7; s.right = amp + 7; s.top = directSpan.top; s.bottom = directSpan.bottom; stations.push_back(s);
            ribbons.push_back({ TapDirect, MixDirect, { at(amp, directSpan), at(leave, directSpan), at(volume, outSpan) }, {}, amp, volume, 0 });
        }
        Station v(KVolume, 0, "Volume", {}, main ? lastMain : (int) TapDirect, TapOut);
        v.x = volume; v.left = volume - 6; v.right = volume + 6; v.top = outSpan.top; v.bottom = outSpan.bottom; stations.push_back(v);
        ribbons.push_back({ TapOut, MixOut, { at(volume, outSpan), at(kX1, outSpan) }, {}, volume, kX1, 0 });

        firstBend = own > 0 ? x[Own] : (mainGate ? x[Join] : x[Meet]);
        aim();
        fillGaps(fx);
        focus = {}; if (mouse.x >= 0) focus = hit(mouse);
        spotlight();
        topics.clear(); topic = kNoParam;
        for (int s = 0; s < kNumModSlots; ++s) if (const auto r = ctx.proc.route(s); r.active() && std::find(topics.begin(), topics.end(), r.dest) == topics.end()) { int st; std::vector<int> which; if (whereIs(r.dest, st, which)) topics.push_back(r.dest); }
        stillScale = 0; lively = kLinger; due = 0;
    }
    static void place(Station& s, float x0, float wide, float top, float bottom) {
        s.left = x0; s.right = x0 + wide; s.perDb = wide / 62.f; s.x = x0 + 46.f * s.perDb; s.top = top; s.bottom = bottom;      // room for -46 .. +16 dB
    }
    static Bend spanAt(const Ribbon& r, float x) {
        for (size_t i = 0; i + 1 < r.course.size(); ++i) {
            const auto& a = r.course[i]; const auto& b = r.course[i + 1];
            if (x > b.x && i + 2 < r.course.size()) continue;
            const float t = b.x > a.x ? smooth((x - a.x) / (b.x - a.x)) : 1.f;
            return { x, a.top + (b.top - a.top) * t, a.bottom + (b.bottom - a.bottom) * t };
        }
        return r.course.empty() ? Bend {} : r.course.front();
    }

    // ---- threads ----
    // Where a parameter does its work in the picture. False: nowhere to be seen.
    bool whereIs(int p, int& station, std::vector<int>& at) const {
        station = -1; at.clear(); p = P::homeOf(p);
        auto find = [&](Kind k, int index) { for (int i = 0; i < (int) stations.size(); ++i) if (stations[z(i)].kind == k && stations[z(i)].index == index) station = i; return station >= 0; };
        auto spring = [&](int id) { for (int i = 0; i < (int) springs.size(); ++i) if (springs[z(i)].id == id) at.push_back(i); return ! at.empty(); };
        if (p == kLoudness || p == P::glo(P::GloVelSens)) return find(KAmp, 0) || find(KAmp, 1);
        if (p < P::SubBase) { const int o = p / P::kOscCount, q = p % P::kOscCount; return q >= P::OscFiltOn && q <= P::OscFiltKey ? find(KFilter, o) : spring(o); }
        if (p < P::NoiseBase) return spring(kNumOsc);
        if (p < P::FiltBase) return spring(kNumOsc + 1);
        if (p >= P::StrikeBase && p < P::StrikeBase + P::kStrikeCount) return spring(kNumOsc + 2);
        if (p < P::EnvBase) return find(KFilter, 3);
        if (p == P::glo(P::GloVolume) || p == P::glo(P::GloLimiter)) return find(KVolume, 0);
        if (p == P::glo(P::GloTune) || p == P::glo(P::GloTranspose) || p == P::glo(P::GloPitch) || p == P::glo(P::GloBendUp) || p == P::glo(P::GloBendDown)) {
            for (int i = 0; i < (int) springs.size(); ++i) if (springs[z(i)].id != kNumOsc + 1) at.push_back(i);
            return ! at.empty();
        }
        for (int u = 0; u < P::kNumFx; ++u) if (p >= P::fxBase(u) && p < P::fxBase(u) + P::kFxCounts[u]) return find(KEffect, u);
        return false;
    }
    static bool moves(int s) { return s >= SrcEnv1 && s <= SrcLfo8; }

    // Everything that has a say in these parameters: a thread straight to the part for each source, and for what scales or steers
    // such a source a thread onto that one.
    void trace(std::vector<Lane>& to, const std::vector<int>& params) const {
        auto lane = [&](int source) -> Lane& { for (auto& l : to) if (l.source == source) return l; to.push_back({ source, {}, 0, 0, false }); return to.back(); };
        std::vector<int> seen;
        std::function<void(int, int)> steer = [&](int param, int source) {                     // who moves something that belongs to `source`
            for (const int s : ctx.proc.routesTo(param)) for (const auto r = ctx.proc.route(s); const int q : { r.source, r.aux }) if (q != SrcNone && q != source) {
                auto& l = lane(q); if (std::none_of(l.drops.begin(), l.drops.end(), [&](const Drop& d) { return d.onto == source; })) l.drops.push_back({ -1, -1, source, {}, 0 });
                knobsOf(q, seen, steer);
            }
        };
        for (const int p : params) {
            if (p == kLoudness) { attach(lane(SrcEnv1), p, -1); if (live(P::glo(P::GloVelSens)) > 0.01f) attach(lane(SrcVelocity), p, -1); knobsOf(SrcEnv1, seen, steer); continue; }
            for (const int s : ctx.proc.routesTo(p)) {
                const auto r = ctx.proc.route(s);
                attach(lane(r.source), p, s);
                if (r.aux != SrcNone && r.aux != r.source) { auto& l = lane(r.aux); if (std::none_of(l.drops.begin(), l.drops.end(), [&](const Drop& d) { return d.onto == r.source; })) l.drops.push_back({ -1, -1, r.source, {}, 0 }); }
                steer(P::amt(s), r.source); knobsOf(r.source, seen, steer);
            }
        }
    }
    template <class S> void knobsOf(int source, std::vector<int>& seen, S&& steer) const {      // the knobs of an envelope, LFO or macro
        if (std::find(seen.begin(), seen.end(), source) != seen.end()) return;
        seen.push_back(source);
        if (source >= SrcEnv1 && source <= SrcEnv4) for (int k = 0; k < P::kEnvCount; ++k) steer(P::env(source - SrcEnv1, k), source);
        if (source >= SrcLfo1 && source <= SrcLfo8) for (int k = 0; k < P::kLfoCount; ++k) steer(P::lfo(source - SrcLfo1, k), source);
        if (source >= SrcMacro1 && source <= SrcMacro8) steer(P::macro(source - SrcMacro1), source);
    }
    void attach(Lane& l, int param, int slot) const {
        int st; std::vector<int> at;
        if (! whereIs(param, st, at)) return;
        auto put = [&](int spring) {
            for (auto& d : l.drops) if (d.onto < 0 && d.station == st && d.spring == spring) { if (slot >= 0) d.slots.push_back(slot); return; }
            l.drops.push_back({ st, spring, -1, slot >= 0 ? std::vector<int> { slot } : std::vector<int> {}, 0 });
        };
        l.global = (l.drops.empty() || l.global) && param >= 0 && ! perVoice(param);
        if (st >= 0) put(-1); else for (const int i : at) put(i);
    }
    // A macro, wheel or the like that is being moved right now shows its thread for a moment, too.
    void addHeld(std::vector<Lane>& to, int source) const {
        Lane l { source, {}, 0, 0, false };
        auto onto = [&](int q) { if (q != source && std::any_of(to.begin(), to.end(), [q](const Lane& o) { return o.source == q; }) && std::none_of(l.drops.begin(), l.drops.end(), [q](const Drop& d) { return d.onto == q; })) l.drops.push_back({ -1, -1, q, {}, 0 }); };
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto r = ctx.proc.route(s); if (! r.active()) continue;
            if (r.aux == source) onto(r.source);
            if (r.source != source) continue;
            if (r.dest >= P::EnvBase && r.dest < P::LfoBase) onto(SrcEnv1 + (r.dest - P::EnvBase) / P::kEnvCount);
            else if (r.dest >= P::LfoBase && r.dest < P::MacroBase) onto(SrcLfo1 + (r.dest - P::LfoBase) / P::kLfoCount);
            else if (r.dest >= P::AmtBase && r.dest < P::ArpBase) onto(ctx.proc.route(r.dest - P::AmtBase).source);
            else attach(l, r.dest, s);
        }
        if (! l.drops.empty()) to.push_back(std::move(l));
    }
    static constexpr int kHands[] { SrcMacro1, SrcMacro2, SrcMacro3, SrcMacro4, SrcMacro5, SrcMacro6, SrcMacro7, SrcMacro8, SrcModWheel, SrcPitchBend, SrcAftertouch };
    void watchHands() {
        bool changed = false;
        for (const int q : kHands) {
            const float v = q <= SrcMacro8 ? ctx.proc.param(P::macro(q - SrcMacro1)).getValue() : watch.latest().src[z(q)];
            auto& h = hands[z(q)];
            if (std::abs(v - h.value) > 0.003f) { if (h.known) { changed = changed || h.left == 0; h.left = 45; } h.value = v; }
            else if (h.left > 0 && --h.left == 0) changed = true;
            h.known = true;
        }
        if (changed && focus.kind == Focus::None) { spotlight(); stillScale = 0; fresh = false; due = 0; repaint(stage()); }
    }
    // Whether a parameter belongs to something that is on. Used before the course is laid.
    bool lives(int p) const {
        p = P::homeOf(p);
        if (p < P::SubBase) return isOn(P::osc(p / P::kOscCount, P::OscOn)) && (p % P::kOscCount < P::OscFiltOn || p % P::kOscCount > P::OscFiltKey || isOn(P::osc(p / P::kOscCount, P::OscFiltOn)));
        if (p < P::NoiseBase) return isOn(P::sub(P::SubOn));
        if (p < P::FiltBase) return isOn(P::noise(P::NoiOn));
        if (p >= P::StrikeBase && p < P::StrikeBase + P::kStrikeCount) return isOn(P::strike(P::StrOn));
        if (p < P::EnvBase) return isOn(P::filt(P::FltOn));
        if (p < P::GloBase) return false;
        if (p < P::FxBase) return p == P::glo(P::GloVolume) || p == P::glo(P::GloVelSens) || p == P::glo(P::GloTune) || p == P::glo(P::GloTranspose) || p == P::glo(P::GloPitch);
        for (int u = 0; u < P::kNumFx; ++u) if (p >= P::fxBase(u) && p < P::fxBase(u) + P::kFxCounts[u]) return isOn(P::fx(u, P::FxOn));
        return false;
    }

    // Envelopes and LFOs always have their thread; what stands still during a note (macros, velocity ...) appears on pointing.
    void chooseLanes() {
        std::array<float, kNumSources> weight {}; weight[SrcEnv1] = 100;
        std::array<std::vector<int>, 64> into;                                // per part, roughly: how many sources pointing at it can bring up
        for (int s = 0; s < kNumModSlots; ++s) {
            const auto r = ctx.proc.route(s);
            if (! r.active() || ! lives(r.dest)) continue;
            auto& v = into[z(r.dest < P::FiltBase ? r.dest / P::kOscCount * 2 + (r.dest % P::kOscCount >= P::OscFiltOn) : jmin(63, 10 + (r.dest - P::FiltBase) / 9))];
            for (int q : { r.source, r.aux }) if (q != SrcNone && std::find(v.begin(), v.end(), q) == v.end()) v.push_back(q);
            if (moves(r.source)) weight[z(r.source)] += jmax(0.02f, std::abs(ctx.proc.param(P::amt(s)).plain()));
        }
        size_t most = 1; for (const auto& v : into) most = jmax(most, v.size() + 1);
        std::vector<int> order; for (int s = 1; s < kNumSources; ++s) if (weight[z(s)] > 0) order.push_back(s);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return weight[z(a)] > weight[z(b)]; });
        if (order.size() > kMaxLanes) order.resize(kMaxLanes);
        lanes.clear(); for (const int s : order) lanes.push_back({ s, {}, 0, 0, false });
        lanesHeight = jlimit(34.f, 112.f, jmax(24.f * (float) lanes.size(), 14.f * (float) jmin((size_t) 6, most)));
    }
    void aim() {
        for (auto& l : lanes) {
            l.drops.clear();
            if (l.source == SrcEnv1) attach(l, kLoudness, -1);
            for (int s = 0; s < kNumModSlots; ++s) if (const auto r = ctx.proc.route(s); r.active() && r.source == l.source) attach(l, r.dest, s);
        }
        arrange(lanes);
    }
    void arrange(std::vector<Lane>& v) const {
        for (auto& l : v) { l.end = 0; for (const auto& d : l.drops) l.end = jmax(l.end, d.station >= 0 ? stations[z(d.station)].x : (d.onto >= 0 ? 0.f : kX0 + 84.f)); }
        // Those that reach furthest run on top, so that no thread has to cross a shorter one on its way down.
        auto rank = [](const Lane& l) { return std::all_of(l.drops.begin(), l.drops.end(), [](const Drop& d) { return d.onto >= 0; }) ? 5000.f : l.end; };
        std::stable_sort(v.begin(), v.end(), [&](const Lane& a, const Lane& b) { return rank(a) > rank(b); });
        if (v.size() > 8) v.resize(8);
        const float pitch = jmin(36.f, lanesHeight / (float) jmax((size_t) 1, v.size()));
        for (size_t i = 0; i < v.size(); ++i) v[i].y = kTop + lanesHeight - pitch * ((float) (v.size() - i) - 0.5f);
        // several threads into one place arrive side by side
        std::vector<int> count(stations.size(), 0); int onto = 0;
        for (auto& l : v) for (auto& d : l.drops) { if (d.station >= 0) d.offset = 4.f * (float) count[z(d.station)]++; if (d.onto >= 0) { d.offset = kX0 + 14.f + 9.f * (float) onto++; l.end = jmax(l.end, d.offset); } }
        for (auto& l : v) for (auto& d : l.drops) if (d.station >= 0) { d.offset -= 2.f * (float) (count[z(d.station)] - 1); l.end = jmax(l.end, stations[z(d.station)].x + d.offset); }
    }

    // ---------------------------------------------------------------- pointing
    static constexpr int kNoParam = -9;
    Focus hit(Pt p) const {
        if (! stage().toFloat().contains(p)) return {};
        for (const auto& l : lanes) {
            const float half = 0.5f * jmin(36.f, lanesHeight / (float) lanes.size());
            if (std::abs(p.y - l.y) <= half && p.x < jmax(66.f, l.end + 4)) return { Focus::Thread, l.source };
        }
        float best = 1e9f; Focus f;
        for (int i = 0; i < (int) stations.size(); ++i) {
            const auto& s = stations[z(i)]; const bool own = s.kind == KFilter && s.index < 3;
            if (p.y < s.top - 4 || p.y > s.bottom + (own ? 18 : 34)) continue;
            const float d = std::abs(p.x - s.x), reach = p.y > s.bottom ? 26.f : jmax(9.f, p.x < s.x ? s.x - s.left : s.right - s.x);
            if (d <= reach && d < best) { best = d; f = { Focus::Station, i }; }
        }
        if (f.kind != Focus::None) return f;
        for (int i = 0; i < (int) springs.size(); ++i) if (const auto& s = springs[z(i)]; p.x < firstBend && p.y > s.top - 7 && p.y < s.bottom + 7) return { Focus::Spring, i };
        for (int i = 0; i < (int) ribbons.size(); ++i) if (const auto& r = ribbons[z(i)]; p.x >= r.x0 && p.x < r.x1) if (const auto b = spanAt(r, p.x); p.y >= b.top && p.y <= b.bottom) return { Focus::Water, i };
        return {};
    }
    void point(Pt p) {
        mouse = p; const auto f = hit(p);
        if (f == focus) return;
        focus = f; setMouseCursor(editOf(f) != kNoParam ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        spotlight(); due = 0; stillScale = 0; fresh = false; repaint(stage()); caption();
    }
    int editOf(const Focus& f) const {
        if (f.kind == Focus::Spring) { const int s = springs[z(f.index)].id; return s < kNumOsc ? P::osc(s, P::OscPos) : ofRest(s, P::SubLevel, P::NoiLevel, P::StrLevel); }
        if (f.kind == Focus::Station) {
            const auto& s = stations[z(f.index)];
            return s.kind == KAmp ? kLoudness : s.kind == KVolume ? P::glo(P::GloVolume) : s.kind == KEffect ? P::fx(s.index, P::FxMix) : s.index == 3 ? P::filt(P::FltCutoff) : P::osc(s.index, P::OscCutoff);
        }
        if (f.kind == Focus::Thread) {
            const int s = f.index;
            if (s <= SrcEnv4) return P::env(s - SrcEnv1, P::EnvAttack);
            if (s <= SrcLfo8) return P::lfo(s - SrcLfo1, P::LfoRate);
        }
        return kNoParam;
    }
    std::vector<int> paramsOf(const Focus& f) const {
        std::vector<int> v;
        auto range = [&](int from, int n) { for (int i = 0; i < n; ++i) v.push_back(from + i); };
        if (f.kind == Focus::Spring) {
            const int s = springs[z(f.index)].id;
            if (s < kNumOsc) { range(P::osc(s, 0), P::OscFiltOn); v.push_back(P::osc(s, P::OscPitch)); } else if (s == kNumOsc) range(P::SubBase, P::kSubCount); else if (s == kNumOsc + 1) range(P::NoiseBase, P::kNoiseCount); else range(P::StrikeBase, P::kStrikeCount);
            if (s != kNumOsc + 1) for (int p : { P::GloTune, P::GloTranspose, P::GloPitch }) v.push_back(P::glo(p));
        }
        if (f.kind == Focus::Station) {
            const auto& s = stations[z(f.index)];
            if (s.kind == KAmp) v.push_back(kLoudness);
            else if (s.kind == KVolume) v.push_back(P::glo(P::GloVolume));
            else if (s.kind == KEffect) { range(P::fxBase(s.index), P::kFxCounts[s.index]); if (P::fxKind(s.index) == P::FxDist) v.push_back(P::fx(s.index, P::DistKeep)); }
            else if (s.index == 3) range(P::FiltBase, P::kFiltCount);
            else range(P::osc(s.index, P::OscFiltOn), P::OscFiltKey - P::OscFiltOn + 1);
        }
        return v;
    }
    // What lights up: the part pointed at with the water just before and after it, and every thread that has a say in it.
    void spotlight() {
        view = lanes; nothing = false; lit.clear(); litStation.assign(stations.size(), 1); litSpring.assign(springs.size(), 1);
        springInkNow();
        if (focus.kind == Focus::None) { for (const int q : kHands) if (hands[z(q)].left > 0) addHeld(view, q); if (view.size() > lanes.size()) arrange(view); }
        if (focus.kind == Focus::None || focus.kind == Focus::Water) return;
        std::fill(litStation.begin(), litStation.end(), focus.kind == Focus::Spring ? 1 : 0); std::fill(litSpring.begin(), litSpring.end(), 0);
        auto station = [&](int i) {
            litStation[z(i)] = 1; const auto& s = stations[z(i)];
            for (int k = 0; k < (int) ribbons.size(); ++k) {
                const auto& r = ribbons[z(k)]; const auto on = std::find(r.stations.begin(), r.stations.end(), i);
                if (on == r.stations.begin() && ! r.stations.empty() && r.tap == TapMainIn)
                    for (int q = 0; q < (int) springs.size(); ++q) if (const auto& f = ribbons[z(q)]; f.into == MixFilter) { litSpring[z(q)] = 1; lit.push_back({ q, f.stations.empty() ? f.x0 : stations[z(f.stations.back())].x, f.x1 }); }
                if (on == r.stations.begin() && ! r.stations.empty() && k < (int) springs.size()) litSpring[z(k)] = 1;
                if (on != r.stations.end()) lit.push_back({ k, on == r.stations.begin() ? r.x0 : stations[z(*(on - 1))].x, on + 1 == r.stations.end() ? r.x1 : stations[z(*(on + 1))].x });
                const auto end = spanAt(r, s.x); if ((s.kind != KAmp && s.kind != KVolume) || end.top < s.top - 1 || end.bottom > s.bottom + 1) continue;
                if (std::abs(r.x1 - s.x) < 0.5f) lit.push_back({ k, r.stations.empty() ? r.x0 : stations[z(r.stations.back())].x, r.x1 });
                if (std::abs(r.x0 - s.x) < 0.5f) lit.push_back({ k, r.x0, r.stations.empty() ? r.x1 : stations[z(r.stations.front())].x });
            }
        };
        auto spring = [&](int i) { litSpring[z(i)] = 1; const auto& r = ribbons[z(i)]; lit.push_back({ i, r.x0, r.stations.empty() ? r.x1 : stations[z(r.stations.front())].x }); };
        if (focus.kind == Focus::Thread) {
            for (const auto& l : lanes) if (l.source == focus.index) for (const auto& d : l.drops) { if (d.station >= 0) station(d.station); else if (d.spring >= 0) spring(d.spring); }
            return;
        }
        if (focus.kind == Focus::Station) { station(focus.index); for (int i = 0; i < (int) stations.size(); ++i) if (stations[z(focus.index)].kind == KAmp && stations[z(i)].kind == KAmp && i != focus.index) station(i); }
        else {
            litSpring[z(focus.index)] = 1;
            for (size_t i = 0; i < stations.size(); ++i) if (stations[i].kind == KFilter && stations[i].index < 3 && stations[i].index != springs[z(focus.index)].id) litStation[i] = 0;
        }
        std::vector<Lane> found; trace(found, paramsOf(focus));
        nothing = found.empty(); if (! nothing) { view = std::move(found); arrange(view); }
    }
    float dimAt(int ribbon, float x) const {
        if (focus.kind == Focus::None || focus.kind == Focus::Water) return 1.f;
        if (focus.kind == Focus::Spring) return 1.f;                             // its colour is lit, the others are not
        float d = 0; for (const auto& l : lit) if (l.ribbon == ribbon) d = jmax(d, smooth(jmin(x - l.x0, l.x1 - x) / 8.f + 1.f));
        return kDim + (1 - kDim) * d;
    }
    void springInkNow() {
        for (int i = 0; i < (int) springs.size(); ++i) springInk[z(springs[z(i)].id)] = ink(springColour(springs[z(i)].id), focus.kind == Focus::Spring && focus.index != i ? kDim : 1.f);
        for (int64_t k = step - kKept + 1; k <= step; ++k) colourIn(k);
    }

    // ---------------------------------------------------------------- history
    float* lightAt(int tap, int64_t k) { return light.data() + z((tap * kKept + (int) (k & (kKept - 1))) * kBands); }
    float* shareAt(int m, int64_t k, int s) { return share.data() + z(((m * kKept + (int) (k & (kKept - 1))) * kSprings + s) * kBands); }
    float* tintAt(int m, int64_t k) { return tint.data() + z((m * kKept + (int) (k & (kKept - 1))) * 3 * kBands); }
    Moment& momentAt(int64_t k) { return moments[z(k & (kMoments - 1))]; }
    const Moment& momentAt(int64_t k) const { return moments[z(k & (kMoments - 1))]; }
    double timeAt(float x) const { return clock - kStep - (double) (x - kX0) / (double) kSpeed; }      // one step late, so that both neighbours exist
    const Moment& momentOf(float x) const { return momentAt(jmax(fineStep - kMoments + 2, (int64_t) std::floor(timeAt(x) / kStep * kFine))); }

    void drain() {
        std::fill(light.begin(), light.end(), 0.f); for (auto& m : moments) m = {};
        for (auto& w : outWaves) w = {};
        lively = kLinger;
    }

    // Moves the picture's clock on by what the engine has rendered. Returns false while nothing is happening.
    bool follow() {
        const bool alive = watch.running();
        if (alive) { still = 0; behind += watch.elapsed(); if (behind > 0.5) { drain(); behind = 1.0 / 30; } }
        else if (++still < 9 && behind < 1e-6) return false;                     // hosts with large buffers skip a frame now and then
        const bool stopped = ! alive && still >= 9;
        const double by = stopped ? 1.0 / 30 : (behind <= 0.0337 ? behind : jmax(1.0 / 30, behind * 0.6));
        if (! stopped) behind -= by;
        clock += by;

        const auto fineTo = (int64_t) std::floor(clock / kStep * kFine), to = (int64_t) std::floor(clock / kStep);
        const auto recent = watch.recent(); size_t f = recent.size();
        for (; fineStep < fineTo;) {
            ++fineStep;
            if (stopped || recent.empty()) { auto& m = momentAt(fineStep); const auto last = momentAt(fineStep - 1); m = {}; m.filter = last.filter; continue; }
            const double end = (watch.now() - behind - (clock - (double) fineStep * kStep / kFine)) * watch.sampleRate();
            while (f > 0 && (double) recent[f - 1].end > end) --f;               // the last frame that had ended; steps come in order, so start over from the newest
            note(momentAt(fineStep), recent[f > 0 ? f - 1 : 0]);
            f = recent.size();
        }
        bool sound = false;
        const bool asleep = lively <= 0 && ! watch.sounding() && watch.level(TapOut) < -100.f;
        for (; step < to;) { ++step; sound = record(step, stopped || asleep ? -1.0 : watch.now() - behind - (clock - (double) step * kStep)) || sound; }
        if (sound) heardAt = clock;
        if (sound || (alive && watch.sounding())) lively = kLinger; else lively = jmax(0.0, lively - by);
        return lively > 0;
    }

    void note(Moment& m, const Probe::Frame& f) const {
        m.src = f.src; m.fxSrc = f.fxSrc; m.sounding = f.numVoices > 0; m.gain = f.voices[0].gain;
        for (int s = 0; s < kNumModSlots; ++s) { const auto r = ctx.proc.route(s); m.pull[z(s)] = r.active() ? (perVoice(r.dest) ? f.routed : f.fxRouted)[z(s)] : 0.f; }
        auto plain = [&](int p) {
            for (int k = 0; k < f.numDest; ++k) if (f.dest[z(k)] == p) return toPlain(p, jlimit(0.f, 1.f, f.base[z(k)] + f.offset[z(k)]));
            return ctx.proc.param(p).plain();
        };
        const float semis = m.sounding ? influence.pitch({ &f, 1 }) : 60.f;
        auto tracked = [&](float hz, float amount) { return jlimit(20.f, 20000.f, hz * std::exp2(amount * (semis - 60.f) / 12.f)); };
        for (const auto& s : stations) if (s.kind == KFilter) {
            const int o = s.index;
            auto q = [&](int own, int shared) { return plain(o < 3 ? P::osc(o, own) : P::filt(shared)); };
            m.filter[z(o)] = { asInt(q(P::OscFiltType, P::FltType)), tracked(q(P::OscCutoff, P::FltCutoff), q(P::OscFiltKey, P::FltKey)), q(P::OscRes, P::FltRes), q(P::OscDrive, P::FltDrive), q(P::OscVar, P::FltVar), q(P::OscFiltMix, P::FltMix) };
        }
    }

    // One spectrum of every tap in the picture, and whose sound it is made of. time < 0: the host has stopped, nothing arrives.
    bool record(int64_t k, double time) {
        bool any = false;
        Bands b; std::array<Bands, kSprings> power;
        for (const int tap : taps) {
            float* to = lightAt(tap, k);
            if (time < 0) { std::fill(to, to + kBands, 0.f); continue; }
            watch.bandsAt(tap, time, b);
            // The long windows for the bass still see a note that has just ended. No band is louder than the whole sound at this moment.
            const float most = levelAt(tap, time) + 5.f; for (float& v : b) v = jmin(v, most);
            // The short windows of the treble catch a few dB more or less of dense partials from one step to the next, which nobody hears: small steps are evened out there.
            auto& last = raw[z(tap)];
            for (int i = 0; i < kBands; ++i) { const float g = glow(b[z(i)], (float) i); float& v = last[z(i)]; v += (g - v) * (i < 58 || g <= 0 || std::abs(g - v) > 0.08f ? 1.f : 0.35f); to[i] = v; any = any || g > 0; }
            for (const auto& s : springs) if (tapAfterOwn(s.id) == tap) for (int i = 0; i < kBands; ++i) power[z(s.id)][z(i)] = std::exp2((b[z(i)] + 0.25f * (float) i) * 0.33219281f);      // tilted like glow()
        }
        // Who made it: the oscillators' measured power at each band, a little of their overall mix where they have nothing (what an
        // effect makes out of them lands there), and remembered while they are silent (echoes).
        bool loud = false; if (time >= 0) for (const auto& s : springs) for (float v : power[z(s.id)]) loud = loud || v > 1e-8f;
        if (loud) for (const auto& s : springs) {
            auto& f = made[z(s.id)]; float sum = 0;
            for (int i = 0; i < kBands; ++i) { const float p = power[z(s.id)][z(i)]; sum += p; f[z(i)] += (p - f[z(i)]) * 0.6f; }
            whole[z(s.id)] = sum / (float) kBands * 1e-4f + 1e-20f;
        }
        std::array<float, kBands> through; through.fill(1.f);
        if (uses(TapMainOut)) { const float* in = lightAt(TapMainIn, k); const float* out = lightAt(TapMainOut, k); for (int i = 0; i < kBands; ++i) through[z(i)] = std::exp2((out[i] - in[i]) * kDb * 0.33219281f); }
        auto mix = [&](int m, auto&& weight) {
            for (int i = 0; i < kBands; ++i) {
                std::array<float, kSprings> w {}; float sum = 0;
                for (const auto& s : springs) { w[z(s.id)] = weight(s, i); sum += w[z(s.id)]; }
                for (int s = 0; s < kSprings; ++s) shareAt(m, k, s)[i] = sum > 0 ? w[z(s)] / sum : 0.f;
            }
        };
        auto own = [&](const Spring& s, int i) { return made[z(s.id)][z(i)] + whole[z(s.id)]; };
        mix(MixFilter, [&](const Spring& s, int i) { return s.route == RouteFilter ? own(s, i) : 0.f; });
        mix(MixMain, [&](const Spring& s, int i) { return s.route == RouteDirect ? 0.f : own(s, i) * (s.route == RouteFilter ? through[z(i)] : 1.f); });
        mix(MixDirect, [&](const Spring& s, int i) { return s.route == RouteDirect ? own(s, i) : 0.f; });
        const float* m = lightAt(lastMain, k); const float* d = lightAt(TapDirect, k); const bool both = uses(TapDirect) && uses(lastMain);
        mix(MixOut, [&](const Spring& s, int i) {
            if (! both) return shareAt(uses(TapDirect) ? MixDirect : MixMain, k, s.id)[i];
            const float a = std::exp2((m[i] - d[i]) * kDb * 0.33219281f); return shareAt(MixMain, k, s.id)[i] * a + shareAt(MixDirect, k, s.id)[i];
        });
        colourIn(k);
        return any;
    }
    float levelAt(int tap, double time) {                             // dB RMS of the last 30 ms
        const int n = jlimit(1, 5800, juce::roundToInt(watch.sampleRate() * 0.03)); std::array<float, 5800> l, r;
        watch.audio(tap, time, n, l.data(), r.data());
        float sum = 0; for (int i = 0; i < n; ++i) sum += l[z(i)] * l[z(i)] + r[z(i)] * r[z(i)];
        return 10.f * std::log10(sum * 0.5f / (float) n + 1e-13f);
    }
    void colourIn(int64_t k) {
        for (int m = 0; m < kMixes; ++m) {
            float* t = tintAt(m, k); std::fill(t, t + 3 * kBands, 0.f);
            for (const auto& s : springs) {
                const float* w = shareAt(m, k, s.id); const Ink c = springInk[z(s.id)];
                for (int i = 0; i < kBands; ++i) { t[i] += w[i] * c.r; t[kBands + i] += w[i] * c.g; t[2 * kBands + i] += w[i] * c.b; }
            }
        }
    }
    bool uses(int tap) const { return std::find(taps.begin(), taps.end(), tap) != taps.end(); }

    // After a switch the new taps have no past. An effect that was off passed its input on, a filter that was off too.
    void fillGaps(const std::vector<int>& fx) {
        const auto old = taps;
        taps.clear();
        auto need = [&](int t) { if (t >= 0 && ! uses(t)) taps.push_back(t); };
        for (const auto& r : ribbons) need(r.tap);
        for (const auto& s : stations) { need(s.in); need(s.out); }
        for (const auto& s : springs) need(tapAfterOwn(s.id));
        auto had = [&](int t) { return std::find(old.begin(), old.end(), t) != old.end(); };
        auto copy = [&](int from, int to) { if (! had(to) && uses(to)) std::copy(lightAt(from, 0), lightAt(from, 0) + kKept * kBands, lightAt(to, 0)); };
        for (int o = 0; o < kNumOsc; ++o) copy(TapOscOut + o, TapOsc + o);
        int before = TapFxIn; for (const int u : fx) { copy(before, tapAfter(u)); before = tapAfter(u); }
    }

    // ---- the gates ----
    // The line across the stream at a station: right of the axis what it adds, left what it takes, in dB at every frequency.
    // Filters: the response of the knobs and modulation at the moment that is passing. Effects: measured, what comes out against what goes in.
    // True if a filter's line has changed.
    bool shape(Station& s) {
        if (s.kind == KVolume) return false;
        if (s.kind == KAmp) { s.gain = momentOf(s.x).gain; return false; }
        if (s.kind == KFilter) {
            const auto& m = momentOf(s.x);
            FilterParams want = m.filter[z(s.index)];
            if (! m.sounding) { const auto& newest = momentAt(fineStep); if (! newest.sounding) want = newest.filter[z(s.index)]; else if (s.known) want = s.drawn; }
            auto near = [](float a, float b, float d) { return std::abs(a - b) <= d; };
            if (s.known && want.type == s.drawn.type && near(want.cutoff, s.drawn.cutoff, 0.001f * want.cutoff) && near(want.res, s.drawn.res, 0.002f) && near(want.drive, s.drawn.drive, 0.002f) && near(want.var, s.drawn.var, 0.002f) && near(want.mix, s.drawn.mix, 0.002f)) return false;
            s.drawn = want; s.known = true;
            for (int i = 0; i < kBands; ++i) { const float db = filterMagnitudeDb(want, bandHz((float) i), watch.sampleRate()); s.lean[z(i)] = std::isfinite(db) ? jlimit(-90.f, 40.f, db) : -90.f; }
            return true;
        }
        const auto k = (int64_t) std::floor(timeAt(s.x) / kStep);
        std::array<float, kBands> d;
        for (int i = 0; i < kBands; ++i) {
            float sum = 0, weight = 0.12f;
            for (int64_t j = k - 4; j <= k + 3; ++j) { const float in = lightAt(s.in, jmin(step, j))[i], out = lightAt(s.out, jmin(step, j))[i], w = jmax(in, out); sum += w * (out - in); weight += w; }
            d[z(i)] = sum / weight * kDb;
        }
        for (int i = 0; i < kBands; ++i) s.lean[z(i)] = 0.25f * d[z(jmax(0, i - 1))] + 0.5f * d[z(i)] + 0.25f * d[z(jmin(kBands - 1, i + 1))];
        return false;
    }

    // ---- the strings: about two periods of the real waveform at each spring, and of what comes out at the end ----
    void catchWaves() {
        if (still > 0 && still < 9) return;                                     // no news in this frame
        if (const auto& v = watch.latest().voices[0]; v.note != 0) lastPitch = v.pitch;
        for (const auto& s : springs) {
            float semis = lastPitch;
            if (s.id < kNumOsc) semis += 12.f * live(P::osc(s.id, P::OscOctave)) + live(P::osc(s.id, P::OscSemi)); else if (s.id == kNumOsc) semis += 12.f * live(P::sub(P::SubOctave)) + live(P::sub(P::SubSemi));
            catchWave(springWaves[z(s.id)], tapBefore(s.id), s.id == kNumOsc + 1 ? 200.f : noteToHz(semis));
        }
        auto& w = outWaves[z(outNext++ & 63)]; catchWave(w, TapOut, noteToHz(lastPitch));
    }
    void catchWave(Wave& w, int tap, float hz) {
        w.at = clock; w.size = 0;
        if (still > 0) return;
        const float sr = (float) watch.sampleRate(); const int n = jlimit(64, 4096, (int) (2.f * sr / jlimit(20.f, 4000.f, hz))), all = n + n / 2;
        std::array<float, 6200> l, r; if (! watch.audio(tap, watch.now(), all, l.data(), r.data())) return;
        float peak = 0; for (int i = 0; i < all; ++i) { l[z(i)] = 0.5f * (l[z(i)] + r[z(i)]); peak = jmax(peak, std::abs(l[z(i)])); }
        if (peak < 1e-4f) return;
        int start = 0; float best = -1; for (int i = 1; i < n / 2; ++i) if (l[z(i - 1)] <= 0 && l[z(i)] > 0 && l[z(i)] - l[z(i - 1)] > best * 1.05f) { best = l[z(i)] - l[z(i - 1)]; start = i; }
        for (int i = 0; i < 97; ++i) { const float at = (float) start + (float) i / 96.f * (float) (n - 2); const auto j = (size_t) at; w.v[z(i)] = (l[j] + (l[j + 1] - l[j]) * (at - (float) j)) / peak; }
        w.size = jlimit(0.f, 1.f, (gainToDb(peak) + 54.f) / 48.f);
    }

    // ---------------------------------------------------------------- drawing
    void picture(Graphics& g) override {
        if (ribbons.empty()) return;
        const disp::PixelGrid grid(g, *this);
        const float s = grid.scale; const auto r = stage();
        const int w = jmax(1, juce::roundToInt((float) r.getWidth() * s)), h = jmax(1, juce::roundToInt((float) r.getHeight() * s));
        if (stillScale != s || frame.getWidth() != w || frame.getHeight() != h) { paintStill(w, h, s); fresh = false; }
        if (! std::exchange(fresh, true)) {
            juce::Image::BitmapData to(frame, juce::Image::BitmapData::readWrite);
            const Canvas c { reinterpret_cast<uint32_t*>(to.data), w, h, s };
            std::copy(rest.begin(), rest.end(), c.px);
            paintStream(c); paintGates(c); paintStrings(c); paintThreads(c);
        }
        g.setOpacity(1.f); g.setImageResamplingQuality(Graphics::lowResamplingQuality);       // one to one
        g.drawImageTransformed(frame, grid.place(grid.snap({ 0, 0 })));
    }

    // Names and the empty bed: lines of equal frequency that follow the course. Drawn again only when one of them changes.
    void paintStill(int w, int h, float s) {
        const auto& t = ctx.theme;
        stillScale = s;
        if (frame.getWidth() != w || frame.getHeight() != h) frame = juce::Image(juce::Image::ARGB, w, h, true);
        const bool all = focus.kind == Focus::None || focus.kind == Focus::Water;
        {
            Graphics g(frame); g.fillAll(t.display.withAlpha(1.f)); g.addTransform(juce::AffineTransform::scale(s));
            const auto name = t.font(12.f, Weight::Medium), small = t.font(10.f, Weight::Medium);
            auto write = [&](const String& text, Rect r, const juce::Font& f, Colour c, bool on, juce::Justification j) { g.setColour(c.withMultipliedAlpha(on ? 1.f : 0.32f)); detail::drawFit(g, text, r, f, j); };
            for (const auto& l : view) write(threadName(l.source), { 0, l.y - 7, 62, 14 }, t.font(11.f, Weight::Medium), t.sourceColour(l.source), threadOn(l), juce::Justification::centredLeft);
            for (size_t i = 0; i < springs.size(); ++i) {
                const auto& p = springs[i]; const float y = (p.top + p.bottom) * 0.5f; const bool on = all || litSpring[i];
                write(p.name, { 0, y - 15, 76, 16 }, t.font(14.f, Weight::Bold), t.text, on, juce::Justification::centredLeft);
                write(p.type, { 0, y + 1, 78, 13 }, small, t.textDim, on, juce::Justification::centredLeft);
            }
            // Names stand below their part; where they would touch, every other one drops to a second line.
            std::vector<size_t> order; for (size_t i = 0; i < stations.size(); ++i) order.push_back(i);
            std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return stations[a].x < stations[b].x; });
            std::map<int, std::array<float, 2>> taken;
            for (const size_t i : order) {
                const auto& p = stations[i]; const bool on = all || litStation[i];
                if (p.kind == KFilter && p.index < 3) { write(p.type, Rect(80, 13).withCentre({ p.x - 6, p.bottom + 9 }), small, t.textDim, on, juce::Justification::centred); continue; }
                if (p.name.isEmpty()) continue;
                auto& rows = taken.try_emplace(juce::roundToInt(p.bottom), std::array<float, 2> { -99, -99 }).first->second;
                const float half = detail::textWidth(name, p.name) * 0.5f + 1; const size_t row = p.x - half < rows[0] + 7 ? 1 : 0;
                write(p.name, Rect(half * 2, 14).withCentre({ p.x, p.bottom + 13 + 14.f * (float) row }), name, t.text, on, juce::Justification::centred); rows[row] = p.x + half;
                if (row == 0 && p.type.isNotEmpty() && p.bottom > (float) stage().getHeight() - 40.f) { const float wide = detail::textWidth(small, p.type) * 0.5f + 1; write(p.type, Rect(wide * 2, 13).withCentre({ p.x, p.bottom + 26 }), small, t.textDim, on, juce::Justification::centred); rows[1] = p.x + wide; }
            }
            const auto& out = ribbons.back().course.back();
            write("Out", { kX1 - 20, out.bottom + 6, 40, 14 }, name, t.text, all || focus.kind == Focus::Spring, juce::Justification::centred);
            for (const auto& [hz, label] : { std::pair(100.f, "100 Hz"), std::pair(1000.f, "1 kHz"), std::pair(10000.f, "10 kHz") }) write(label, { kX1 + 7, bandY(hzBand(hz), out.top, out.bottom) - 7, 35, 14 }, small, t.textDim, true, juce::Justification::centredRight);
        }
        juce::Image::BitmapData px(frame, juce::Image::BitmapData::readWrite);
        const Canvas c { reinterpret_cast<uint32_t*>(px.data), w, h, s };
        // Where several streams join, their banks fade away and only the 1 kHz line shows the way.
        for (const auto& r : ribbons) for (const float hz : { 20.f, 100.f, 1000.f, 10000.f, 20480.f }) {
            const bool bank = hz < 21.f || hz > 20000.f, centre = hz > 999.f && hz < 1001.f;
            const float band = hz < 21.f ? -0.5f : (hz > 20000.f ? (float) kBands - 0.5f : hzBand(hz));
            c.along(r.x0, r.x1, 1.f, ink(t.line), [&](float x) { const auto b = spanAt(r, x); return bandY(band, b.top, b.bottom); }, [&](float x) { return (bank ? 0.95f : 0.6f) * (centre ? 1.f : 1.f - joining(r, x)); });
        }
        rest.assign(c.px, c.px + z(w * h));
    }
    String threadName(int s) const {
        if (s >= SrcMacro1 && s <= SrcMacro8) return ctx.proc.macroName(s - SrcMacro1);
        return s == SrcVelocity ? "Velocity" : (s == SrcNote ? "Pitch" : (s == SrcModWheel ? "Wheel" : (s == SrcRandom ? "Random" : detail::sourceName(ctx, s))));
    }
    // 0..1: on its way to a place it shares with others.
    float joining(const Ribbon& r, float x) const {
        for (size_t i = 0; i + 1 < r.course.size(); ++i) {
            const auto& a = r.course[i]; const auto& b = r.course[i + 1];
            if (x < a.x || x > b.x || std::abs(a.top - b.top) + std::abs(a.bottom - b.bottom) < 0.5f) continue;
            int n = 0; for (const auto& q : ribbons) if (x >= q.x0 && x < q.x1) { const auto e = spanAt(q, b.x); n += std::abs(e.top - b.top) + std::abs(e.bottom - b.bottom) < 0.5f; }
            const float t = (x - a.x) / (b.x - a.x);
            return n > 1 ? smooth(t * 7.f) * smooth((1 - t) * 7.f) : 0.f;
        }
        return 0;
    }
    static float bandY(float band, float top, float bottom) { return bottom - (band + 0.5f) / (float) kBands * (bottom - top); }

    // The light itself. One spectrum per column, one value per pixel; where streams meet, their powers add up.
    struct Slice { float g[kBands + 1], t[3][kBands + 1], top, bottom, dim; };
    // What one ribbon shows in one column. False: nothing to see.
    bool slice(int ribbon, float x, float scale, Slice& s) {
        const auto& r = ribbons[z(ribbon)];
        const double pos = timeAt(x) / kStep; const auto k = jmax(step - kKept + 2, (int64_t) std::floor(pos)); const float f = jlimit(0.f, 1.f, (float) (pos - (double) k));
        int tap = r.tap; const Station* gate = nullptr;
        for (const int i : r.stations) { const auto& st = stations[z(i)]; if (x < st.left) break; if (x < st.right) { gate = &st; break; } tap = st.out; }
        const float* a = lightAt(tap, k); const float* b = lightAt(tap, k + 1);
        for (int i = 0; i < kBands; ++i) s.g[i] = a[i] + (b[i] - a[i]) * f;
        if (gate != nullptr) {
            const float* a2 = lightAt(gate->out, k); const float* b2 = lightAt(gate->out, k + 1);
            for (int i = 0; i < kBands; ++i) {
                const float edge = jlimit(gate->left + 1, gate->right - 1, gate->x + gate->lean[z(i)] * gate->perDb), m = jlimit(0.f, 1.f, (x - edge) * 0.7f + 0.5f);
                s.g[i] += (a2[i] + (b2[i] - a2[i]) * f - s.g[i]) * m;
            }
        }
        // Partials stand out from the skirts the analysis gives them: some of the difference to the neighbours is added.
        std::array<float, kBands + 4> even; std::copy_n(s.g, kBands, even.data() + 2); even[0] = even[1] = s.g[0]; even[z(kBands + 2)] = even[z(kBands + 3)] = s.g[kBands - 1];
        for (int i = 0; i < kBands; ++i) s.g[i] = jlimit(0.f, 1.f, s.g[i] + kCrisp * (s.g[i] - 0.25f * (even[z(i)] + even[z(i + 1)] + even[z(i + 3)] + even[z(i + 4)])));
        float loudest = 0; for (const float v : s.g) loudest = jmax(loudest, v);
        s.g[kBands] = s.g[kBands - 1];
        const auto span = spanAt(r, x); s.top = span.top * scale; s.bottom = span.bottom * scale; s.dim = dimAt(ribbon, x);
        if (loudest <= 0.01f) return false;

        const bool single = r.mix >= kMixes; float mixed = 1; Ink own;
        if (single) {                                                            // close to the others it takes on their common colour
            own = springInk[z(r.mix - kMixes)]; const auto& to = r.course.back(); const auto& from = r.course[r.course.size() - 2];
            mixed = smooth(((x - from.x) / (to.x - from.x) - 0.7f) / 0.3f);
        }
        const int m = single ? r.into : r.mix; const float* ta = tintAt(m, k); const float* tb = tintAt(m, k + 1); const float one[3] { own.r, own.g, own.b };
        for (int l = 0; l < 3; ++l, ta += kBands, tb += kBands) {
            if (mixed <= 0) std::fill_n(s.t[l], kBands, one[l]); else for (int i = 0; i < kBands; ++i) s.t[l][i] = one[l] + (ta[i] + (tb[i] - ta[i]) * f - one[l]) * mixed;
            s.t[l][kBands] = s.t[l][kBands - 1];
        }
        return true;
    }

    void paintStream(const Canvas& c) {
        const int by = c.s >= 1.75f ? 2 : 1, cols = c.w / by;                     // at 2x one column serves two pixels
        const Ink white = ink(ctx.theme.text);
        constexpr int kBlock = 16;
        std::array<Slice, kSprings + 1> cut;
        alignas(64) float rgb[3][kBands + 1][kBlock];
        column.resize(z(kBlock * c.h)); joined.resize(z(4 * c.h));
        auto colour = [&](const Slice& s, int q) {                                // light and colour first, then between the bands: half the work
            for (int i = 0; i <= kBands; ++i) {
                const auto l = z((int) (s.g[i] * 1023.f)); const float on = body[l] * s.dim, heat = hot[l];
                rgb[0][i][q] = on * (s.t[0][i] + (white.r - s.t[0][i]) * heat); rgb[1][i][q] = on * (s.t[1][i] + (white.g - s.t[1][i]) * heat); rgb[2][i][q] = on * (s.t[2][i] + (white.b - s.t[2][i]) * heat);
            }
        };
        auto pack = [](float r, float g, float b) { return (uint32_t) (int) r << 16 | (uint32_t) (int) g << 8 | (uint32_t) (int) b; };
        const auto add = [](uint32_t p, uint32_t l) {                            // per channel, stopping at 255
            const uint32_t rb = (p & 0xff00ffu) + (l & 0xff00ffu), g = (p & 0x00ff00u) + (l & 0x00ff00u), over = (rb & 0x1000100u) | (g & 0x0010000u);
            return 0xff000000u | (rb & 0xff00ffu) | (g & 0x00ff00u) | (over - (over >> 8));
        };
        // the pixels of a span, each with the two bands it lies between
        auto rows = [&](float top, float bottom, auto&& put) {
            const int y0 = jmax(0, (int) std::ceil(top - 0.5f)), y1 = jmin(c.h - 1, (int) std::floor(bottom - 0.5f));
            const float per = (float) kBands / (bottom - top); float at = (bottom - ((float) y0 + 0.5f)) * per - 0.5f;
            for (int y = y0; y <= y1; ++y, at -= per) { const float v = jlimit(0.f, (float) kBands - 1.f, at); const int i = (int) v; put(y, i, v - (float) i); }
            return std::pair(y0, y1);
        };
        for (int c0 = (int) (kX0 * c.s) / by; c0 < jmin(cols, (int) (kX1 * c.s) / by + 1); c0 += kBlock) {
            const auto xOf = [&](int q) { return ((float) (c0 + q) + 0.5f) * (float) by / c.s; };
            const float first = xOf(0), middle = xOf(kBlock / 2), last = xOf(kBlock - 1);
            // Ribbons that run straight through this block with nothing in their way are drawn 16 columns at once, which is most of the picture.
            std::array<int, kSprings + 4> meet {}; int meeting = 0;
            for (int j = 0; j < (int) ribbons.size(); ++j) {
                const auto& r = ribbons[z(j)]; if (last < r.x0 || first >= r.x1) continue;
                const auto a = spanAt(r, first), m = spanAt(r, middle), b = spanAt(r, last);
                bool straight = c0 + kBlock <= cols && first >= r.x0 && last < r.x1 && std::abs(a.top - b.top) + std::abs(a.bottom - b.bottom) + std::abs(a.top - m.top) + std::abs(a.bottom - m.bottom) < 0.001f;
                for (const auto& o : ribbons) if (&o != &r && last >= o.x0 && first < o.x1) for (const float x : { first, middle, last }) { const auto e = spanAt(o, x); straight = straight && (e.bottom <= a.top || e.top >= a.bottom); }
                if (! straight) { meet[z(meeting++)] = j; continue; }
                auto& s = cut[0]; bool any = false;
                for (int q = 0; q < kBlock; ++q) if (slice(j, xOf(q), c.s, s)) { colour(s, q); any = true; } else for (auto& l : rgb) for (auto& v : l) v[q] = 0;
                if (any) rows(s.top, s.bottom, [&](int y, int i, float t) {
                    uint32_t l[kBlock]; const float *r0 = rgb[0][i], *r1 = rgb[0][i + 1], *g0 = rgb[1][i], *g1 = rgb[1][i + 1], *b0 = rgb[2][i], *b1 = rgb[2][i + 1];
                    for (int q = 0; q < kBlock; ++q) l[q] = pack(r0[q] + (r1[q] - r0[q]) * t, g0[q] + (g1[q] - g0[q]) * t, b0[q] + (b1[q] - b0[q]) * t);
                    uint32_t* row = c.px + z(y) * z(c.w) + c0 * by;
                    if (by == 1) for (int q = 0; q < kBlock; ++q) row[q] = add(row[q], l[q]);
                    else for (int q = 0; q < kBlock; ++q) { row[2 * q] = add(row[2 * q], l[q]); row[2 * q + 1] = add(row[2 * q + 1], l[q]); }
                });
            }
            if (meeting == 0) continue;
            int low = c.h, high = 0;
            for (int q = 0; q < kBlock; ++q) {
                uint32_t* out = column.data() + z(q * c.h); std::fill_n(out, c.h, 0u);
                const float x = xOf(q); int n = 0;
                for (int j = 0; j < meeting; ++j) if (const auto& r = ribbons[z(meet[z(j)])]; x >= r.x0 && x < r.x1 && slice(meet[z(j)], x, c.s, cut[z(n)])) ++n;
                if (n == 0) continue;
                if (n == 1) {
                    colour(cut[0], q);
                    const auto [y0, y1] = rows(cut[0].top, cut[0].bottom, [&](int y, int i, float t) { out[y] = pack(rgb[0][i][q] + (rgb[0][i + 1][q] - rgb[0][i][q]) * t, rgb[1][i][q] + (rgb[1][i + 1][q] - rgb[1][i][q]) * t, rgb[2][i][q] + (rgb[2][i + 1][q] - rgb[2][i][q]) * t); });
                    low = jmin(low, y0); high = jmax(high, y1);
                    continue;
                }
                std::fill(joined.begin(), joined.end(), 0.f); int from = c.h, to = 0;
                for (int j = 0; j < n; ++j) {
                    const auto& s = cut[z(j)];
                    const auto [y0, y1] = rows(s.top, s.bottom, [&](int y, int i, float m) {
                        const float v = s.g[i] + (s.g[i + 1] - s.g[i]) * m;
                        if (v <= 0.002f) return;
                        float* p = joined.data() + 4 * y; const float apart = v - p[0];
                        const auto& sum = together[z(jmin(511, (int) (std::abs(apart) * 1024.f)))];
                        const float w = p[0] <= 0 ? 1.f : (apart > 0 ? sum[0] : 1.f - sum[0]);
                        p[0] = p[0] <= 0 ? v : jmax(v, p[0]) + sum[1];
                        for (int l = 0; l < 3; ++l) p[1 + l] += ((s.t[l][i] + (s.t[l][i + 1] - s.t[l][i]) * m) * s.dim - p[1 + l]) * w;
                    });
                    from = jmin(from, y0); to = jmax(to, y1);
                }
                for (int y = from; y <= to; ++y) {
                    const float* p = joined.data() + 4 * y; if (p[0] <= 0) continue;
                    const auto l = z(jmin(1023, (int) (p[0] * 1023.f))); const float on = body[l], heat = hot[l];
                    out[y] = pack(on * (p[1] + (white.r - p[1]) * heat), on * (p[2] + (white.g - p[2]) * heat), on * (p[3] + (white.b - p[3]) * heat));
                }
                low = jmin(low, from); high = jmax(high, to);
            }
            const int x0 = c0 * by, x1 = jmin(c.w, (c0 + kBlock) * by);
            for (int y = low; y <= high; ++y) {
                uint32_t* row = c.px + z(y) * z(c.w); const uint32_t* from = column.data() + y;
                for (int x = x0; x < x1; ++x) if (const uint32_t l = from[(x - x0) / by * c.h]; l != 0) row[x] = add(row[x], l);
            }
        }
    }

    float edgeAt(const Station& s, float y) const {
        const float v = jlimit(0.f, (float) kBands - 1.001f, (s.bottom - y) / (s.bottom - s.top) * (float) kBands - 0.5f); const int i = (int) v;
        return jlimit(s.left + 1, s.right - 1, s.x + (s.lean[z(i)] + (s.lean[z(i + 1)] - s.lean[z(i)]) * (v - (float) i)) * s.perDb);
    }
    void paintGates(const Canvas& c) const {
        const auto& t = ctx.theme; const Ink white = ink(t.text), grey = ink(t.textDim);
        for (size_t n = 0; n < stations.size(); ++n) {
            const auto& s = stations[n]; const float on = litStation[n] ? 1.f : 0.3f;
            if (s.kind == KAmp) {                                                // a shutter: all frequencies alike, open as far as the note is loud
                const float open = jlimit(0.f, 1.f, s.gain); constexpr float pitch = 6;
                for (float y = s.top; y < s.bottom; y += pitch) c.block(s.x - 2.5f, y, s.x + 2.5f, jmin(s.bottom, y + jmax(1.f, pitch * (1.f - 0.86f * open))), white, 0.8f * on);
                continue;
            }
            if (s.kind == KVolume) { c.block(s.x - 0.6f, s.top, s.x + 0.6f, s.bottom, grey, 0.55f * on); continue; }
            auto edge = [&](float y) { return edgeAt(s, y); };
            for (float y = s.top + 0.5f / c.s; y < s.bottom; y += 1.f / c.s) { const float e = edge(y); c.block(jmin(e, s.x), y - 0.5f / c.s, jmax(e, s.x), y + 0.5f / c.s, white, on * (e < s.x ? 0.13f : 0.10f)); }
            if (s.kind == KFilter) { c.down(s.top, s.bottom, 1.6f, white, edge, [&](float y) { return on * (edge(y) <= s.left + 1.01f ? 0.25f : 0.95f); }); continue; }
            c.down(s.top, s.bottom, 1.4f, white, edge, [&](float y) { return on * (0.34f + 0.6f * jlimit(0.f, 1.f, std::abs(edge(y) - s.x) / 5.f)); });
        }
    }

    void paintStrings(const Canvas& c) const {
        auto string = [&](float x, float top, float bottom, const Wave& w, const Ink& col, float a) {
            c.down(top, bottom, 1.7f, col, [&](float y) {
                const float u = jlimit(0.f, 95.999f, (y - top) / (bottom - top) * 96.f), ends = jlimit(0.f, 1.f, jmin(y - top, bottom - y) / 5.f); const auto i = (size_t) u;
                return x - 9.f * w.size * ends * (w.v[i] + (w.v[i + 1] - w.v[i]) * (u - (float) i));
            }, [a](float) { return a; });
        };
        for (const auto& s : springs) string(kX0 - 1, s.top, s.bottom, springWaves[z(s.id)], springInk[z(s.id)], focus.kind == Focus::Spring || litSpring[z(int (&s - springs.data()))] ? 1.f : 0.3f);
        const double t = timeAt(kX1); const Wave* w = &outWaves[0]; for (const auto& o : outWaves) if (std::abs(o.at - t) < std::abs(w->at - t)) w = &o;
        const auto& b = ribbons.back().course.back(); string(kX1, b.top, b.bottom, *w, ink(ctx.theme.text), focus.kind == Focus::None || focus.kind == Focus::Water ? 0.95f : 0.4f);
    }

    // ---- threads: what each source did, on the same clock as the water below, down to what it moves ----
    float valueAt(const Lane& l, float x) const {
        if (l.source >= SrcMacro1 && l.source <= SrcMacro8) return ctx.proc.param(P::macro(l.source - SrcMacro1)).getValue();
        const double p = timeAt(jmax(kX0, x)) / kStep * kFine; const auto k = jmax(fineStep - kMoments + 2, (int64_t) std::floor(p)); const float f = jlimit(0.f, 1.f, (float) (p - (double) k));
        const auto& a = momentAt(k); const auto& b = momentAt(jmin(fineStep, k + 1));
        const float u = a.sounding ? (l.global ? a.fxSrc : a.src)[z(l.source)] : 0.f, v = b.sounding ? (l.global ? b.fxSrc : b.src)[z(l.source)] : 0.f;
        return u + (v - u) * f;
    }
    float pullOf(const Lane& l, const Drop& d, float x) const {
        const auto& m = momentOf(jmax(kX0, x));
        if (! m.sounding) return 0;
        if (d.onto >= 0) return 0.6f;
        float sum = d.slots.empty() ? (l.source == SrcEnv1 ? m.src[SrcEnv1] * 0.5f : 0.15f) : 0.f;
        for (const int s : d.slots) sum += std::abs(m.pull[z(s)]);
        return jlimit(0.f, 1.f, std::sqrt(sum * 2.f));
    }
    bool threadOn(const Lane& l) const { return ! nothing && (focus.kind != Focus::Thread || focus.index == l.source); }
    void paintThreads(const Canvas& c) const {
        const float pitch = jmin(36.f, lanesHeight / (float) jmax((size_t) 1, view.size())), tall = pitch * 0.72f;
        const bool chosen = focus.kind == Focus::Spring || focus.kind == Focus::Station;
        for (size_t n = 0; n < view.size(); ++n) {
            const auto& l = view[n]; const Ink col = ink(ctx.theme.sourceColour(l.source));
            const bool on = threadOn(l);
            const float least = chosen || (focus.kind == Focus::Thread && on) ? 0.55f : 0.28f, fade = on ? 1.f : 0.3f;
            const float base = l.y + tall * 0.5f;
            auto y = [&](float x) { return base - tall * jlimit(-1.f, 1.f, valueAt(l, x)); };
            auto strong = [&](float x) { float a = 0; for (const auto& d : l.drops) a = jmax(a, pullOf(l, d, x)); return a; };
            for (float x = kX0; x < l.end; x += 1.f / c.s) if (const float v = y(x); v < base - 0.3f) c.block(x, v, x + 1.f / c.s, base, col, 0.16f * strong(x) * fade);
            c.along(66.f, l.end, 1.4f, col, y, [&](float x) { return (least + (1 - least) * strong(x)) * fade; });
            for (const auto& d : l.drops) {
                if (d.onto >= 0) {
                    const auto to = std::find_if(view.begin(), view.end(), [&](const Lane& o) { return o.source == d.onto; }); if (to == view.end()) continue;
                    const float toBase = to->y + tall * 0.5f, end = toBase - tall * jlimit(-1.f, 1.f, valueAt(*to, d.offset)), from = y(d.offset);
                    c.block(d.offset - 0.6f, jmin(from, end), d.offset + 0.6f, jmax(from, end), col, 0.85f); c.spot({ d.offset, end }, 2.6f, col, 1.f);
                    continue;
                }
                if (d.station >= 0) {
                    const auto& s = stations[z(d.station)]; const float x = s.x + d.offset, a = (least + (1 - least) * pullOf(l, d, x)) * fade;
                    float to = s.top;                                            // a filter hangs by its corner
                    if (s.kind == KFilter) to = bandY(jlimit(0.f, (float) kBands - 1, hzBand(s.known ? s.drawn.cutoff : 1000.f)), s.top, s.bottom);
                    c.block(x - 0.6f, y(x), x + 0.6f, to, col, a); c.spot({ x, to }, 3.f, col, jmin(1.f, a + 0.2f * fade));
                    continue;
                }
                const auto& s = springs[z(d.spring)]; const float x = kX0 - 13.f - (view.size() > 6 ? 2.8f : 4.f) * (float) (view.size() - 1 - n), a = (least + (1 - least) * pullOf(l, d, kX0)) * fade;
                const float to = (s.top + s.bottom) * 0.5f + jmin(3.5f, (s.bottom - s.top - 8) / (float) view.size()) * ((float) n - 0.5f * (float) (view.size() - 1));
                c.block(x - 0.6f, y(kX0), x + 0.6f, to, col, a); c.block(x - 0.6f, to - 0.6f, kX0 - 2, to + 0.6f, col, a); c.spot({ kX0 - 2, to }, 2.4f, col, jmin(1.f, a + 0.2f * fade));
            }
        }
    }

    // ---------------------------------------------------------------- in words
    static String decibels(float d) { const int n = juce::roundToInt(std::abs(d)); return (d < 0 ? String::charToString((juce::juce_wchar) 0x2212) : String("+")) + String(n) + " dB"; }
    static String hertz(float hz) { return hz < 995.f ? String(juce::roundToInt(hz < 100.f ? hz : std::round(hz / 10.f) * 10.f)) + " Hz" : (hz < 9950.f ? String(hz / 1000.f, 1).replace(".0", "") : String(juce::roundToInt(hz / 1000.f))) + " kHz"; }
    static float power(float g) { return g <= 0 ? 0.f : std::exp2((g * kDb - 72.f) * 0.33219281f); }

    // What a filter or effect does to the sound that is passing it, measured in front of and behind it.
    String facts(const Station& s) {
        const auto k = jmin(step, (int64_t) std::floor(timeAt(s.x) / kStep)); const float* in = lightAt(s.in, k); const float* out = lightAt(s.out, k);
        float before = 0, after = 0; for (int i = 0; i < kBands; ++i) { before += power(in[i]); after += power(out[i]); }
        if (jmax(before, after) < 1e-6f) return {};
        if (s.kind == KFilter) {
            // One that keeps moving is described by what it did in the last second, or nobody could read the numbers.
            float lowest = s.drawn.cutoff, highest = lowest; const auto until = (int64_t) std::floor(timeAt(s.x) / kStep * kFine);
            for (int64_t j = jmax(until - kFine * 66, fineStep - kMoments + 2); j <= until; ++j) if (const auto& m = momentAt(j); m.sounding) { lowest = jmin(lowest, m.filter[z(s.index)].cutoff); highest = jmax(highest, m.filter[z(s.index)].cutoff); }
            const bool sweeps = highest > lowest * 1.6f;
            // measured above and below round frequencies clear of the corner
            float above = 16000, below = 50; for (const float hz : { 8000.f, 4000.f, 2000.f, 1000.f, 500.f, 200.f }) if (hz > lowest * 1.5f) above = hz;
            for (const float hz : { 100.f, 200.f, 500.f, 1000.f, 2000.f, 4000.f }) if (hz < highest / 1.5f) below = hz;
            float most[2] { -99, -99 }, least[2] { 99, 99 };
            for (int64_t j = sweeps ? jmax(k - 66, step - kKept + 2) : k; j <= k; ++j) {
                const float* p = lightAt(s.in, j); const float* q = lightAt(s.out, j); float t[4] {};
                for (int i = 0; i < kBands; ++i) { const float hz = bandHz((float) i); if (hz < below) { t[0] += power(p[i]); t[1] += power(q[i]); } if (hz > above) { t[2] += power(p[i]); t[3] += power(q[i]); } }
                for (const int e : { 0, 1 }) if (t[2 * e] > 1e-6f) { const float d = 10.f * std::log10(t[2 * e] / jmax(1e-7f, t[2 * e + 1])); most[e] = jmax(most[e], d); least[e] = jmin(least[e], d); }
            }
            const int e = most[1] >= most[0] ? 1 : 0, d = juce::roundToInt(most[e]);
            const String part = e == 1 ? "above " + hertz(above) : "below " + hertz(below);
            if (d < 2) return "Right now it lets nearly everything through.";
            if (sweeps && most[e] - least[e] > 3.f) return "Where it closes furthest it takes " + String(d) + " dB off everything " + part + "; where it opens furthest, " + (least[e] < 1.f ? String("nothing") : String(juce::roundToInt(least[e])) + " dB") + ".";
            const int o = juce::roundToInt(most[1 - e]);
            return "Right now it takes " + String(d) + " dB off everything " + part + (o >= 2 ? " and " + String(o) + " dB off everything " + (e == 1 ? "below " + hertz(below) : "above " + hertz(above)) : String()) + ".";
        }
        if (before < 1e-6f || before < after * 1e-3f) return "The sound going in is over; what comes out is still ringing on.";
        int up = -1, down = -1; float more = 0, less = 0;                        // where the change matters most: large, and in a part that can be heard
        for (int i = 0; i < kBands; ++i) if (const float g = jmax(in[i], out[i]), d = s.lean[z(i)], w = d * g * g; std::abs(d) > 1.5f && g > 0.2f) { if (w > more) { more = w; up = i; } if (w < less) { less = w; down = i; } }
        const float all = 10.f * std::log10(after / before);
        if (std::abs(all) < 0.75f && up < 0 && down < 0) return "Right now it changes very little.";
        String t = std::abs(all) < 0.75f ? String("Right now the level stays the same") : "Right now it makes the sound " + String(juce::roundToInt(std::abs(all))) + " dB " + (all > 0 ? "louder" : "quieter");
        if (up >= 0) t << ": " << decibels(s.lean[z(up)]) << " around " << hertz(bandHz((float) up));
        if (down >= 0) t << (up >= 0 ? ", " : ": ") << decibels(s.lean[z(down)]) << " around " << hertz(bandHz((float) down));
        return t + ".";
    }
    static const char* purpose(int u) {
        static constexpr const char* n[P::kNumFx] {
            "Hyper adds detuned copies, which makes the sound wider and thicker.", "Distortion bends the peaks of the wave, which makes new tones above the old ones.",
            "The flanger adds a copy with a tiny, moving delay: a row of notches sweeps through the sound.", "The phaser moves a few notches through the sound.",
            "The chorus adds copies that waver slightly in pitch.", "The delay repeats the sound as echoes.", "The compressor evens out loud and quiet.", "The reverb puts the sound into a room.",
            "The equalizer turns ranges of frequencies up or down.", "The FX filter holds back part of the frequencies of everything that comes in.",
            "The bitcrusher makes the wave coarser, which adds rough high tones.", "The tremolo turns the level up and down.", "The frequency shifter moves every tone by the same number of hertz.", "Utility sets width, position and level.",
            "The second distortion bends what the first one and everything after it have made.", "The second FX filter holds back part of the frequencies once more.",
            "The disperser delays low and high tones differently, which turns every cycle into a tiny chirp.",
            "The mouth lets through what a mouth of a certain shape would, and goes from shape to shape.",
            "The grinder distorts the sound up to three times; in between it filters it and lifts what is quiet."
        };
        return n[u];
    }
    // The strongest cause among some parameters, as a sentence. Empty if nothing moves them.
    String strongest(const std::vector<int>& params) const {
        String text; float best = 0;
        for (const int p : params) if (p == kLoudness || ! ctx.proc.routesTo(p).empty()) for (const auto& c : influence.causes(p)) if (c.weight > best) { best = c.weight; text = c.text; }
        return text;
    }
    static String names(const std::vector<String>& v) { String t; for (size_t i = 0; i < v.size(); ++i) t << (i == 0 ? "" : (i + 1 == v.size() ? " and " : ", ")) << v[i]; return t; }

    void caption() {
        if (! watch.events().empty()) due = 0;                                   // a note began or ended
        if (--due > 0) return;
        due = 6;                                                                 // five times a second: numbers stay readable
        switch (focus.kind) {
            case Focus::Spring: return sayOf(springs[z(focus.index)]);
            case Focus::Station: return sayOf(stations[z(focus.index)]);
            case Focus::Thread: return sayOf(focus.index);
            case Focus::Water: return sayHere();
            case Focus::None: break;
        }
        String held; float most = 0;                                             // what is being turned speaks for itself
        for (const auto& l : view) if (hands[z(l.source)].left > 0) for (const int q : topics) for (const auto& c : influence.causes(q, true)) if ((c.source == l.source || c.scaledBy == l.source) && c.weight >= most) { most = c.weight; held = c.text; }
        if (held.isNotEmpty()) return say(held, kKey);
        if (! watch.sounding() || still >= 9) {
            const auto fx = activeFx(); std::vector<String> tails; for (const int u : { P::FxDelay, P::FxReverb }) if (std::find(fx.begin(), fx.end(), (int) u) != fx.end()) tails.push_back(u == P::FxDelay ? "the delay" : "the reverb");
            if (clock - heardAt < 0.1 && ! tails.empty()) return say("The note is over. What still flows is the tail of " + names(tails) + ".", kKey);
            if (clock - heardAt < 1.0) return say("The note is over; what is left of it is on its way to the output.", kKey);
            if (springs.empty()) return say("Every oscillator is off, so nothing flows.", "Switch on an oscillator, the sub or the noise.");
            return say("Play a note: the sound runs from the left through every filter and effect to the output.", kKey);
        }
        // What is going on: the envelope while it shapes the note's start and end, else whatever moves the sound most.
        const auto& v = watch.latest().voices[0];
        const bool shaping = v.stage == Envelope::Attack || v.stage == Envelope::Release || v.stage == Envelope::Delay;
        if (topics.empty() || shaping) { topic = kLoudness; chosenAt = clock; }
        else if (clock - chosenAt > 2.5 || topic == kNoParam || topic == kLoudness) {
            float best = 0; topic = kLoudness;
            for (const int p : topics) for (const auto& c : influence.causes(p)) if (const float w = c.weight * (c.moving ? 1.f : 0.3f); w > best) { best = w; topic = p; }
            if (best < 0.02f) topic = kLoudness;
            chosenAt = clock;
        }
        int st; std::vector<int> at; whereIs(topic, st, at);
        const String more = st >= 0 && (stations[z(st)].kind == KFilter || stations[z(st)].kind == KEffect) ? facts(stations[z(st)]) : String();
        say(influence.sentence(topic), more.isEmpty() ? String(kKey) : more);
    }
    static constexpr const char* kKey = "Low frequencies at the bottom, high at the top; brighter is louder. Point at anything to see what moves it.";

    void sayOf(const Spring& s) {
        const String cause = strongest(paramsOf(focus)), what = s.name + " plays " + s.type + ".";
        const float* w = shareAt(MixOut, step, s.id); const float* o = lightAt(TapOut, step); float all = 0, own = 0;
        for (int i = 0; i < kBands; ++i) { all += power(o[i]); own += power(o[i]) * w[i]; }
        const String where = s.route == RouteDirect ? "It goes straight to the output, around the effects." : (s.route == RouteFx ? "It goes around the main filter, straight to the effects." : String());
        const String part = all < 1e-6f ? String("Its colour shows where it ends up in the sound.") : "Its colour shows where it ends up: about " + String(juce::roundToInt(100.f * own / all)) + " % of what comes out.";
        say(cause.isEmpty() ? what + " Nothing moves it." : cause, (cause.isEmpty() ? String() : what + " ") + part + (where.isEmpty() ? "" : " " + where));
    }
    void sayOf(const Station& s) {
        const auto params = paramsOf(focus);
        if (s.kind == KAmp) {
            const auto c = influence.causes(kLoudness);
            return say(c.empty() ? String("The amp opens and closes with Env 1: that is where a note gets its loudness.") : c[0].text, c.size() > 1 ? c[1].text : String("The shutter is as far open as the note is loud; it treats all frequencies alike."));
        }
        const String cause = strongest(params);
        if (s.kind == KVolume) {
            const float held = -gainToDb(watch.latest().limiter);
            return say("The volume is at " + influence.value(P::glo(P::GloVolume), influence.liveNorm(P::glo(P::GloVolume))) + (held > 0.3f ? ", and the limiter holds the peaks down by " + String(held, 1) + " dB." : "."), cause.isEmpty() ? String("What comes out here is what you hear.") : cause);
        }
        const String fact = facts(s);
        if (s.kind == KFilter) return say(cause.isEmpty() ? influence.sentence(s.index == 3 ? P::filt(P::FltCutoff) : P::osc(s.index, P::OscCutoff)) : cause, fact.isEmpty() ? s.type + ": where the line leans left, those frequencies are held back." : s.type + ". " + fact);
        say(purpose(s.index), fact + (cause.isEmpty() ? String() : (fact.isEmpty() ? "" : " ") + cause));
    }
    void sayOf(int source) {
        String text; std::vector<String> also; float best = 0;
        if (source == SrcEnv1) { const auto c = influence.causes(kLoudness); text = c.empty() ? String("Env 1 shapes how loud every note is from start to end.") : c[0].text; best = 9; }
        int mine = source == SrcEnv1 ? kLoudness : kNoParam;
        for (const int s : ctx.proc.routesFrom(source)) if (ctx.proc.route(s).source == source) for (const auto& c : influence.causes(ctx.proc.route(s).dest, true)) if (c.slot == s && c.weight > best) { best = c.weight; text = c.text; mine = ctx.proc.route(s).dest; }
        for (const int p : influence.movedBy(source)) if (p != mine && also.size() < 5) also.push_back(Influence::name(p));
        if (text.isEmpty()) text = "Play a note to see what " + threadName(source) + " does.";
        say(text, also.empty() ? String("Its line runs on the same clock as the sound below it.") : "It also moves " + names(also) + ".");
    }
    void sayHere() {
        const auto& r = ribbons[z(focus.index)]; const auto b = spanAt(r, mouse.x);
        const float band = jlimit(0.f, (float) kBands - 1, (b.bottom - mouse.y) / (b.bottom - b.top) * (float) kBands - 0.5f); const int i = (int) band;
        int tap = r.tap; const Station* last = nullptr; for (const int q : r.stations) if (mouse.x > stations[z(q)].x) { last = &stations[z(q)]; tap = last->out; }
        const auto k = (int64_t) std::floor(timeAt(mouse.x) / kStep); const float g = lightAt(tap, k)[i];
        const String where = tap == TapOut ? String("At the output") : tap == TapDirect ? String("Around the effects") : last != nullptr ? "After " + (last->kind == KEffect ? String(last->name).toLowerCase().replace("eq", "the EQ") : (last->index == 3 ? String("the main filter") : String("its filter")))
                                 : tap == TapFxIn ? String("After the amp") : tap == TapMainIn ? String("Before the main filter") : springs[z(jmin(focus.index, (int) springs.size() - 1))].name;
        int who = -1; float most = 0; if (r.mix >= kMixes) who = r.mix - kMixes; else for (const auto& s : springs) if (const float w = shareAt(r.mix, k, s.id)[i]; w > most) { most = w; who = s.id; }
        String text = where + ", at " + hertz(bandHz(band)) + ": ";
        if (g <= 0.02f) text << "nothing there."; else { text << decibels(g * kDb - 72.f - 0.25f * ((float) i - 67.7f)); if (r.mix < kMixes) for (const auto& s : springs) if (s.id == who) text << ", mostly from " << s.name; text << "."; }
        say(text, "The height is the pitch of a tone, its brightness how loud it is there.");
    }

    std::vector<int> key;
    std::vector<Spring> springs; std::vector<Station> stations; std::vector<Ribbon> ribbons; std::vector<Lane> lanes; std::vector<int> taps;
    float lanesHeight = 34, firstBend = 0; int lastMain = TapFxIn;
    static constexpr float kTop = 2.f, kDim = 0.22f; static constexpr size_t kMaxLanes = 8;
    struct Lit { int ribbon; float x0, x1; };
    Focus focus; Pt mouse { -1, -1 }; std::vector<Lane> view; std::vector<Lit> lit; std::vector<char> litStation, litSpring; bool nothing = false;           // nothing: no thread reaches what is pointed at
    int due = 0, topic = kNoParam; double chosenAt = 0; std::vector<int> topics;                             // the caption

    static constexpr double kLinger = 1.5;                           // seconds until everything has left the picture
    double clock = 10, behind = 0, heardAt = 0, lively = 0; int still = 0;
    int64_t step = (int64_t) (10 / kStep), fineStep = (int64_t) (10 / kStep) * kFine;
    std::vector<float> light, share, tint; std::array<Bands, kNumTaps> raw {}; std::vector<Moment> moments;
    std::array<Bands, kSprings> made {}; std::array<float, kSprings> whole {}; std::array<Ink, kSprings> springInk {};
    std::array<Hand, kNumSources> hands;
    std::array<Wave, kSprings> springWaves; std::array<Wave, 64> outWaves; int outNext = 0; float lastPitch = 60;

    std::array<float, 1024> body {}, hot {}; std::array<std::array<float, 2>, 512> together {};        // by how far two levels are apart: the louder one's part of the power, and what the other adds to it
    juce::Image frame; std::vector<uint32_t> rest, column; std::vector<float> joined; float stillScale = 0; bool fresh = false;
};

} // namespace
std::unique_ptr<Visual> makeRiver(Ctx& c, Watch& w) { return std::make_unique<River>(c, w); }
} // namespace ui::viz
