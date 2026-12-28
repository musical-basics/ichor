#include "Layout.h"

namespace ui {

// Weak placeholders keep the plugin buildable while a layout is missing; each layouts/*.cpp overrides its own.
#define ICHOR_PLACEHOLDER(fn, label) \
    __attribute__((weak)) LayoutInfo fn() { \
        return { label, "Not built", 1180, 760, [] { return std::make_unique<Theme>(); }, [](Ctx& c) { return std::make_unique<Layout>(c); } }; \
    }
ICHOR_PLACEHOLDER(classicLayout, "Classic")
ICHOR_PLACEHOLDER(flowLayout, "Flow")
ICHOR_PLACEHOLDER(consoleLayout, "Console")
ICHOR_PLACEHOLDER(stageLayout, "Stage")
ICHOR_PLACEHOLDER(gridLayout, "Grid")
#undef ICHOR_PLACEHOLDER

const std::array<LayoutInfo, kNumLayouts>& layouts() {
    static const std::array<LayoutInfo, kNumLayouts> l { classicLayout(), flowLayout(), consoleLayout(), stageLayout(), gridLayout() };
    return l;
}

} // namespace ui
