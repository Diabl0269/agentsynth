// CardLayoutEditBar.cpp -- Preset, Apply to, Cancel and Done, as a tab on the card's top edge.
#include "CardLayoutEditBar.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

CardLayoutEditBar::CardLayoutEditBar() {
    setTitle("Layout editing");
    setFocusContainerType(FocusContainerType::focusContainer);
    preset_.setTitle("Preset");
    preset_.setTooltip("Save, load or reset this card's layout");
    preset_.onClick = [this] {
        if (onPreset)
            onPreset();
    };
    applyTo_.setTitle("Apply to");
    applyTo_.setTooltip("Choose which cards this layout changes");
    applyTo_.onClick = [this] {
        if (onApplyTo)
            onApplyTo();
    };
    cancel_.setTitle("Cancel");
    cancel_.setTooltip("Undo everything since Edit layout (Esc)");
    cancel_.onClick = [this] {
        if (onCancel)
            onCancel();
    };
    done_.setTitle("Done");
    done_.setTooltip("Keep the layout");
    done_.onClick = [this] {
        if (onDone)
            onDone();
    };
    addAndMakeVisible(preset_);
    addAndMakeVisible(applyTo_);
    addAndMakeVisible(cancel_);
    addAndMakeVisible(done_);
}

// Done is the primary action: the accent fill, with the text every accent-filled button has.
void CardLayoutEditBar::parentHierarchyChanged() { lookAndFeelChanged(); }

void CardLayoutEditBar::lookAndFeelChanged() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    done_.setColour(juce::TextButton::buttonColourId, colours.accent);
    done_.setColour(juce::TextButton::textColourOffId, done_.findColour(juce::TextButton::textColourOnId));
}

// Opaque in the card's own colour, rounded at the top only: its square foot overlaps the card's top edge, so the two
// read as one piece. The outline is the holder's.
void CardLayoutEditBar::paint(juce::Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    juce::Path fill;
    fill.addRoundedRectangle(area.getX(), area.getY(), area.getWidth(), area.getHeight(), kCornerRadius, kCornerRadius,
                             true, true, false, false);
    g.setColour(synth::theme::themeOf(*this).colors.surface);
    g.fillPath(fill);
}

void CardLayoutEditBar::resized() {
    auto area = getLocalBounds().reduced(8, 0).withY((kTabHeight - kButtonHeight) / 2).withHeight(kButtonHeight);
    done_.setBounds(area.removeFromRight(kButtonWidth));
    area.removeFromRight(kGap);
    cancel_.setBounds(area.removeFromRight(kButtonWidth));
    area.removeFromRight(kGap);
    applyTo_.setBounds(area.removeFromRight(kApplyToWidth));
    area.removeFromRight(kGap);
    preset_.setBounds(area.removeFromRight(kPresetWidth));
}

CardLayoutEditTab::CardLayoutEditTab(CardLayoutEditBar& bar)
    : bar_(bar) {
    setInterceptsMouseClicks(false, true);
    addAndMakeVisible(bar_);
}

juce::Rectangle<int> CardLayoutEditTab::restingBarBounds() const {
    const int width = std::min(getWidth() - 16, CardLayoutEditBar::kMinWidth);
    return {(getWidth() - width) / 2, kGlow, width, CardLayoutEditBar::kHeight};
}

void CardLayoutEditTab::setShown(float shown) {
    shown_ = juce::jlimit(0.0f, 1.0f, shown);
    resized();
    repaint();
}

void CardLayoutEditTab::resized() {
    const int hidden = juce::roundToInt((1.0f - shown_) * (float)CardLayoutEditBar::kHeight);
    bar_.setBounds(restingBarBounds().translated(0, hidden));
}

// Up the left side, round the two top corners and down the right: open at the foot, where it meets the card's own
// outline: the sides reach down to the line the card draws its own body on.
juce::Path CardLayoutEditTab::outline() const {
    const auto bar = bar_.getBounds().toFloat();
    const float inset = kStroke * 0.5f;
    const float left = bar.getX() + inset, right = bar.getRight() - inset, top = bar.getY() + inset;
    const float foot = (float)kRoom + kCardBodyInset + kStroke * 0.5f;
    const float radius = CardLayoutEditBar::kCornerRadius;
    juce::Path path;
    path.startNewSubPath(left, std::max(foot, top + radius));
    path.lineTo(left, top + radius);
    path.quadraticTo(left, top, left + radius, top);
    path.lineTo(right - radius, top);
    path.quadraticTo(right, top, right, top + radius);
    path.lineTo(right, std::max(foot, top + radius));
    return path;
}

// The glow stops at the card's top edge, so it never washes over the card's title.
void CardLayoutEditTab::paint(juce::Graphics& g) {
    if (shown_ <= 0.0f)
        return;
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(getLocalBounds().withHeight(kRoom));
    auto shape = outline();
    shape.closeSubPath();
    const auto accent = synth::theme::themeOf(*this).colors.accent;
    juce::DropShadow(accent.withAlpha(kGlowAlpha), kGlow, {0, -4}).drawForPath(g, shape);
}

void CardLayoutEditTab::paintOverChildren(juce::Graphics& g) {
    if (shown_ <= 0.0f)
        return;
    g.setColour(synth::theme::themeOf(*this).colors.accent);
    g.strokePath(outline(), juce::PathStrokeType(kStroke));
}

} // namespace synth::ui
