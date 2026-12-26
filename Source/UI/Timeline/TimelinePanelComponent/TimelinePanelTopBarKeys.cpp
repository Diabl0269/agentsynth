// Concern: which controls the Timeline's top-bar key ring (synth::ui::KeyRing) stops on.
#include "UI/Layout/KeyRing.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TransportReadout.h"

namespace synth::ui {

void TimelinePanelComponent::focusLost(FocusChangeType) { topBarKeys_->leave(); }

std::unique_ptr<juce::AccessibilityHandler> TimelinePanelComponent::createAccessibilityHandler() {
    return topBarKeys_->createAccessibilityHandler();
}

// The Focus Transport Bar key: the ring starts on Play, the control a keyboard user most often wants there. The root
// takes focus first, as after Cmd+Shift+T, so the ring's keys arrive here; headless (record mode) the grab is skipped.
bool TimelinePanelComponent::focusTransportBar() {
    if (!recordFocusForTest_)
        grabKeyboardFocus();
    return topBarKeys_->enterAt(transportBar_.getPlayStopButton());
}

// Return on the ringed tempo field is a tap (the ring's Space still opens it for typing, as a double-click does).
bool TimelinePanelComponent::handleTempoTapKey(const juce::KeyPress& key) {
    if (key != juce::KeyPress(juce::KeyPress::returnKey) || !topBarKeys_->isActive() ||
        topBarKeys_->getRingedStop() != &transportBar_.getBpmLabel())
        return false;
    transportBar_.tapTempoFromKey(key.getKeyCode());
    return true;
}

// Every control of the top bar. Add Track is not here: it is the first stop of the track column below, reached with
// Down.
std::vector<juce::Component*> TimelinePanelComponent::topBarStops() {
    std::vector<juce::Component*> stops{&sidePaneButton_, clipSizingButton_.get(), &snapToggleButton_,
                                        &snapCombo_,      &followPlayheadButton_,  dockBack_};
    for (auto tool : kAllEditTools)
        stops.push_back(getToolButton(tool));
    stops.insert(stops.end(),
                 {&transportBar_.getReturnToStartButton(), &transportBar_.getPlayStopButton(),
                  &transportBar_.getRecordButton(), &transportBar_.getLoopButton(), &transportBar_.getMetronomeButton(),
                  &transportBar_.getBpmLabel(), &transportBar_.getTapButton(), &transportBar_.getTimeSigLabel(),
                  &transportBar_.getSongKeyField(), &transportBar_.getReadout()});
    return stops;
}

} // namespace synth::ui
