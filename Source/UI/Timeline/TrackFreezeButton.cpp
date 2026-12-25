// Concern: the track header's Freeze chip -- its snowflake glyph, its lit fill and its words.
#include "UI/Timeline/TrackFreezeButton.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/FrozenTrackLook.h"

namespace synth::ui {

namespace {
constexpr float kGlyphSize = 12.0f;
constexpr float kCorner = 3.0f;
} // namespace

TrackFreezeButton::TrackFreezeButton() {
    setComponentID("trackFreezeButton");
    setState(false, {});
}

void TrackFreezeButton::setState(bool frozen, const juce::String& trackName, const juce::String& shortcut) {
    const bool changed = frozen != frozen_;
    frozen_ = frozen;
    setTexts(freezeChipTitle(trackName, frozen), formatShortcutHint(freezeChipTooltip(frozen), shortcut));
    if (changed && !isShowing())
        lit_ = frozen ? 1.0f : 0.0f; // nothing is fading it on screen: it is simply there
    if (changed) {
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    }
}

void TrackFreezeButton::setLit(float amount) {
    amount = juce::jlimit(0.0f, 1.0f, amount);
    if (amount == lit_)
        return;
    lit_ = amount;
    repaint();
}

void TrackFreezeButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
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
    const auto muted = highlighted ? colors.textPrimary : colors.textMuted;
    const auto size = juce::jmin(kGlyphSize, bounds.getHeight());
    paintSnowflake(g, juce::Rectangle<float>(size, size).withCentre(bounds.getCentre()),
                   frozenChipInk(muted, colors.bg0, lit_));
    synth::ui::paintFocusRing(g, bounds, *this, kCorner);
}

} // namespace synth::ui
