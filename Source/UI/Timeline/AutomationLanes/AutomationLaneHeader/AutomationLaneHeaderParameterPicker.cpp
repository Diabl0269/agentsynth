// Concern: the automation lane header's parameter pickers -- "Change parameter..." (point this lane at another
// parameter, keeping its curve) and "Duplicate" (a copy of this lane, below it, on a parameter picked first). Both
// reuse the "+ Add automation..." picker, which already leaves out every parameter that has a lane, so a lane can
// never end up automating the same parameter twice. Every edit is ONE undo step: the host's (which carries the lane's
// modulators along) or, without one, AutomationLaneActions'.
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/AutomationLanes/AddAutomation/AddAutomationPicker.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/AutomationLaneHeaderComponent.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorAmountLane.h"

namespace synth::ui {

namespace {
// What `lane` can be pointed at. An amount lane is a modulation: it moves to another control with a CV jack (one that
// may well have a lane of its own), never to an ordinary parameter; with no source left there is nowhere to move it.
AddAutomationChoices choicesFor(TrackHeaderHost& host, const synth::TimelineDoc& doc, synth::LaneId lane,
                                synth::TrackId track) {
    const auto* current = doc.getLane(lane);
    if (current != nullptr && current->paramId == kAmountParamId)
        return groupAutomationChoices(host.getModulationLaneChoices(current->nodeUuid), {});
    return collectAddAutomationChoices(host, doc, track);
}
} // namespace

// Both items need a host (it knows each parameter's range) and at least one parameter to point at.
bool AutomationLaneHeaderComponent::canPickParameter() const {
    const auto* owner = doc_.getTrackForLane(laneId_);
    if (owner == nullptr || host_ == nullptr)
        return false;
    return !choicesFor(*host_, doc_, laneId_, owner->id).parameters.empty();
}

void AutomationLaneHeaderComponent::openChangeParameterPicker() { openParameterPicker(false); }

void AutomationLaneHeaderComponent::openDuplicatePicker() { openParameterPicker(true); }

// The pick arrives after the call-out closes, when this header (and the lane) may be gone, so the callback
// holds the doc, undo manager, host and lane id by value and never this. A duplicate is created only on a
// pick, in the same undo step as its curve: a dismissed picker leaves the doc exactly as it was.
void AutomationLaneHeaderComponent::openParameterPicker(bool duplicate) {
    const auto* owner = doc_.getTrackForLane(laneId_);
    if (owner == nullptr || host_ == nullptr)
        return;
    const auto choices = choicesFor(*host_, doc_, laneId_, owner->id);
    if (choices.parameters.empty())
        return;

    auto* doc = &doc_;
    auto* undo = undo_;
    auto* host = host_;
    const auto lane = laneId_;
    auto picker = buildAddAutomationPicker(
        choices, parameterName_, [doc, undo, host, lane, duplicate](const TrackHeaderHost::AutomatableParameter& pick) {
            const auto target = host->prepareLaneTarget(pick);
            if (!target.has_value())
                return;
            // The host moves or copies the lane's modulators with it. Without a host that can (a bare one) and
            // with no modulators to carry, the doc-only edit is the whole change.
            const auto* current = doc->getLane(lane);
            // A modulation moves only as a whole (source, cable and points): the doc-only edit would rebind its points.
            if (current != nullptr && current->paramId == kAmountParamId) {
                if (duplicate)
                    host->duplicateLaneWithAttachments(lane, *target);
                else
                    host->retargetLaneWithAttachments(lane, *target);
                return;
            }
            const bool hasModulators =
                current != nullptr && !host->getModulators(current->nodeUuid, current->paramId).empty();
            if (duplicate) {
                if (!host->duplicateLaneWithAttachments(lane, *target).isValid() && !hasModulators)
                    duplicateLaneUndoable(*doc, undo, lane, *target);
            } else if (!host->retargetLaneWithAttachments(lane, *target) && !hasModulators) {
                retargetLaneUndoable(*doc, undo, lane, *target);
            }
        });
    const auto action = duplicate ? "Duplicate " : "Change parameter of ";
    picker->setAccessibleNames(action + parameterName_, "Search parameters for " + parameterName_);

    if (auto& hook = test_hooks::laneParameterPickerHookForTest()) {
        hook(std::move(picker));
        return;
    }
    synth::ui::launchPopover(std::move(picker), getScreenBounds().withWidth(kIndent + kStripeWidth + 120), this);
}

} // namespace synth::ui
