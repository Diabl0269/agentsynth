#include "UI/Layout/ClipEditorHeader.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/Suggested.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

void paintClipsBackChip(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<int> bounds,
                        bool hovered) {
    synth::theme::ChipState state;
    state.hovered = hovered;
    state.raised = true;
    const auto fill = synth::theme::paintChip(g, bounds.toFloat(), theme, state);
    const bool compact = bounds.getWidth() < kClipsBackSlotWidth / 2;
    const auto arrow =
        (compact ? bounds.withSizeKeepingCentre(9, bounds.getHeight()) : bounds.withWidth(9)).reduced(0, 4).toFloat();
    juce::Path path;
    path.addTriangle(arrow.getRight(), arrow.getY(), arrow.getRight(), arrow.getBottom(), arrow.getX(),
                     arrow.getCentreY());
    g.setColour(fill.contrasting(0.9f));
    g.fillPath(path);
    if (compact)
        return;
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    g.drawText("Clips", bounds.withTrimmedLeft(12), juce::Justification::centredLeft, false);
}

void paintClipEditorName(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<int> bounds,
                         const juce::String& name) {
    if (bounds.getWidth() < kClipNameMinWidth)
        return;
    g.setColour(theme.colors.textPrimary);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    g.drawText(name, bounds, juce::Justification::centredLeft, true);
}

ClipsBackButton::ClipsBackButton(const juce::String& tooltip)
    : juce::Button("Back to clips") {
    setTitle("Back to clips");
    setTooltip(tooltip);
    setWantsKeyboardFocus(true);
}

bool ClipsBackButton::keyPressed(const juce::KeyPress& key) {
    if (!isEnabled() || !key.isKeyCode(juce::KeyPress::returnKey))
        return false;
    if (onClick)
        onClick();
    return true;
}

void ClipsBackButton::paintButton(juce::Graphics& g, bool highlighted, bool) {
    paintClipsBackChip(g, synth::theme::themeOf(*this), getLocalBounds(), highlighted);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, 4.0f);
}

HeaderMoreButton::HeaderMoreButton()
    : IconButton("More", synth::theme::Glyph::MenuDots) {
    setTitle("More");
    setTooltip("More controls that do not fit in this header");
    setWantsKeyboardFocus(true);
    setTriggeredByPopupMenuClicks(true);
    onClick = [this] { buildMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this)); };
}

juce::PopupMenu HeaderMoreButton::buildMenu() const {
    juce::PopupMenu menu;
    if (fill)
        fill(menu);
    return menu;
}

void HeaderMoreButton::setSuggested(float amount) {
    if (suggested_ == amount)
        return;
    suggested_ = amount;
    repaint();
}

void HeaderMoreButton::paintOverChildren(juce::Graphics& g) {
    paintSuggestedDot(g, getLocalBounds().toFloat().reduced(4.0f), synth::theme::themeOf(*this), suggested_, false, {});
}

bool HeaderMoreButton::keyPressed(const juce::KeyPress& key) {
    if (!key.isKeyCode(juce::KeyPress::returnKey) || key.getModifiers().isAnyModifierKeyDown())
        return false;
    if (onClick)
        onClick();
    return true;
}

} // namespace synth::ui
