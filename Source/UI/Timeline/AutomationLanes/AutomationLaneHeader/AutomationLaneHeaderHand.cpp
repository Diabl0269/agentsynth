// Concern: what the lane header shows and says while a hand has the lane's knob (the readout, the Read chip, the words
// for a tooltip and a screen reader). The dashed line across the band is LaneHand/LaneHandMark.
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"

#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/LaneHand/LaneHandMark.h"

namespace synth::ui {

using HandPhase = synth::HandOnLane::Phase;

void AutomationLaneHeaderComponent::setHand(const synth::HandOnLane& hand, AutomationLaneEditor* editor) {
    const auto was = hand_->phase();
    hand_->update(hand, editor);
    showHandAmount();

    const auto* lane = doc_.getLane(laneId_);
    if (hand.phase == HandPhase::None || lane == nullptr)
        readout_.setHandText({});
    else
        readout_.setHandText(laneValueText(*lane, hand.value, host_));

    if (hand.phase != was) { // the words change with the state, never per frame
        setDescription(spokenDescription());
        strip_.refreshStates();
    }
}

void AutomationLaneHeaderComponent::showHandAmount() {
    if (auto* chip = strip_.chipFor(LaneControl::ReadWrite))
        chip->setHandAmount(hand_->amount());
}

juce::String AutomationLaneHeaderComponent::spokenDescription() const {
    auto spoken = moduleName_;
    if (sharedWith_.isNotEmpty())
        spoken << ". Shared with " << sharedWith_;
    if (const auto words = handWords(); words.isNotEmpty())
        spoken << ". " << words;
    return spoken;
}

juce::String AutomationLaneHeaderComponent::handWords() const {
    switch (hand_->phase()) {
    case HandPhase::Held:
        return "Your hand has this knob, so the lane waits. It takes over again shortly after you let go";
    case HandPhase::Waiting:
        return "You let go of this knob. The lane takes over again in a moment";
    case HandPhase::Gliding:
        return "The lane is taking over again";
    case HandPhase::None:
        break;
    }
    return {};
}

} // namespace synth::ui
