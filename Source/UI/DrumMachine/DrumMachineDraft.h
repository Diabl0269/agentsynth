#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeOutPicture.h"

// The drum machine's empty grid: a clip that is not in the song yet, held until the first hit makes it, and what the
// editor shows of that state (dashed outline, header cross-fade). docs/timeline/drum-machine.md#opening-it.
namespace synth::ui {

class DrumMachineDraft {
public:
    static constexpr const char* kName = "No clip yet";

    DrumMachineDraft(synth::TrackId track, double playheadBeat);

    synth::TrackId track() const noexcept { return track_; }
    /** The empty clip the grid shows; its settings are edited through doc() and id(). */
    const synth::Clip& clip() const { return *scratch_.getClip(scratchClip_); }
    synth::TimelineDoc& doc() noexcept { return scratch_; }
    synth::ClipId id() const noexcept { return scratchClip_; }

    /** Takes the free stretch of the playhead's bar on the track; false when clips leave none. */
    bool fit(const synth::TimelineDoc& song, const synth::TempoMapData& meter);
    /** Adds the clip to the song with the grid's settings; an invalid id when the track takes no clip. */
    synth::ClipId createIn(synth::TimelineDoc& song);
    /** The clip createIn() last made, and whether the song holds it where it was made. */
    synth::ClipId born() const noexcept { return born_; }
    bool holdsBornClip(const synth::TimelineDoc& song) const;

    std::int64_t seenReplaceCount = 0; ///< the song's load count when it was last read

private:
    synth::TimelineDoc scratch_;
    synth::ClipId scratchClip_;
    synth::TrackId track_;
    double playheadBeat_ = 0.0;
    synth::ClipId born_;
    double bornStart_ = 0.0;
};

/** What the editor shows of the empty grid and how it got there. */
struct DrumDraftLook {
    explicit DrumDraftLook(juce::Component& owner)
        : outline(owner) {}

    FadeAmount outline;
    FadeOutPicture header; ///< the header as it was, fading off the new one
    FadeOutPicture grid;   ///< a pattern's grid as it was, fading off the next one
    juce::String name;     ///< the clip name the header paints
    juce::String swingTooltip;
    juce::String humaniseTooltip;
    bool shown = false;
};

} // namespace synth::ui
