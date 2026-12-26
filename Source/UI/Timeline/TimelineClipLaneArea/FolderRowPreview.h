// FolderRowPreview.h (docs/timeline/track-folders.md#the-folder-rows-preview): what a folder's row shows in the clip
// lane: one thin lane per member, each in the member's own colour, with its clip spans and their notes or waveform.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <functional>
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace synth::ui {

/** The most lanes a 32 px folder row draws; past it the last lane carries every other member, marked "+N". */
inline constexpr int kFolderPreviewMaxLanes = 8;

/** One lane of the preview: its rect inside the row and the tracks whose content it draws (one member, or the members
 *  past the cap; a member that is itself a folder brings its own members). */
struct FolderPreviewLane {
    juce::Rectangle<int> bounds;
    std::vector<TrackId> tracks;
};

struct FolderPreviewLayout {
    std::vector<FolderPreviewLane> lanes;
    int overflow = 0; ///< members drawn together in the last lane, the "+N" (0: every member has its own lane)
};

/** The lanes for `folder` in `row` (the folder row's rect in the clip lane), top to bottom in track order. */
FolderPreviewLayout layoutFolderPreview(const TimelineDoc& doc, TrackId folder, juce::Rectangle<int> row);

/** What the preview borrows from the clip lane, so it draws what the lane draws. */
struct FolderPreviewSource {
    std::function<juce::Range<int>(double startBeat, double lengthBeats)> xSpan; ///< beats to x in the lane
    /** The clip's colour as drawn now (its track's, through the drawn-muted rule and its fade). */
    std::function<juce::Colour(const Track& track, int trackIndex, const Clip& clip)> clipColour;
    /** An audio clip's waveform in `rect`, in `ink`; false when it has none to draw. */
    std::function<bool(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> rect, juce::Colour ink)> waveform;
    juce::Colour labelInk;  ///< the "+N" text
    juce::Colour labelFill; ///< the pill behind it
};

/** Paints the preview of the folder at `folderIndex` into `row`. */
void paintFolderRowPreview(juce::Graphics& g, const TimelineDoc& doc, int folderIndex, juce::Rectangle<int> row,
                           const FolderPreviewSource& source);

/** How far `drawn` (a clip colour from the drawn-muted rule) is toward muted: 0 lit, 1 muted, between while it fades.
 */
float mutedAmountOf(juce::Colour drawn) noexcept;

} // namespace synth::ui
