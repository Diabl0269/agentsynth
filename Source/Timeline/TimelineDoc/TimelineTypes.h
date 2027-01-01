#pragma once

#include "Music/MusicalScale.h"
#include <algorithm>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// The timeline's ids, enums and value types, the clip and the take lane included, for code that names them without
// needing the document model. TimelineDoc.h includes this.
namespace synth {

namespace melody {
struct HumTake; // Timeline/Melody/HumTake.h
}

class TempoMapData;

/** The song's tempo as an edit needs it: the tempo now, and the map that replaces it once the tempo changes along the
 *  song. A plain number converts, for a song of one tempo. The map is borrowed for the length of the edit. The two
 *  queries are defined in Timeline/ClipSourceTime.h. */
struct SongTempo {
    double secondsPerBeat = 0.5;
    const TempoMapData* map = nullptr;

    SongTempo(double beatSeconds, const TempoMapData* tempoMap = nullptr) noexcept
        : secondsPerBeat(beatSeconds)
        , map(tempoMap) {}
    bool varies() const noexcept;
    double secondsPerBeatAt(double beat) const noexcept;
};

enum class NoteKind; // Modules/Envelope/NoteLength.h

// One cell of a clip's drum grid as a note length: 1/`denominator`, straight, triplet or dotted. Unset (denominator 0)
// means the clip's grid is a bar cut into Clip::stepsPerBar cells.
struct DrumStep {
    NoteKind kind{};
    int denominator = 0; // 8, 16, 32 or 64 when set

    constexpr bool isSet() const noexcept { return denominator != 0; }
    constexpr bool operator==(const DrumStep&) const = default;
    double beats() const noexcept; // 0 when unset
    juce::String name() const;     // "1/16T"; empty when unset
    // Reads a name written by name(); false (and `out` untouched) for a length the drum grid does not offer.
    static bool fromName(const juce::String& name, DrumStep& out);
    static bool isValid(const DrumStep& step) noexcept; // unset is valid
};

// The grid a drum setting measured in steps was written on: a clip's grid at that moment, either kind (a bar cut into
// `stepsPerBar` cells, or `step`). Changing the clip's grid later is a view change and never touches it, so it never
// changes the sound. A setting away from its default always carries one; a default setting carries none.
struct OwnStep {
    int stepsPerBar = 0;
    DrumStep step;

    constexpr bool isSet() const noexcept { return stepsPerBar != 0 || step.isSet(); }
    constexpr bool operator==(const OwnStep&) const = default;
    double beats(double beatsPerBar) const noexcept; // 0 when unset
    juce::String name() const;                       // "1/16T", or the cells per bar ("32"); empty when unset
    static bool fromName(const juce::String& name, OwnStep& out);
};

namespace detail {

// Strongly-typed timeline id. Tagged so a ClipId can never be passed where a TrackId is
// expected: the whole point is that ids are opaque handles the doc hands out, not indices.
// Ids are assigned monotonically per doc, never reused within a doc's lifetime (removing a
// track does not free its id), and survive a toVar/fromVar round trip — the doc persists its
// next-id counters, so anything holding an id across a save/load still resolves.
// value == 0 is the "invalid / not found" sentinel every failing factory returns.
template <typename Tag>
struct TimelineId {
    std::int64_t value = 0;

    constexpr bool isValid() const noexcept { return value > 0; }

    constexpr bool operator==(const TimelineId& other) const noexcept { return value == other.value; }
    constexpr bool operator!=(const TimelineId& other) const noexcept { return value != other.value; }
    constexpr bool operator<(const TimelineId& other) const noexcept { return value < other.value; }
    constexpr bool operator>(const TimelineId& other) const noexcept { return other.value < value; }
    constexpr bool operator<=(const TimelineId& other) const noexcept { return !(other.value < value); }
    constexpr bool operator>=(const TimelineId& other) const noexcept { return !(value < other.value); }
};

struct TrackIdTag {};
struct ClipIdTag {};
struct LaneIdTag {};
struct NoteIdTag {};
struct MarkerIdTag {};
struct SectionIdTag {};
struct PlacementIdTag {};
struct TakeLaneIdTag {};

} // namespace detail

using TrackId = detail::TimelineId<detail::TrackIdTag>;
using ClipId = detail::TimelineId<detail::ClipIdTag>;
using LaneId = detail::TimelineId<detail::LaneIdTag>;
using NoteId = detail::TimelineId<detail::NoteIdTag>;
using MarkerId = detail::TimelineId<detail::MarkerIdTag>;
using SectionId = detail::TimelineId<detail::SectionIdTag>;
using PlacementId = detail::TimelineId<detail::PlacementIdTag>;
using TakeLaneId = detail::TimelineId<detail::TakeLaneIdTag>;

// One note inside a clip. startBeat is CLIP-RELATIVE (offset from the clip's own startBeat),
// so moving a clip moves its notes with it and never rewrites them. `id` is a stable,
// doc-assigned handle — never reused, and it survives a toVar/fromVar round trip the
// same way Track/Clip/Lane ids do.
struct MidiNote {
    NoteId id;
    double startBeat = 0.0;
    double lengthBeats = 1.0;
    int pitch = 60;
    int velocity = 100;
    int channel = 1;

