#pragma once
#include "Context.h"

namespace ui {

// One complete interface. Fixed design size; the editor scales it.
class Layout : public juce::Component {
public:
    explicit Layout(Ctx& c) : ctx(c) {}
    void paint(juce::Graphics& g) override { ctx.theme.paintBackground(g, getLocalBounds().toFloat()); }
    // Every distinct screen, so screenshots and tests can reach all of them.
    virtual juce::StringArray pages() const { return { "Main" }; }
    virtual void showPage(int) {}
protected:
    Ctx& ctx;
};

struct LayoutInfo {
    const char* name;
    const char* blurb;
    int width, height;
    std::unique_ptr<Theme> (*makeTheme)();
    std::unique_ptr<Layout> (*make)(Ctx&);
};

constexpr int kNumLayouts = 5;
const std::array<LayoutInfo, kNumLayouts>& layouts();                    // the user's choice is saved as an index into this: never reorder, only append
constexpr std::array<int, kNumLayouts> kLayoutMenu { 3, 0, 1, 2, 4 };    // order in the menu; the first is what a new user sees
constexpr int kDefaultLayout = kLayoutMenu[0];

LayoutInfo classicLayout();    // layouts/Classic.cpp
LayoutInfo flowLayout();       // layouts/Flow.cpp
LayoutInfo consoleLayout();    // layouts/Console.cpp
LayoutInfo stageLayout();      // layouts/Stage.cpp
LayoutInfo gridLayout();       // layouts/Grid.cpp

} // namespace ui
