// Concern: TimelinePanelComponent's take lanes (docs/timeline/take-comping.md) -- making them, wiring them to the
// panel, and the keys that show them, move between them and swipe a bar into the composite. The lanes themselves are
// TimelineTakeLanes; the model is Timeline/TakeComp.h.
#include "TimelinePanelComponent.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"

namespace synth::ui {

TimelineTakeLanes& TimelinePanelComponent::takeLanes() {
    if (takeLanes_ != nullptr)
        return *takeLanes_;
    takeLanes_ = std::make_unique<TimelineTakeLanes>(viewState_, trackHeaderList_);
    auto& lanes = *takeLanes_;
    addChildComponent(lanes.getBodies());
    lanes.getBodies().toBehind(&playhead_); // the playhead line still runs through the lanes
    lanes.setTimelineDoc(doc_);
    lanes.onLayoutChanged = [this] {
        pushAutomationGeometry();
        layoutAutomationRows();
    };
    lanes.performEdit = [this](const std::function<void()>& mutation) {
        if (trackHeaderHost_ != nullptr)
            trackHeaderHost_->performTrackEdit(mutation);
        else
            mutation();
    };
    lanes.paintWaveform = [this](juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> area,
                                 juce::Colour onLane) { return clipLaneArea_.paintWaveformFor(g, clip, area, onLane); };
    lanes.secondsPerBeat = [this] {
        const double bpm = transport_ != nullptr ? transport_->getPositionSnapshot().bpm : 120.0;
        return 60.0 / (bpm > 0.0 ? bpm : 120.0);
    };
    lanes.beatsPerBar = [this] { return beatsPerBarFor(transport_); };
    lanes.playheadBeat = [this] { return transport_ != nullptr ? transport_->getPositionSnapshot().ppq : 0.0; };
    automationLanes_.takeBlockHeight = [this](synth::TrackId id) { return takeLanes().blockHeight(id); };
    return lanes;
}

namespace {
const juce::KeyPress kToggleKey(
    't', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
const juce::KeyPress kUpKey(juce::KeyPress::upKey,
                            juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kDownKey(juce::KeyPress::downKey,
                              juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kCompKey(juce::KeyPress::returnKey,
                              juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
const juce::KeyPress kKeepKey(
    'k', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier, 0);
} // namespace

// The track the keys act on: the one whose strip or take lane holds the focus, else the focused track row.
static synth::TrackId trackHoldingTakeKeys(const synth::TimelineDoc& doc, TimelineTakeLanes& lanes,
                                           const juce::OwnedArray<TimelineTrackHeaderComponent>& headers) {
    for (const auto& track : doc.getTracks())
        if (lanes.holdsFocus(track.id))
            return track.id;
    for (auto* header : headers)
        if (header->hasKeyboardFocus(true))
            return header->getTrackId();
    return {};
}

// Show or hide, move between the lanes, swipe the bar under the playhead from the active lane, keep the composite. Each
// is a rebindable action; Up, Down, Left, Right and Enter inside a lane are handled by the lane itself.
bool TimelinePanelComponent::handleTakeKey(const juce::KeyPress& key) {
    if (doc_ == nullptr)
        return false;
    auto& lanes = takeLanes();
    const bool toggle = matchesAction(key, "timelineToggleTakeLanes", kToggleKey);
    const bool up = matchesAction(key, "timelineTakeLaneUp", kUpKey);
    const bool down = matchesAction(key, "timelineTakeLaneDown", kDownKey);
    const bool comp = matchesAction(key, "timelineCompBar", kCompKey);
    const bool keep = matchesAction(key, "timelineKeepComposite", kKeepKey);
    if (!toggle && !up && !down && !comp && !keep)
        return false;
    auto track = trackHoldingTakeKeys(*doc_, lanes, trackHeaderList_.headers);
    // Off screen nothing holds real focus, so the stored cursor row stands in (handleFolderKey does the same).
    if (!track.isValid() && !isShowing() &&
        juce::isPositiveAndBelow(focusedTrackIndex_, trackHeaderList_.headers.size()))
        track = trackHeaderList_.headers.getUnchecked(focusedTrackIndex_)->getTrackId();
    if (!track.isValid() || !lanes.hasTakes(track))
        return false;
    if (toggle)
        return lanes.toggle(track);
    if (up || down)
        return lanes.moveFocus(track, up ? -1 : 1);
    if (comp)
        return lanes.compBarFromActiveLane();
    return lanes.keepComposite(track);
}

} // namespace synth::ui