    // Skipped when the clip is flattened; keeps its id and fields. Additive: absent in a file loads as false.
    bool muted = false;

    // Per-hit drum settings, named and ranged like the Poly Sequencer's step settings. Applied only when the
    // snapshot is built (and by Track In), never written into the notes' timing. Additive; each is saved only
    // when not its default.
    static constexpr bool isValidChance(int chance) noexcept { return chance >= 0 && chance <= 100; }
    static constexpr bool isValidRepeat(int repeat) noexcept { return repeat >= 1 && repeat <= 8; }
    static constexpr bool isValidNudge(double nudge) noexcept { return nudge >= -0.5 && nudge <= 0.5; }
    static constexpr bool isValidCondition(int hit, int of) noexcept {
        return of >= 1 && of <= 8 && hit >= 1 && hit <= of;
    }
    int chance = 100;   // percent chance the hit plays, rolled per pass
    int repeat = 1;     // hits spread evenly over one step of repeatStep (a roll / ratchet)
    bool flam = false;  // a softer grace hit just before the hit, measured in repeatStep too
    double nudge = 0.0; // of one step of nudgeStep; negative = early
    int condHit = 1;    // plays on pass condHit of every condOf passes; 1/1 = always
    int condOf = 1;
    OwnStep repeatStep; // set while repeat or flam is
    OwnStep nudgeStep;  // set while nudge is
};

// Serialised as an int, so these numbers are format. Values 4..15 are reserved for future
// kinds; a file carrying one is rejected by fromVar rather than coerced into a kind this
// build understands.
enum class TrackKind : int {
    Midi = 0,
    Audio = 1,      // Track Audio clip: docs/modules/modules.md#track-audio-module-timeline-audio-source-hidden
    Automation = 2, // holds lanes no single track owns; always last ("Unassigned automation")
    Folder = 3,     // a row that groups the tracks right below it (Track::folder); plays nothing, owns no clips
};

static_assert(static_cast<int>(TrackKind::Midi) == 0, "TrackKind is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(TrackKind::Audio) == 1, "TrackKind is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(TrackKind::Automation) == 2,
              "TrackKind is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(TrackKind::Folder) == 3, "TrackKind is serialised as an int - renumbering breaks files");

// Interpolation from a breakpoint to the next one. Serialised as an int (same contract as
// TrackKind: the numbers are format).
enum class BreakpointCurve : int {
    Hold = 0,
    Linear = 1,
    Bezier = 2, // reserved — reads/writes the `tension` field, no evaluator yet
    Jump = 3,   // the mirror of Hold: the segment plays its RIGHT point's value from its very start
};

// The highest curve number a file or an op may hold; loading checks the range [Hold, kLastBreakpointCurve].
inline constexpr int kLastBreakpointCurve = static_cast<int>(BreakpointCurve::Jump);

static_assert(static_cast<int>(BreakpointCurve::Hold) == 0,
              "BreakpointCurve is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(BreakpointCurve::Linear) == 1,
              "BreakpointCurve is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(BreakpointCurve::Bezier) == 2,
              "BreakpointCurve is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(BreakpointCurve::Jump) == 3,
              "BreakpointCurve is serialised as an int - renumbering breaks files");

// Per-lane automation record mode. Serialised as an int (same contract as TrackKind and
// BreakpointCurve: the numbers are format), and flattened into TimelineSnapshot::LaneInfo so the
// audio thread's applier can honour it without touching the doc.
//
// Semantics (the applier implements the audio half, synth::AutomationRecorder the capture half):
//   Off   — the lane is inert. Automation never plays back and nothing is ever recorded into it.
//   Read  — playback only. The default, and what a lane with no stored mode loads as.
//   Touch — plays back, but the user's hand wins WHILE a parameter gesture is in flight: the
//           applier skips a claimed parameter, and the gesture is captured and committed when the
//           user lets go. Let go and playback resumes immediately.
//   Latch — like Touch, except the capture span stays open after the gesture ends and only closes
//           on stop (or when global record is disabled) — the last value the user set "latches".
//   Write — while the transport is playing and global record is enabled, the lane does not play
//           back at all and its whole play-to-stop span is overwritten. With global record OFF a
//           Write lane behaves exactly like Read. Auto-drops to Touch on stop (Cubase behaviour).
enum class LaneRecordMode : int {
    Off = 0,
    Read = 1,
    Touch = 2,
    Latch = 3,
    Write = 4,
};

static_assert(static_cast<int>(LaneRecordMode::Off) == 0,
              "LaneRecordMode is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(LaneRecordMode::Read) == 1,
              "LaneRecordMode is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(LaneRecordMode::Touch) == 2,
              "LaneRecordMode is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(LaneRecordMode::Latch) == 3,
              "LaneRecordMode is serialised as an int - renumbering breaks files");
static_assert(static_cast<int>(LaneRecordMode::Write) == 4,
              "LaneRecordMode is serialised as an int - renumbering breaks files");

// Where an Audio track records from: nothing, a mono or stereo pair of input channels, the whole mix, or another
// track's sound (its instrument through its mixer channel).
struct AudioInputChoice {
    enum class Kind { None, Device, WholeMix, Track };
    static constexpr int kMaxChannel = 8; // highest 1-based input channel a choice may name
    Kind kind = Kind::None;
    int firstChannel = 0;    // 0-based; Device only
    int numChannels = 1;     // 1 or 2; Device only
    juce::String deviceName; // the input device at pick time, to name it while it is not connected
    TrackId sourceTrack;     // Track only; may name a track deleted since (the choice then reads "track removed")
    juce::String inputName;  // the user's name for the input on that interface; non-empty = found by name
    bool operator==(const AudioInputChoice& other) const noexcept {
        return kind == other.kind && firstChannel == other.firstChannel && numChannels == other.numChannels &&
               deviceName == other.deviceName && sourceTrack == other.sourceTrack && inputName == other.inputName;
    }
    bool operator!=(const AudioInputChoice& other) const noexcept { return !(*this == other); }
    bool isValid() const noexcept {
        if (kind == Kind::Track)
            return sourceTrack.isValid();
        return kind != Kind::Device || (firstChannel >= 0 && (numChannels == 1 || numChannels == 2) &&
                                        firstChannel + numChannels <= kMaxChannel);
    }
};

// Whether an Audio track plays its own input live: Auto while it is armed and the transport is stopped or recording,
// On always, Off never (synth::monitorHearsInput in Timeline/TrackMonitoring.h is the rule).
enum class MonitorMode { Auto, On, Off };

// What a frozen track remembers (docs/timeline/freeze.md). A frozen track plays a rendered copy of what its channel
// strip received (the instrument and inserts, before the fader) into that strip, and its chain is switched off while
// it does. The copy is a file in the project; this struct is the whole timeline-side state, so a track with no freeze
// saves and loads exactly as it did before freezing existed.
struct TrackFreeze {
    juce::String assetRef;    // the rendered file, bundle-relative like a clip's; empty = not frozen
    juce::String stripUuid;   // the channel strip the file plays into (its node uuid)
    double startBeat = 0.0;   // where the file's first frame sits on the timeline
    double lengthBeats = 0.0; // the file's length in beats, release tail included
    double bpm = 0.0;         // the tempo it was rendered at: the file follows the song's tempo from there

    bool active() const noexcept { return assetRef.isNotEmpty(); }
};

/** The snapshot's id for a frozen track's player; negative so it never meets a doc clip id (which start at 1). */
inline std::int64_t frozenPlayerClipId(std::int64_t trackId) noexcept { return -trackId; }

// One drawn point of a clip's controller curve. Beats are clip-relative; `curve` and `tension` describe the segment to
// the next point, exactly as an automation breakpoint's do.
struct CcPoint {
    double beat = 0.0;
    double value = 0.0; // 0..127
    float tension = 0.0f;
    int curve = 1; // a BreakpointCurve value; 1 = Linear
    bool operator==(const CcPoint&) const = default;
};

struct CcLane {
    int controller = 1;          // the mod wheel
    std::vector<CcPoint> points; // sorted by beat, beats unique, never empty
    bool operator==(const CcLane&) const = default;
};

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
    // Each fade's bend, -1..1 (0 = straight), played and drawn by synth::fadeCurveGain. Saved only when not 0.
    double fadeInCurve = 0.0;
    double fadeOutCurve = 0.0;

    // Where inside the ASSET this clip starts reading, in seconds. Seconds rather than beats
    // because it indexes a recorded file, whose samples do not move when the tempo map does.
    double sourceStartSeconds = 0.0;

    // The tempo the asset was made at, for a loop that follows the song's: playback stretches it live so each beat
    // lands on a song beat. 0 = plays at its own speed. Read through clipSecondsPerBeat. Saved only when set.
    static constexpr double kMinSourceBpm = 10.0;
    static constexpr double kMaxSourceBpm = 1000.0;
    static constexpr bool isValidSourceBpm(double bpm) noexcept {
        return bpm == 0.0 || (bpm >= kMinSourceBpm && bpm <= kMaxSourceBpm);
    }
    double sourceBpm = 0.0;
    double pitchSemitones = 0.0; // audio only: shifted this far at the same speed
    // On a track's own clip: the take lane its sound was picked or copied from. Only breaks a tie between lanes that
    // hold the same sound (synth::litSpansOf); may name a lane that is gone. Saved only when set.
    TakeLaneId pickedLane;
    // A muted clip contributes nothing to TimelineSnapshot, whatever Track::muted says. Additive.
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
    // Variation: how much of the beat changes on each pass (0 = as written). Applied while playing only.
    static constexpr bool isValidShare(double share) noexcept { return share >= 0.0 && share <= 1.0; }
    double variation = 0.0; // 0..1
    // The genre the Ideas popover last filled this clip with (an index of the Ideas styles); -1 = none. Shown nowhere
    // on the clip or timeline; it only keeps the popover's chip lit and leans the popover's takes. Never played.
    static constexpr int kNoDrumStyle = -1;
    static constexpr int kMaxDrumStyle = 63;
    static constexpr bool isValidDrumStyle(int style) noexcept {
        return style >= kNoDrumStyle && style <= kMaxDrumStyle;
    }
    int drumStyle = kNoDrumStyle;
    // A drum's own pattern length, swing, density and chance; absent = follows the clip and plays as written. Sorted by
    // pitch, unique; an entry with every default is removed.
    static constexpr int kMaxRowLengthSteps = 256;
    struct DrumRow {
        int pitch = 0;
        int lengthSteps = 0;  // 0 = the clip's length
        double swing = -1.0;  // < 0 = the clip's swing
        double density = 0.5; // 0..1: below the default thins the drum's hits, above it adds some
        double chance = 1.0;  // 0..1: scales every hit's own chance
        OwnStep lengthStep;
        OwnStep swingStep;
        bool operator==(const DrumRow&) const = default;
        bool followsClip() const noexcept { return lengthSteps == 0 && swing < 0.0 && density == 0.5 && chance == 1.0; }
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
    std::shared_ptr<const melody::HumTake> humTake; // a converted clip's hum; cuts, glues, stretches drop it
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

// The live values of a clip's fades, fade curves and gain while a handle is dragged. TimelineDoc holds at most one;
// TimelineSnapshot::buildFrom plays it in place of the stored values. Never saved, undone or revisioned.
struct ClipMixPreview {
    ClipId clip;
    double fadeInBeats = 0.0;
    double fadeOutBeats = 0.0;
    double fadeInCurve = 0.0;
    double fadeOutCurve = 0.0;
    double gainDb = 0.0;

    bool operator==(const ClipMixPreview& o) const noexcept {
        return clip == o.clip && fadeInBeats == o.fadeInBeats && fadeOutBeats == o.fadeOutBeats &&
               fadeInCurve == o.fadeInCurve && fadeOutCurve == o.fadeOutCurve && gainDb == o.gainDb;
    }
};

} // namespace synth
