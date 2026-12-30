#include "ClipPlacing.h"
#include <algorithm>

namespace synth {

double freeStartAfter(const std::vector<Clip>& clips, double from, double length) {
    constexpr double kTouching = 1.0e-6;
    double start = std::max(0.0, from);
    // Sorted by start, but a long clip can reach past later ones, so look again until nothing is in the way.
    for (bool moved = true; moved;) {
        moved = false;
        for (const auto& clip : clips) {
            const double end = clip.startBeat + clip.lengthBeats;
            if (clip.startBeat < start + length - kTouching && end > start + kTouching) {
                start = end;
                moved = true;
            }
        }
    }
    return start;
}

ClipId addDrawnClip(TimelineDoc& doc, ClipRow row, double startBeat, const Clip& drawn) {
    const auto id = doc.addClip(row, startBeat, drawn.lengthBeats, drawn.name);
    if (!id.isValid())
        return {};
    // The grid first: a setting without a step of its own takes the clip's.
    if (drawn.drumStep.isSet())
        doc.setClipDrumStep(id, drawn.drumStep);
    else if (drawn.stepsPerBar != Clip::kDefaultStepsPerBar)
        doc.setClipStepsPerBar(id, drawn.stepsPerBar);
    for (const auto& note : drawn.notes)
        doc.addNote(id, note);
    if (drawn.swing != Clip::kStraightSwing)
        doc.setClipSwing(id, drawn.swing, drawn.swingStep);
    if (drawn.humanise != 0.0)
        doc.setClipHumanise(id, drawn.humanise, drawn.humaniseStep);
    if (drawn.variation != 0.0)
        doc.setClipVariation(id, drawn.variation);
    if (drawn.drumStyle != Clip::kNoDrumStyle)
        doc.setClipDrumStyle(id, drawn.drumStyle);
    for (const auto& own : drawn.drumRows) {
        doc.setClipRowLength(id, own.pitch, own.lengthSteps, own.lengthStep);
        doc.setClipRowSwing(id, own.pitch, own.swing, own.swingStep);
        doc.setClipRowDensity(id, own.pitch, own.density);
        doc.setClipRowChance(id, own.pitch, own.chance);
    }
    for (const int pitch : drawn.mutedPitches)
        doc.setClipPitchMuted(id, pitch, true);
    for (const int pitch : drawn.soloPitches)
        doc.setClipPitchSoloed(id, pitch, true);
    if (drawn.scale.has_value() || drawn.scaleVisible)
        doc.setClipScale(id, drawn.scale, drawn.scaleVisible);
    return id;
}

} // namespace synth
