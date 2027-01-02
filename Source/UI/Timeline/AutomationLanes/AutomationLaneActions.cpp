// Concern: the undoable edits and the label/value reads behind an automation lane row.
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "AudioEngine/ModulationName.h"

#include "AppUndoManager.h"
#include "Timeline/AutomationKernel.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorAmountLane.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include "UI/Timeline/DrawnMuted.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Runs `mutation` as one undo step, or directly with no undo manager. The lambda owns copies of
// everything it touches: a lane header that triggers a delete is destroyed by the doc notification
// while this is still on the stack, so nothing here may reach back into the caller.
bool applyEdit(synth::TimelineDoc& doc, AppUndoManager* undo, const std::function<bool()>& mutation) {
    bool changed = false;
    auto run = [&changed, mutation] { changed = mutation(); };
    if (undo != nullptr)
        undo->recordTimelineChange(doc, run);
    else
        run();
    return changed;
}
} // namespace

// The record-mode selector's write. A manual pick IS a user gesture, so unlike AutomationRecorder's
// own Write-drops-to-Touch-on-stop call it goes on the undo stack.
bool setLaneRecordModeUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane, int mode) {
    const auto* current = doc.getLane(lane);
    if (current == nullptr || current->recordMode == mode)
        return false;
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo, [target, lane, mode] { return target->setLaneRecordMode(lane, mode); });
}

// The Automation track exists only to hold lanes no single track owns, so the step that takes its
// last lane away also takes the track; undo brings both back together.
bool moveLaneUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane, synth::TrackId dest,
                      const std::vector<synth::LaneId>& companions) {
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo, [target, lane, dest, companions] {
        if (!target->moveLaneToTrack(lane, dest))
            return false;
        for (const auto companion : companions)
            target->moveLaneToTrack(companion, dest);
        target->removeEmptyAutomationTracks();
        return true;
    });
}

std::vector<synth::LaneId> amountLanesTravellingWith(const synth::TimelineDoc& doc, TrackHeaderHost* host,
                                                     synth::LaneId lane) {
    std::vector<synth::LaneId> travelling;
    const auto* moving = doc.getLane(lane);
    if (host == nullptr || moving == nullptr)
        return travelling;
    for (const auto& info : host->getModulators(moving->nodeUuid, moving->paramId))
        if (const auto* amount = amountLaneFor(doc, info.attenuverterUuid); amount != nullptr && amount->id != lane)
            travelling.push_back(amount->id);
    return travelling;
}

bool moveLaneOrderUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane, int newIndex) {
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo, [target, lane, newIndex] { return target->moveLane(lane, newIndex); });
}

bool setModulatorOrderUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane,
                               std::vector<juce::String> order) {
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo,
                     [target, lane, order = std::move(order)] { return target->setModulatorOrder(lane, order); });
}

bool setLaneHeightScaleUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane, double scale) {
    const auto* current = doc.getLane(lane);
    if (current == nullptr || !std::isfinite(scale) ||
        current->heightScale ==
            std::clamp(scale, synth::AutomationLane::kMinHeightScale, synth::AutomationLane::kMaxHeightScale))
        return false;
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo, [target, lane, scale] { return target->setLaneHeightScale(lane, scale); });
}

bool setModulatorHeightScaleUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane,
                                     const juce::String& key, double scale) {
    const auto* current = doc.getLane(lane);
    if (current == nullptr || key.isEmpty() || !std::isfinite(scale) ||
        current->modulatorRowScale(key) ==
            std::clamp(scale, synth::AutomationLane::kMinModulatorHeightScale, synth::AutomationLane::kMaxHeightScale))
        return false;
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo,
                     [target, lane, key, scale] { return target->setModulatorHeightScale(lane, key, scale); });
}

bool deleteLaneUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane) {
    synth::TimelineDoc* target = &doc;
    return applyEdit(doc, undo, [target, lane] {
        if (!target->removeLane(lane))
            return false;
        target->removeEmptyAutomationTracks();
        return true;
    });
}

bool retargetLaneUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane, const LaneTarget& target) {
    synth::TimelineDoc* doc_ = &doc;
    return applyEdit(doc, undo, [doc_, lane, target] {
        return doc_->retargetLane(lane, target.nodeUuid, target.paramId, target.range, target.paramIndex);
    });
}

synth::LaneId duplicateLaneUndoable(synth::TimelineDoc& doc, AppUndoManager* undo, synth::LaneId lane,
                                    const LaneTarget& target) {
    synth::LaneId created;
    synth::TimelineDoc* doc_ = &doc;
    applyEdit(doc, undo, [doc_, lane, target, &created] {
        created = doc_->duplicateLane(lane, target.nodeUuid, target.paramId, target.range, target.paramIndex);
        return created.isValid();
    });
    return created;
}

std::vector<synth::TrackId> laneMoveTargets(const synth::TimelineDoc& doc, synth::LaneId lane) {
    std::vector<synth::TrackId> targets;
    const auto* owner = doc.getTrackForLane(lane);
    for (const auto& track : doc.getTracks())
        if (track.kind != synth::TrackKind::Automation && (owner == nullptr || track.id != owner->id))
            targets.push_back(track.id);
    return targets;
}

