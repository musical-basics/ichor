#include "Layout.h"

namespace ui {

const std::array<LayoutInfo, kNumLayouts>& layouts() {
    static const std::array<LayoutInfo, kNumLayouts> l { classicLayout(), flowLayout(), consoleLayout(), stageLayout(), gridLayout() };
    return l;
}

} // namespace ui
