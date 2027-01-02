// DestructiveRow.cpp -- see DestructiveRow.h.

#include "DestructiveRow.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"

namespace synth::ui {

namespace {
constexpr float kHoverAlpha = 0.16f;

bool endsWithLineOrDestructive(const juce::PopupMenu& menu) {
    bool result = true; // an empty menu needs no line
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        result = it.getItem().isSeparator || it.getItem().colour == kDestructiveRowMarker;
    return result;
}
} // namespace

juce::Colour destructiveInk(const synth::theme::Theme& theme) {
    const auto ground = synth::theme::windowBackgroundFor(theme);
    const auto hovered = ground.overlaidWith(destructiveHoverFill(theme));
    return synth::theme::nudgeToReadable(theme.colors.error, {ground, hovered});
}

juce::Colour destructiveHoverFill(const synth::theme::Theme& theme) {
    return theme.colors.error.withAlpha(kHoverAlpha);
}

void paintBinGlyph(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour ink) {
    const float side = juce::jmin(area.getWidth(), area.getHeight());
    const auto square = area.withSizeKeepingCentre(side, side);
    const float unit = side / 14.0f;
    const auto at = [&](float x, float y) {
        return juce::Point<float>(square.getX() + x * unit, square.getY() + y * unit);
    };
    juce::Path bin;
    // Lid, with its handle above it.
    bin.startNewSubPath(at(2.0f, 3.8f));
    bin.lineTo(at(12.0f, 3.8f));
    bin.startNewSubPath(at(5.2f, 3.8f));
    bin.lineTo(at(5.2f, 2.0f));
    bin.lineTo(at(8.8f, 2.0f));
    bin.lineTo(at(8.8f, 3.8f));
    // Body and its two ribs.
    bin.startNewSubPath(at(3.2f, 3.8f));
    bin.lineTo(at(3.9f, 12.2f));
    bin.lineTo(at(10.1f, 12.2f));
    bin.lineTo(at(10.8f, 3.8f));
    bin.startNewSubPath(at(5.8f, 6.2f));
    bin.lineTo(at(5.9f, 9.8f));
    bin.startNewSubPath(at(8.2f, 6.2f));
    bin.lineTo(at(8.1f, 9.8f));
    g.setColour(ink);
    g.strokePath(bin, juce::PathStrokeType(1.2f * unit, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::PopupMenu::Item destructiveItem(juce::PopupMenu::Item item) {
    item.colour = kDestructiveRowMarker;
    return item;
}

void addDestructiveItem(juce::PopupMenu& menu, juce::PopupMenu::Item item) {
    if (!endsWithLineOrDestructive(menu))
        menu.addSeparator();
    menu.addItem(destructiveItem(std::move(item)));
}

void addDestructiveItem(juce::PopupMenu& menu, int itemId, const juce::String& text, bool enabled) {
    juce::PopupMenu::Item item(text);
    item.itemID = itemId;
    item.isEnabled = enabled;
    addDestructiveItem(menu, std::move(item));
}

void addDestructiveItem(juce::PopupMenu& menu, const juce::String& text, std::function<void()> action, bool enabled) {
    juce::PopupMenu::Item item(text);
    item.itemID = -1; // what PopupMenu::addItem gives an action-only row
    item.isEnabled = enabled;
    item.action = std::move(action);
    addDestructiveItem(menu, std::move(item));
}

} // namespace synth::ui
