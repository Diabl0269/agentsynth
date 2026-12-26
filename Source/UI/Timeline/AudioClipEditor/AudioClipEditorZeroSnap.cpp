// AudioClipEditorComponent: where a selection's edge lands. With snap on, the grid line or the span's own end,
// whichever is nearer the pointer; with snap off, the nearest zero crossing of the piece under it, so cutting there
// does not click.

#include "AudioClipEditorComponent.h"

#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

bool AudioClipEditorComponent::snapIsOff() const {
    return timelineView_.divisionBeats(beatsPerBarFor(transport_)) <= 0.0;
}

// A piece's own start and end, and a beat in a gap or past the span, stay as they are: there is nothing to cut there.
double AudioClipEditorComponent::atZeroCrossing(double beat) const {
    const auto* d = doc();
    if (d == nullptr)
        return beat;
    for (const auto id : pieces()) {
        const auto* c = d->getClip(id);
        const double end = c->startBeat + c->lengthBeats;
        if (beat <= c->startBeat || beat >= end)
            continue;
        // Reversed and stretched audio are rendered files read forwards, so one mapping serves every piece.
        const auto song = lane_.songTempo();
        const double first = c->sourceStartSeconds;
        const auto found = lane_.clipProcess().zeroCrossingNear(
            c->assetRef, first + synth::clipSecondsBetween(*c, c->startBeat, beat, song), first,
            first + synth::clipSecondsBetween(*c, c->startBeat, end, song));
        return found ? std::clamp(synth::clipBeatAfter(*c, c->startBeat, *found - first, song), c->startBeat, end)
                     : beat;
    }
    return beat;
}

double AudioClipEditorComponent::selectionBeatAtX(int x) const {
    const double beat = snappedBeatAtX(x);
    if (snapIsOff())
        return atZeroCrossing(beat);
    // The last grid line may lie before an end that is off the grid, which a drag must still be able to reach.
    const double pointer = std::clamp(view_.xToBeat((double)(x - kGutter)), span_.start, span_.end);
    for (const double end : {span_.start, span_.end})
        if (std::abs(end - pointer) < std::abs(beat - pointer))
            return end;
    return beat;
}

} // namespace synth::ui
