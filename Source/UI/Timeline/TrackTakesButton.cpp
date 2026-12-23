// Concern: the track header's Takes button -- its stacked-lines icon, the count beside it, its lit fill and its words.
#include "UI/Timeline/TrackTakesButton.h"

#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/FrozenTrackLook.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kCorner = 3.0f;
constexpr float kIconSide = 8.0f;     // the stacked lines' square
constexpr float kCountFontPx = 10.0f; // the number's font height
constexpr float kDigitHeight = 7.0f;  // what a digit of that font stands (baseline to top), measured
constexpr float kGap = 3.0f;          // icon to count
constexpr float kPad = 4.0f;          // each side of the content, equal left and right

juce::Font countFont() { return juce::Font(juce::FontOptions(kCountFontPx)); }

// The icon never outgrows the button: the shortest header leaves the button only a few pixels.
float iconSideFor(int height) { return std::min(kIconSide, (float)height); }

float countWidth(const juce::String& text) {
    return std::ceil(juce::GlyphArrangement::getStringWidth(countFont(), text));
}
} // namespace

TrackTakesButton::TrackTakesButton() {
    setComponentID("trackTakesButton");
    setVisible(false); // shown only on a track that has takes
}

juce::String TrackTakesButton::countText(int takes) { return takes > 99 ? juce::String("99+") : juce::String(takes); }

int TrackTakesButton::preferredWidth(int takes, int height) {
    const float icon = iconSideFor(height);
    if (height < kMinHeightForCount)
        return (int)std::ceil(icon + 2.0f * kPad);
    return (int)std::ceil(kPad + icon + kGap + countWidth(countText(takes)) + kPad);
}

// Icon and digits share one centre line: the icon's square and the digits' cap-height box are both centred on the
// button's vertical middle, so the two read as one line of content, not as an icon with a caption.
TrackTakesButton::Layout TrackTakesButton::layoutFor(int width, int height, int takes) {
    Layout layout;
    layout.showsCount = takes > 0 && height >= kMinHeightForCount;
    const float centreY = (float)height * 0.5f;
    const float textWidth = layout.showsCount ? countWidth(countText(takes)) : 0.0f;
    const float side = iconSideFor(height);
    const float content = side + (layout.showsCount ? kGap + textWidth : 0.0f);
    const float left = std::round(((float)width - content) * 0.5f);
    layout.icon = juce::Rectangle<float>(side, side).withPosition(left, centreY - side * 0.5f);
    if (layout.showsCount)
        layout.count = juce::Rectangle<float>(textWidth, kDigitHeight)
                           .withPosition(left + side + kGap, centreY - kDigitHeight * 0.5f);
    return layout;
}

void TrackTakesButton::setShown(bool shown) {
    if (shown == isVisible())
        return;
    setVisible(shown);
    if (auto* header = getParentComponent())
        header->resized(); // the binding chip gives up or takes back the button's slot
}

void TrackTakesButton::setTakes(int takes, bool open, const juce::String& trackName, const juce::String& shortcut) {
    const juce::String verb = open ? "Hide takes" : "Show takes";
    const bool changed = takes != takes_ || open != open_;
    const bool widthChanged = preferredWidth(takes, getHeight()) != preferredWidth(takes_, getHeight());
    takes_ = takes;
    open_ = open;
    setToggleState(open, juce::dontSendNotification);
    setTexts(verb + " of " + trackName + ", " + juce::String(takes) + (takes == 1 ? " take" : " takes"), {});
    baseTooltip_ = formatShortcutHint(verb, shortcut);
    if (changed) {
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
        repaint();
    }
    if (widthChanged && isVisible())
        if (auto* header = getParentComponent())
            header->resized();
}

// The number is dropped when the button is too short to hold it, so the tooltip says it instead.
juce::String TrackTakesButton::getTooltip() {
    const bool dropped = takes_ > 0 && !currentLayout().showsCount;
    return dropped ? baseTooltip_ + ", " + juce::String(takes_) + (takes_ == 1 ? " take" : " takes") : baseTooltip_;
}

void TrackTakesButton::setLit(float amount) {
    amount = juce::jlimit(0.0f, 1.0f, amount);
    if (amount == lit_)
        return;
    lit_ = amount;
    repaint();
}

void TrackTakesButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto bounds = getLocalBounds().toFloat();
    const auto& colors = synth::theme::themeOf(*this).colors;
    if (lit_ > 0.0f) {
        g.setColour(frozenChipFill(colors.accent, lit_));
        g.fillRoundedRectangle(bounds, kCorner);
    }
    if (highlighted || down) {
        g.setColour(colors.textPrimary.withAlpha(down ? 0.18f : 0.1f));
        g.fillRoundedRectangle(bounds, kCorner);
    }
    const auto ink = frozenChipInk(highlighted ? colors.textPrimary : colors.textMuted, colors.bg0, lit_);
    const auto layout = currentLayout();
    paintTakesGlyph(g, layout.icon, ink);
    if (layout.showsCount) {
        g.setColour(ink);
        g.setFont(countFont());
        g.drawSingleLineText(countText(takes_), juce::roundToInt(layout.count.getX()),
                             juce::roundToInt(layout.count.getBottom()));
    }
    synth::ui::paintFocusRing(g, bounds, *this, kCorner);
}

} // namespace synth::ui
