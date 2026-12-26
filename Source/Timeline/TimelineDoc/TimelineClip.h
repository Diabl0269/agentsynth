#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"

#include <cstdint>
#include <juce_core/juce_core.h>
#include <optional>
#include <utility>
#include <vector>

// The clip and the take lane that holds clips, for code that needs them without the document. TimelineDoc.h includes
// this.
namespace synth {

// Notes stay sorted by (startBeat, pitch, id). A new field must be added to sameClipContent
// (TimelineDocSectionSync.cpp), or sections will not notice it changed. One Clip type covers MIDI and audio; the
// track's TrackKind says which half a player reads. Audio fields are additive.
struct Clip {
    ClipId id;
    juce::String name;
    std::int64_t linkGroup = 0; // 0 = not linked; MIDI clips sharing a non-zero value share notes and length
    double startBeat = 0.0;
    double lengthBeats = 4.0;
    std::vector<MidiNote> notes;

    std::vector<CcLane> ccLanes; // drawn controller curves, sorted by controller

    // The audio asset, relative to the bundle root; empty for a MIDI clip. Anything else is rejected (security).
    juce::String assetRef;

    // Playback gain applied to the asset, in dB; unbounded here (no model-level ceiling).
    double gainDb = 0.0;

    // Fades in beats from the clip's own start / end; never negative.
    double fadeInBeats = 0.0;
    double fadeOutBeats = 0.0;

    // Where inside the ASSET this clip starts reading, in seconds. Seconds rather than beats
    // because it indexes a recorded file, whose samples do not move when the tempo map does.
    double sourceStartSeconds = 0.0;

    // The tempo the asset was made at, for an audio clip that follows the song's tempo (a loop): playback stretches
    // it live so each of its beats lands on a song beat, whatever the tempo is now. 0 = it plays at its own speed (a
    // recording). Read through clipSecondsPerBeat. Saved only when set.
    static constexpr double kMinSourceBpm = 10.0;
    static constexpr double kMaxSourceBpm = 1000.0;
    static constexpr bool isValidSourceBpm(double bpm) noexcept {
        return bpm == 0.0 || (bpm >= kMinSourceBpm && bpm <= kMaxSourceBpm);
    }
    double sourceBpm = 0.0;

    // A muted clip contributes nothing to TimelineSnapshot. Independent of Track::muted. Additive.
    bool muted = false;

    // Drum-machine view of the clip: grid and per-pitch mute/solo (applied when the snapshot is built, never written to
    // MidiNote::muted). Additive; written only when non-default.
    static constexpr int kDefaultStepsPerBar = 16;
    static constexpr bool isValidStepsPerBar(int steps) noexcept {
        return steps == 8 || steps == 16 || steps == 32 || steps == 64;
    }
    int stepsPerBar = kDefaultStepsPerBar; // 8, 16, 32 or 64; ignored while drumStep is set
    DrumStep drumStep;                     // the cell as a note length; read the grid through stepBeats()
    double stepBeats(double beatsPerBar) const noexcept;
    OwnStep gridStep() const noexcept; // the grid as the own step a setting written now takes
    // Swing: every second step of swingStep's grid (the odd ones, counting from 0) starts later. 0.5 is straight, 0.75
    // a shuffle; applied in TimelineSnapshot::buildFrom, never written into the notes.
    static constexpr double kStraightSwing = 0.5;
    static constexpr double kMaxSwing = 0.75;
    static constexpr bool isValidSwing(double swing) noexcept { return swing >= kStraightSwing && swing <= kMaxSwing; }
    double swing = kStraightSwing;
    OwnStep swingStep;
    // Humanise: small deterministic random loudness and timing per hit, applied in the snapshot only.
    double humanise = 0.0; // 0..1
    OwnStep humaniseStep;
    // The genre the Ideas popover last filled this clip with (an index of the Ideas styles); -1 = none. Shown nowhere
    // on the clip or timeline; it only keeps the popover's chip lit and leans the popover's takes. Never played.
    static constexpr int kNoDrumStyle = -1;
    static constexpr int kMaxDrumStyle = 63;
    static constexpr bool isValidDrumStyle(int style) noexcept {
        return style >= kNoDrumStyle && style <= kMaxDrumStyle;
    }
    int drumStyle = kNoDrumStyle;
    // A drum's own pattern length and swing; absent = follows the clip. Sorted by pitch, unique; an entry with
    // both defaults is removed.
    static constexpr int kMaxRowLengthSteps = 256;
    struct DrumRow {
        int pitch = 0;
        int lengthSteps = 0; // 0 = the clip's length
        double swing = -1.0; // < 0 = the clip's swing
        OwnStep lengthStep;
        OwnStep swingStep;
        bool operator==(const DrumRow&) const = default;
    };
    static constexpr bool isValidHumanise(double amount) noexcept { return amount >= 0.0 && amount <= 1.0; }
    static constexpr bool isValidRowLength(int steps) noexcept { return steps >= 0 && steps <= kMaxRowLengthSteps; }
    std::vector<DrumRow> drumRows;
    std::vector<int> mutedPitches; // sorted, unique, 0..127
    std::vector<int> soloPitches;  // sorted, unique, 0..127

