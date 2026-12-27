// Concern: TimelineAutomationLanes' motion when a whole track opens or folds, and the lane held back until it can be
// seen. An opening or folding track shows a share of its fold-out: the extra height it adds to the layout is scaled by
// that share and everything in it is cut at the resulting bottom edge, so the rows below glide and nothing is squashed
// against anything else. A folding track stays on screen (its rows alive) until the share reaches nothing. It runs on
// the block driver (TimelineAutomationLanesBlockMotion.cpp), so a second press mid-motion turns round from where it is.
// Only an asked-for fold moves: a project load or a track that merely appears lands at once.
// docs/timeline/lane-motion.md "Opening and folding a track".
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchHeadingRow.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

// The share of the track's fold-out on screen: 1 open and at rest. At rest (measuring where things will end up) it is
// the share the motion is heading for.
float TimelineAutomationLanes::openness(synth::TrackId track) const {
    const auto found = openTweens_.find(track);
    if (found == openTweens_.end())
        return 1.0f;
    return measuringAtRest_ ? found->second.to : found->second.now;
}

bool TimelineAutomationLanes::isClosing(synth::TrackId track) const {
    const auto found = openTweens_.find(track);
    return found != openTweens_.end() && found->second.to <= 0.0f;
}

// Called for the tracks a fold action really changed, before the rows are synced.
void TimelineAutomationLanes::animateFold(const std::vector<synth::TrackId>& tracks, bool expanded) {
    if (!canAnimateBlocks()) {
        for (const auto track : tracks)
            openTweens_.erase(track);
        return;
    }
    for (const auto track : tracks) {
        const auto found = openTweens_.find(track);
        const float from = found != openTweens_.end() ? found->second.now : (expanded ? 0.0f : 1.0f);
        openTweens_[track] = {from, expanded ? 1.0f : 0.0f, from};
    }
    startBlockMotion();
}

// The whole fold-out's height at full share.
int TimelineAutomationLanes::fullFoldoutHeight(const synth::Track& track) const {
    int height = addRowHeightFor(track);
    for (const auto& block : blocksOf(track))
        height += block.height;
    return height;
}

int TimelineAutomationLanes::foldoutHeight(const synth::Track& track) const {
    return (int)std::lround((double)fullFoldoutHeight(track) * (double)openness(track.id));
}

// Cuts what placeHeadersFor just placed for `track` at the fold-out's bottom edge.
void TimelineAutomationLanes::clipFoldout(const synth::Track& track, int bottom) {
    if (openTweens_.count(track.id) == 0)
        return;
    const auto cut = [bottom](juce::Component* c) {
        if (c != nullptr)
            c->setBounds(c->getBounds().withHeight(std::clamp(bottom - c->getY(), 0, c->getHeight())));
    };
    for (const auto& block : blocksOf(track)) {
        if (block.leaving != nullptr) {
            cut(block.leaving->header.get());
            continue;
        }
        if (block.heading != nullptr) {
            const auto row = headingRows_.find(block.heading->key);
            cut(row != headingRows_.end() ? row->second.get() : nullptr);
            continue;
        }
        cut(headerFor(block.lane->id));
        for (int i = 0; i < modulatorCount(block.lane->id); ++i)
            cut(modulatorRowFor(block.lane->id, i));
    }
    if (auto* row = addRowFor(track.id)) {
        // The small "+" is a circle: cut it would read as a smudge, so it fades with the fold-out instead.
        if (row->isCompact())
            row->setAlpha(openness(track.id));
        else
            cut(row);
    }
}

// The fold tweens are over: folded tracks lose their rows now.
void TimelineAutomationLanes::landFolds() {
    if (openTweens_.empty())
        return;
    bool closed = false;
    std::vector<synth::TrackId> tracks;
    for (const auto& [track, tween] : openTweens_) {
        closed |= tween.to <= 0.0f;
        tracks.push_back(track);
    }
    openTweens_.clear();
    for (const auto track : tracks)
        if (auto* row = addRowFor(track))
            row->setAlpha(1.0f);
    if (closed)
        sync();
}

//==============================================================================
// A lane kept back

bool TimelineAutomationLanes::isHeld(const juce::String& key) const {
    return !measuringAtRest_ && heldLanes_.count(key) > 0;
}

// A lane of a folded track has no row to keep back: opening the track is what shows it.
void TimelineAutomationLanes::holdLane(synth::LaneId lane) {
    if (editorFor(lane) == nullptr)
        return;
    const auto key = laneMotionKey(lane);
    arriving_.erase(key);
    heldLanes_.insert(key);
    if (onLayoutChanged)
        onLayoutChanged();
}

void TimelineAutomationLanes::revealLane(synth::LaneId lane) {
    const auto key = laneMotionKey(lane);
    if (heldLanes_.erase(key) == 0)
        return;
    if (editorFor(lane) != nullptr) // a lane with no row on screen has nothing to grow
        growIn(key);
    else
        arriving_.erase(key);
    if (onLayoutChanged)
        onLayoutChanged();
}

void TimelineAutomationLanes::setMeasuringAtRest(bool atRest) { measuringAtRest_ = atRest; }

} // namespace synth::ui
