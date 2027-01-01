// TimelinePanelCursorGlide.cpp
//
// The panel's side of the cursor glide: matching the two glide actions, seeing the key go up, the
// Host that connects TimelineCursorGlide to the transport / snap grid / view scroll, and the page
// flip that keeps the cursor on screen (shared with follow-playhead).

#include "TimelinePanelComponent.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/CursorGlide/PhysicalKeyState.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"

namespace synth::ui {

namespace {
std::optional<ArrowKey> arrowOf(int keyCode) {
    if (keyCode == juce::KeyPress::leftKey)
        return ArrowKey::Left;
    if (keyCode == juce::KeyPress::rightKey)
        return ArrowKey::Right;
    if (keyCode == juce::KeyPress::upKey)
        return ArrowKey::Up;
    if (keyCode == juce::KeyPress::downKey)
        return ArrowKey::Down;
    return std::nullopt;
}

// Whether the glide key and every modifier it was pressed with are physically down right now. An
// arrow asks the OS (PhysicalKeyState.cpp: JUCE's own key state drops a Cmd chord at once on macOS);
// any other rebound key, and every key off the Mac, uses JUCE's.
bool keyAndModifiersDown(const juce::KeyPress& key) {
    std::optional<bool> physical;
    if (const auto arrow = arrowOf(key.getKeyCode()))
        physical = physicalArrowKeyDown(*arrow);
    if (!physical.value_or(synth::ui::isKeyDown(key.getKeyCode())))
        return false;
    const int wanted = key.getModifiers().getRawFlags() & juce::ModifierKeys::allKeyboardModifiers;
    const int current = juce::ModifierKeys::currentModifiers.getRawFlags() & juce::ModifierKeys::allKeyboardModifiers;
    return (current & wanted) == wanted;
}
} // namespace

bool TimelinePanelComponent::handleCursorGlideKey(const juce::KeyPress& key) {
    if (transport_ == nullptr)
        return false;
    const auto command = juce::ModifierKeys::commandModifier;
    const bool back = matchesAction(key, "timelineGlideBack", juce::KeyPress(juce::KeyPress::leftKey, command, 0));
    const bool forward =
        !back && matchesAction(key, "timelineGlideForward", juce::KeyPress(juce::KeyPress::rightKey, command, 0));
    if (!back && !forward)
        return false;
    return cursorGlide_.press(back ? synth::GlideDirection::Back : synth::GlideDirection::Forward, key);
}

// Both overrides only observe: the release check is cheap and idle when no glide key is held.
bool TimelinePanelComponent::keyStateChanged(bool /*isKeyDown*/) {
    cursorGlide_.keyStateMayHaveChanged();
    return false;
}

void TimelinePanelComponent::modifierKeysChanged(const juce::ModifierKeys& /*modifiers*/) {
    cursorGlide_.keyStateMayHaveChanged();
}

// The playhead's own rule: a beat outside the visible span pages the view so it lands about 10%
// into the new page, rather than flush against the seam where the music after it is hidden.
void TimelinePanelComponent::pageViewToShowBeat(double beat) {
    if (viewState_.pixelsPerBeat <= 0.0)
        return;
    const double visibleBeats = (double)gridLanesBounds_.getWidth() / viewState_.pixelsPerBeat;
    const double lastVisibleBeat = viewState_.firstVisibleBeat + visibleBeats;
    if (beat >= viewState_.firstVisibleBeat && beat <= lastVisibleBeat)
        return;
    viewState_.firstVisibleBeat = std::max(0.0, beat - 0.1 * visibleBeats);
    ruler_.viewChanged();
    sectionStrip_->repaint();
    tempoLane_->viewChanged();
    repaint();
}

TimelineCursorGlide::Host TimelinePanelComponent::makeCursorGlideHost() {
    TimelineCursorGlide::Host host;
    host.framesArrive = [this] { return !keyedWhileClosed_; };
    host.nowMs = [this] {
        return glideClockForTest_ ? glideClockForTest_() : juce::Time::getMillisecondCounterHiRes();
    };
    host.cursorBeat = [this] {
        return transport_ == nullptr ? 0.0
                                     : synth::effectiveCursorBeat(*nudge_, transport_->getDisplaySnapshot(),
                                                                  juce::Time::getMillisecondCounter());
    };
    host.beatsPerBar = [this] {
        return transport_ == nullptr ? 4.0 : synth::beatsPerBarOf(transport_->getDisplaySnapshot());
    };
    host.gridBeats = [this] {
        return viewState_.divisionBeats(transport_ == nullptr ? 4.0
                                                              : synth::beatsPerBarOf(transport_->getDisplaySnapshot()));
    };
    host.moveCursor = [this](double beat) {
        if (transport_ == nullptr)
            return;
        synth::locateTransportTracked(*transport_, *nudge_, beat);
        // The playhead otherwise repaints on the 10 Hz poll while stopped; handing it the fresh
        // position each frame is what makes the glide read as motion.
        playhead_.updateFromTransport(transport_->getDisplaySnapshot(), lastOutputLatencySeconds_);
    };
    host.ensureVisible = [this](double beat) {
        if (!clipEditorOpen())
            pageViewToShowBeat(beat);
    };
    host.isKeyHeld = keyAndModifiersDown;
    return host;
}

} // namespace synth::ui