    // Piano roll scale choice (nullopt = none made) and "show only scale notes". Per clip; additive.
    std::optional<synth::MusicalScale> scale;
    bool scaleVisible = false;
    // The note range the piano roll's scale panel shows (lowest, highest; 0..127, low <= high); nullopt = never moved.
    std::optional<std::pair<int, int>> noteRange;

    // Where a stretched audio clip's sound came from: the original asset, and how `assetRef` relates to it.
    // Time t seconds into `assetRef` is `offsetSeconds + t * ratio` seconds into the original (ratio > 1: the
    // original was sped up to make the copy). A new stretch renders from here, never from the stretched copy.
    // Saved only when set; cleared whenever the clip points at another asset.
    struct StretchOrigin {
        juce::String assetRef;
        double offsetSeconds = 0.0;
        double ratio = 1.0;
        bool operator==(const StretchOrigin&) const = default;
    };
    std::optional<StretchOrigin> stretchOrigin;
};

// Seconds of a clip's asset that one timeline beat covers: the asset's own beat for a clip that follows the song's
// tempo (Clip::sourceBpm), else the song's beat. Every beat-to-source conversion for a clip goes through this.
inline double clipSecondsPerBeat(double sourceBpm, double songSecondsPerBeat) noexcept {
    return sourceBpm > 0.0 ? 60.0 / sourceBpm : songSecondsPerBeat;
}
inline double clipSecondsPerBeat(const Clip& clip, double songSecondsPerBeat) noexcept {
    return clipSecondsPerBeat(clip.sourceBpm, songSecondsPerBeat);
}

// One take lane of an audio track: clips that wait beside the track (docs/timeline/take-comping.md). They are ordinary
// clips with ids of their own, sorted like a track's, and they are heard only through the comp or a solo. Lane ids come
// from the automation lanes' counter, so they are unique in the document.
struct TakeLane {
    TakeLaneId id;
    juce::String name;
    std::vector<Clip> clips;
};

// A row that holds clips: a track itself, or one of its take lanes. A TrackId converts to the track's own row.
struct ClipRow {
    TrackId track;
    TakeLaneId lane; // invalid = the track's own row

    constexpr ClipRow() = default;
    constexpr ClipRow(TrackId t) noexcept
        : track(t) {}
    constexpr ClipRow(TrackId t, TakeLaneId l) noexcept
        : track(t)
        , lane(l) {}
    /** The lane that does not exist yet: TimelineDoc::settleRow turns it into a real one. */
    static constexpr ClipRow newLaneOf(TrackId t) noexcept { return {t, TakeLaneId{-1}}; }
    constexpr bool isLane() const noexcept { return lane.value != 0; }
    constexpr bool isNewLane() const noexcept { return lane.value == -1; }
    constexpr bool operator==(const ClipRow&) const = default;
    constexpr bool operator<(const ClipRow& o) const noexcept {
        return track != o.track ? track < o.track : lane < o.lane;
    }
};

} // namespace synth
