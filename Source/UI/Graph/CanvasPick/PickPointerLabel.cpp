// PickPointerLabel.cpp -- the pointer's label: a small piece of popover ground that follows the pointer and fades.

#include "PickPointerLabel.h"

#include "UI/Graph/ModDot/ModDotPalette.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {
constexpr int kLabelMargin = synth::theme::kPopoverShadowReach; // the shadow's room; no press reaches the label at all
constexpr int kLabelOffsetX = 15, kLabelOffsetY = 18;           // clear of the crosshair
constexpr int kPadX = 8, kPadY = 5;
constexpr float kRadius = 6.0f;
} // namespace

PickPointerLabel::PickPointerLabel() {
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    setComponentID("pickPointerLabel");
    synth::theme::markPopoverSurface(*this);
    setAlpha(0.0f);
    fade_.onFrame = [this] { setAlpha(fade_.value()); };
    setVisible(false);
}

juce::Font PickPointerLabel::font() const { return juce::Font(juce::FontOptions(12.0f)); }

void PickPointerLabel::showAt(const juce::String& text, juce::Point<int> at) {
    if (text.isEmpty()) {
        hide();
        return;
    }
    if (text != text_) {
        text_ = text;
        setTitle(text);
        repaint();
    }
    const int w = juce::GlyphArrangement::getStringWidthInt(font(), text_) + 2 * kPadX + 1;
    const int h = juce::roundToInt(font().getHeight()) + 2 * kPadY;
    juce::Rectangle<int> panel(at.x + kLabelOffsetX, at.y + kLabelOffsetY, w, h);
    if (auto* parent = getParentComponent()) {
        // At the bottom it goes above the pointer instead of being pushed under it.
        if (panel.getBottom() > parent->getHeight())
            panel.setY(at.y - kPadY - h);
        panel = panel.constrainedWithin(parent->getLocalBounds());
    }
    setBounds(panel.expanded(kLabelMargin));
    setVisible(true);
    fade_.onSettled = nullptr;
    fade_.setShown(true);
    setAlpha(fade_.value());
}

void PickPointerLabel::hide() {
    if (!fade_.isShown())
        return;
    fade_.onSettled = [this] { setVisible(false); };
    fade_.setShown(false);
    setAlpha(fade_.value());
    if (!fade_.isFading())
        setVisible(false);
}

void PickPointerLabel::paint(juce::Graphics& g) {
    const auto panel = getLocalBounds().reduced(kLabelMargin);
    juce::Path outline;
    outline.addRoundedRectangle(panel.toFloat(), kRadius);
    synth::theme::drawPopoverShadow(g, outline);
    synth::theme::paintPopoverPanel(g, outline, synth::theme::themeOf(*this));
    g.setColour(modDotPaletteFor(*this).text);
    g.setFont(font());
    g.drawText(text_, panel, juce::Justification::centred, false);
}

} // namespace synth::ui
