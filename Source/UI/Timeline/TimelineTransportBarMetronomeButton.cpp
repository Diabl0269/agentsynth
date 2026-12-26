// Concern: the transport bar's metronome button: its side-menu notch and the corner press and hold that open the
// metronome's options. docs/timeline/transport.md#metronome-and-count-in.

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Chrome/ToolbarButton/ToolbarMenuNotch.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineTransportBar.h"

namespace synth::ui {

TimelineTransportBar::MetronomeButton::MetronomeButton()
    : GlyphButton("timelineTransportMetronome", Glyph::Metronome)
    , gesture_(std::make_unique<SideMenuGesture>()) {
    gesture_->chipBounds = [this] { return synth::theme::toolbarChipBounds(*this).toNearestInt(); };
    gesture_->onOpen = [this] {
        if (onOpenOptions)
            onOpenOptions();
    };
    gesture_->onPressSwallowed = [this] { setState(buttonNormal); };
}

TimelineTransportBar::MetronomeButton::~MetronomeButton() = default;

bool TimelineTransportBar::MetronomeButton::isHoldGestureDown() const noexcept { return gesture_->isHoldGestureDown(); }

void TimelineTransportBar::MetronomeButton::paintMarkUnderBorder(juce::Graphics& g) const {
    paintToolbarMenuNotch(g, *this);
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
