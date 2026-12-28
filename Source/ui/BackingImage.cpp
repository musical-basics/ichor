#include "BackingImage.h"

namespace ui {

void BackingImage::paint(juce::Graphics& g) {
    const float scale = juce::jmax(0.05f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto all = owner.getLocalBounds();
    const auto pixels = [scale](int length) { return juce::jmax(1, (int) std::ceil((float) length * scale - 0.01f)); };
    const int w = pixels(all.getWidth()), h = pixels(all.getHeight());
    if (image.isNull() || image.getWidth() != w || image.getHeight() != h || std::abs(scale - imageScale) > 1e-5f) {
        image = juce::Image(juce::Image::RGB, w, h, false);
        imageScale = scale;
        stale = { all };
    }
    for (const auto& r : std::exchange(stale, {})) {                         // painting may ask for more, which belongs to the next frame
        juce::Graphics part(image);
        if (! part.reduceClipRegion((r.toFloat() * scale).getSmallestIntegerContainer())) continue;      // whole pixels, or odd zooms leave seams
        part.addTransform(juce::AffineTransform::scale(scale));
        owner.paintEntireComponent(part, true);
    }
    g.setOpacity(1.f);
    g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);       // one to one
    g.drawImageTransformed(image, juce::AffineTransform::scale(1.f / scale));
}

bool BackingImage::invalidate(const juce::Rectangle<int>& area) {
    const auto size = [](const juce::Rectangle<int>& r) { return r.getWidth() * r.getHeight(); };
    auto r = area.expanded(1);
    for (size_t i = 0; i < stale.size();) {                                  // neighbours are cheaper drawn together
        const auto both = r.getUnion(stale[i]);
        if (size(both) > size(r) + size(stale[i]) + 1500) { ++i; continue; }
        r = both; stale.erase(stale.begin() + (std::ptrdiff_t) i); i = 0;
    }
    stale.push_back(r);
    return true;
}

} // namespace ui