// The same fallbacks the lane picker always used: a node the graph can't name shows its uuid's
// first 8 characters, a parameter it can't name (a hosted plugin's opaque id) shows the raw id. A lane whose module
// was deleted is kept (docs/timeline/tracks.md), so it says so instead. An amount lane is named as its modulation.
LaneLabels laneLabelsFor(const synth::AutomationLane& lane, TrackHeaderHost* host) {
    LaneLabels labels;
    if (host != nullptr && lane.paramId == "amount") {
        const auto parts = host->getAmountLaneName(lane.nodeUuid);
        if (parts.size() == 4) {
            const bool sourceGone = parts[0].isEmpty();
            const synth::ModulationName name{sourceGone ? juce::String("Missing module") : parts[0], parts[1], parts[2],
                                             parts[3]};
            labels.parameter = name.sourceModule;
            labels.module = (name.output.isEmpty() ? synth::modArrow().trimStart() : name.output + synth::modArrow()) +
                            name.target();
            labels.full = name.arrow();
            labels.spoken = name.spoken();
            labels.modulation = true;
            labels.targetGone = sourceGone || name.targetModule.isEmpty(); // a module it joined was deleted
            return labels;
        }
    }
    if (host != nullptr) {
        labels.parameter = host->getParameterDisplayName(lane.nodeUuid, lane.paramId);
        labels.module = host->getNodeDisplayName(lane.nodeUuid);
    }
    const bool noParameter = labels.parameter.isEmpty();
    if (noParameter) {
        labels.parameter = lane.paramId;
        if (lane.orphaned && labels.parameter.isNotEmpty()) {
            const auto first =
                juce::CharacterFunctions::toUpperCase(labels.parameter[0]); // not-ui-text: first letter only
            labels.parameter = juce::String::charToString(first) + labels.parameter.substring(1);
        }
    }
    if (labels.module.isEmpty()) {
        labels.targetGone = lane.orphaned;
        labels.module = lane.orphaned ? juce::String("Missing module") : lane.nodeUuid.substring(0, 8);
    } else if (noParameter && host != nullptr && host->isLaneControlGone(lane.nodeUuid, lane.paramId)) {
        labels.targetGone = true;
        labels.module << ", no such control";
    }
    labels.full = synth::modJoin(labels.module, labels.parameter);
    labels.spoken = labels.module + " " + labels.parameter;
    return labels;
}

// Evaluated here on the message thread from the doc's own breakpoints with a fresh cursor, the
// same way the lane editor draws its curve. Reading AutomationUiFeed instead would add a second
// reader to a feed that is not safe for one.
double laneValueAt(const synth::AutomationLane& lane, double beat) {
    if (lane.points.empty())
        return (double)lane.range.defaultValue;
    std::vector<TimelineSnapshot::Point> points;
    points.reserve(lane.points.size());
    for (const auto& bp : lane.points)
        points.push_back({bp.beat, bp.value, bp.tension, bp.curve});
    AutomationCursor cursor{};
    return AutomationKernel::evaluate(points.data(), (int)points.size(), std::max(0.0, beat),
                                      (double)lane.range.defaultValue, cursor);
}

// The same colour the track's header swatch and clips use, by the same drawn-muted rule (DrawnMuted.h), so a lane
// reads as part of its track. The Automation track has no colour of its own to lend.
juce::Colour laneColourFor(const synth::TimelineDoc& doc, synth::LaneId lane, juce::Colour unassigned,
                           TrackHeaderHost* host) {
    const auto* owner = doc.getTrackForLane(lane);
    if (owner == nullptr || owner->kind == synth::TrackKind::Automation)
        return unassigned;
    const auto& tracks = doc.getTracks();
    const int index = (int)(owner - tracks.data());
    auto* link = host != nullptr ? host->getChannelLinkSurface() : nullptr;
    return drawnTrackColour(*owner, index, DrawnMuteStates::read(doc, link).trackMuted(owner->id));
}

juce::String laneValueText(const synth::AutomationLane& lane, double value, TrackHeaderHost* host) {
    if (host != nullptr)
        if (auto text = host->getParameterValueText(lane.nodeUuid, lane.paramId, value); text.isNotEmpty())
            return text;
    const double magnitude = std::abs(value);
    const int decimals = magnitude >= 100.0 ? 0 : (magnitude >= 10.0 ? 1 : 2);
    return juce::String(value, decimals);
}

std::optional<double> laneTextToValue(const synth::AutomationLane& lane, const juce::String& text,
                                      TrackHeaderHost* host) {
    if (host != nullptr)
        if (auto value = host->getParameterValueFromText(lane.nodeUuid, lane.paramId, text); value.has_value())
            return value;
    return PointValueField::parseNumber(text);
}

juce::String laneParameterName(const synth::AutomationLane& lane, TrackHeaderHost* host) {
    if (host != nullptr)
        if (auto name = host->getParameterDisplayName(lane.nodeUuid, lane.paramId); name.isNotEmpty())
            return name;
    return lane.paramId;
}

} // namespace synth::ui
