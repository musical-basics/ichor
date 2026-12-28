#pragma once
#include "PluginProcessor.h"
#include "ui/Layout.h"

class IchorEditor final : public juce::AudioProcessorEditor, public juce::DragAndDropContainer, private juce::Timer {
public:
    explicit IchorEditor(IchorProcessor&);
    ~IchorEditor() override;
    void resized() override;
    void paint(juce::Graphics& g) override { g.fillAll(juce::Colours::black); }
    void setLayout(int index);
    int layoutIndex() const { return current; }
    ui::Layout* layout() { return view.get(); }
    void tick() { clock.tick(); }          // for offline rendering
    ui::Selection& selected() { return selection; }

private:
    void timerCallback() override {
        const bool showing = isShowing();
        if (showing && ! wasShowing && view != nullptr) view->repaint();       // moves made while hidden were not recorded
        wasShowing = showing;
        if (showing) clock.tick();
    }
    IchorProcessor& proc;
    juce::SharedResourcePointer<Settings> settings;
    ui::FrameClock clock;
    ui::Selection selection;
    int current = -1; bool wasShowing = false;
    std::unique_ptr<ui::Theme> theme;
    std::unique_ptr<ui::Ctx> ctx;
    std::unique_ptr<juce::LookAndFeel_V4> menus;      // popup menus, tooltips and text editors in theme colours
    std::unique_ptr<ui::Layout> view;
    juce::TooltipWindow tips { this, 600 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(IchorEditor)
};
