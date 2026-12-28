#include "PluginEditor.h"
#include "ui/BackingImage.h"

namespace {
class MenuLook final : public juce::LookAndFeel_V4 {
public:
    explicit MenuLook(const ui::Theme& t) : theme(t) {
        setColour(juce::PopupMenu::backgroundColourId, t.raised);
        setColour(juce::PopupMenu::textColourId, t.text);
        setColour(juce::PopupMenu::headerTextColourId, t.textDim);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, t.accent);
        setColour(juce::PopupMenu::highlightedTextColourId, t.accent.contrasting(0.9f));
        setColour(juce::TooltipWindow::backgroundColourId, t.raised);
        setColour(juce::TooltipWindow::textColourId, t.text);
        setColour(juce::TooltipWindow::outlineColourId, t.line);
        setColour(juce::TextEditor::backgroundColourId, t.display);
        setColour(juce::TextEditor::textColourId, t.text);
        setColour(juce::TextEditor::outlineColourId, t.line);
        setColour(juce::TextEditor::focusedOutlineColourId, t.accent);
        setColour(juce::TextEditor::highlightColourId, t.accent.withAlpha(0.35f));
        setColour(juce::TextEditor::highlightedTextColourId, t.text);
        setColour(juce::CaretComponent::caretColourId, t.accent);
        setColour(juce::ScrollBar::thumbColourId, t.line);
        setColour(juce::Label::textColourId, t.text);
        setColour(juce::Label::textWhenEditingColourId, t.text);
        setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        setColour(juce::AlertWindow::backgroundColourId, t.panel);
        setColour(juce::AlertWindow::textColourId, t.text);
        setColour(juce::AlertWindow::outlineColourId, t.line);
        setColour(juce::TextButton::buttonColourId, t.raised);
        setColour(juce::TextButton::textColourOffId, t.text);
        setColour(juce::ComboBox::backgroundColourId, t.raised);
        setColour(juce::ComboBox::textColourId, t.text);
        setColour(juce::ComboBox::outlineColourId, t.line);
    }
    juce::Font getPopupMenuFont() override { return theme.font(14.f); }
    juce::Font getLabelFont(juce::Label& l) override { return l.getFont(); }
private:
    const ui::Theme& theme;
};
constexpr float kMinZoom = 0.6f, kMaxZoom = 2.0f;
}

IchorEditor::IchorEditor(IchorProcessor& p) : AudioProcessorEditor(p), proc(p) {
    setResizable(true, true);
    setLayout(settings->file().getIntValue("layout", ui::kDefaultLayout));
    startTimerHz(30);
}

IchorEditor::~IchorEditor() { stopTimer(); view.reset(); setLookAndFeel(nullptr); }

void IchorEditor::setLayout(int index) {
    index = juce::jlimit(0, ui::kNumLayouts - 1, index);
    if (index == current) return;
    view.reset();                               // widgets hold references to theme and ctx
    setLookAndFeel(nullptr);
    current = index;
    const auto& info = ui::layouts()[(size_t) index];
    theme = info.makeTheme();
    ctx.reset(new ui::Ctx { proc, *theme, clock, selection,
        [this](int i) {
            settings->file().setValue("layout", i);
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<IchorEditor>(this), i] { if (safe) safe->setLayout(i); });
        },
        [this] { return current; } });
    menus = std::make_unique<MenuLook>(*theme);
    setLookAndFeel(menus.get());
    view = info.make(*ctx);
    view->setSize(info.width, info.height);
    view->setOpaque(true);                      // every layout paints its whole background
    view->setCachedComponentImage(new ui::BackingImage(*view));      // owned by the view
    addAndMakeVisible(*view);
    view->toBack();

    const float zoom = juce::jlimit(kMinZoom, kMaxZoom, (float) settings->file().getDoubleValue("zoom", 1.0));
    setResizeLimits((int) ((float) info.width * kMinZoom), (int) ((float) info.height * kMinZoom),
                    (int) ((float) info.width * kMaxZoom), (int) ((float) info.height * kMaxZoom));
    getConstrainer()->setFixedAspectRatio((double) info.width / info.height);
    setSize(juce::roundToInt((float) info.width * zoom), juce::roundToInt((float) info.height * zoom));
    resized();
}

void IchorEditor::resized() {
    if (view == nullptr) return;
    const auto& info = ui::layouts()[(size_t) current];
    const float zoom = (float) getWidth() / (float) info.width;
    view->setTransform(juce::AffineTransform::scale(zoom));
    view->setBounds(0, 0, info.width, info.height);
    if (isShowing()) settings->file().setValue("zoom", zoom);
}
