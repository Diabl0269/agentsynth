// Concern: the transport bar's metronome button: its side-menu notch and the corner press and hold that open the
// metronome's options. docs/timeline/transport.md#metronome-and-count-in.

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineTransportBar.h"

namespace synth::ui {

TimelineTransportBar::MetronomeButton::MetronomeButton()
    : GlyphButton("timelineTransportMetronome", Glyph::Metronome)
    , gesture_(std::make_unique<SideMenuGesture>()) {
    gesture_->chipBounds = [this] { return getLocalBounds(); };
    gesture_->onOpen = [this] {
        if (onOpenOptions)
            onOpenOptions();
    };
    gesture_->onPressSwallowed = [this] { setState(buttonNormal); };
}

TimelineTransportBar::MetronomeButton::~MetronomeButton() = default;

bool TimelineTransportBar::MetronomeButton::isHoldGestureDown() const noexcept { return gesture_->isHoldGestureDown(); }

// The notch is the Draw and Stretch buttons' one, on the framed chip: inside its border (stroked on the chip's edge, so
// half its width stands inside), in the theme's notch ink in every state.
void TimelineTransportBar::MetronomeButton::paintUnderBorder(juce::Graphics& g, juce::Rectangle<float> chip,
                                                             float radius) const {
    const auto& theme = synth::theme::themeOf(*this);
    paintSideMenuNotch(g, chip, radius, {1.0f, 1.0f}, sideMenuNotchInk(theme), isEnabled(),
                       theme.metrics.borderWidth * 0.5f);
}

// A right-click never reaches the gesture (which would open the options too): the bar's mouse listener shows the
// transport buttons' one context menu, and the right-click-safe base leaves the toggle alone. A left press in the
// corner or held opens the options and is not a click; any other press toggles the click as before.
void TimelineTransportBar::MetronomeButton::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && gesture_->mouseDown(e))
        return;
    GlyphButton::mouseDown(e);
}

void TimelineTransportBar::MetronomeButton::mouseDrag(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && gesture_->mouseDrag(e))
        return;
    GlyphButton::mouseDrag(e);
}

void TimelineTransportBar::MetronomeButton::mouseUp(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && gesture_->mouseUp(e))
        return;
    GlyphButton::mouseUp(e);
}

void TimelineTransportBar::MetronomeButton::mouseExit(const juce::MouseEvent& e) {
    gesture_->mouseExit();
    GlyphButton::mouseExit(e);
}

} // namespace synth::ui
