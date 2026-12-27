#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"

#include <cstdint>
#include <functional>
#include <juce_core/juce_core.h>
#include <map>
#include <optional>
#include <set>
#include <type_traits>
#include <utility>
#include <vector>

namespace synth {

class TempoMapData;
struct TrackRow;  // TrackFolderNesting.h
struct TrackSpot; // likewise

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

    // The tempo the asset was made at, for a loop that follows the song's: playback stretches it live so each beat
    // lands on a song beat. 0 = plays at its own speed. Read through clipSecondsPerBeat. Saved only when set.
    static constexpr double kMinSourceBpm = 10.0;
    static constexpr double kMaxSourceBpm = 1000.0;
    static constexpr bool isValidSourceBpm(double bpm) noexcept {
        return bpm == 0.0 || (bpm >= kMinSourceBpm && bpm <= kMaxSourceBpm);
    }
    double sourceBpm = 0.0;
    double pitchSemitones = 0.0; // audio only: shifted this far at the same speed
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

// One automated parameter. Identity is the (nodeUuid, paramId) pair, doc-wide: there is at
// most one lane per bound parameter anywhere in the document.
struct AutomationLane {
    // The parameter's range as it was when the lane was created. Breakpoint values are stored
    // DENORMALISED (in the parameter's own units), so a later build that widens or narrows the
    // range can compare against this snapshot and notice, instead of silently reinterpreting
    // every point.
    struct RangeSnapshot {
        float minValue = 0.0f;
        float maxValue = 1.0f;
        float defaultValue = 0.0f;
    };

    struct Breakpoint {
        double beat = 0.0;
        double value = 0.0;
        float tension = 0.0f;                                  // Curve shape, +-kMaxLaneTension; unused by Hold/Jump
        int curve = static_cast<int>(BreakpointCurve::Linear); // a BreakpointCurve value
    };

    LaneId id;
    juce::String nodeUuid; // the graph node's "uuid" property — NOT its integer NodeID, which
                           // merge-mode graph apply is free to renumber
    juce::String paramId;
    RangeSnapshot range;
    std::vector<Breakpoint> points; // sorted by beat; beats are unique (a second insert at the
                                    // same beat replaces the existing point)

    // The parameter's index, captured once at lane creation; -1 = no hint. Additive.
    int paramIndexHint = -1;

    // A LaneRecordMode value, stored as an int because it is serialised as one. Read is the
    // default and what a file that predates the field loads as. Written through
    // TimelineDoc::setLaneRecordMode, which validates the range — a raw int outside 0..4 must never
    // reach the snapshot, where the applier switches on it.
    int recordMode = static_cast<int>(LaneRecordMode::Read);

    // Routing keys of the lane's modulator rows, in display order (saved; empty = graph order).
    std::vector<juce::String> modulatorOrder;

    // The lane's own row height on top of the shared zoom (its modulator rows have their own); saved, omitted at 1.0.
    static constexpr double kMinHeightScale = 0.5;
    static constexpr double kMaxHeightScale = 4.0;
    double heightScale = 1.0;
    // Each modulator row's own height, by modulatorOrder key; saved. At its smallest a row is one line at every zoom.
    static constexpr double kMinModulatorHeightScale = 0.18;
    std::map<juce::String, double> modulatorHeightScales;
    // The height of a modulator row with no entry above; a file without it loads it as heightScale.
    double modulatorHeightScale = 1.0;
    double modulatorRowScale(const juce::String& key) const {
        const auto it = modulatorHeightScales.find(key);
        return it != modulatorHeightScales.end() ? it->second : modulatorHeightScale;
    }

    // Runtime only: nodeUuid is set but resolves to no live node. Only TimelineDoc::reconcileBindings writes it;
    // it is never saved, and an orphaned lane is kept for re-binding.
    bool orphaned = false;
};

// Declared in ClipEdgeSizing.h, which needs Clip complete.
enum class ClipSizingMode;
enum class ClipEdge;

// Clips within a track stay sorted by (startBeat, id). Overlapping clips are legal in the
// model — whether the UI allows drawing them is a policy decision made higher up.
struct Track {
    TrackId id;
    TrackKind kind = TrackKind::Midi;
    juce::String name;
    juce::uint32 colourArgb = 0xff808080; // UI-neutral placeholder; the editor picks real colours
    bool muted = false;
    bool soloed = false;
    bool armed = false;
    // Track folders (docs/timeline/track-folders.md). A member names its folder row; the members sit right below it.
    TrackId folder;         // invalid = top level; a Folder row may name the folder that holds it
    bool collapsed = false; // Folder rows only: everything inside is hidden
    // The clip row's height relative to the timeline's shared row height (1 = default). Display
    // data only, saved with the project; always within [kMinHeightScale, kMaxHeightScale].
    static constexpr double kMinHeightScale = 0.5;
    static constexpr double kMaxHeightScale = 4.0;
    double heightScale = 1.0;
    juce::String bindingUuid; // MIDI tracks: uuid of the Track In node this track feeds.
                              // May be empty — an unbound track is legal, it just plays nowhere.
    // MIDI tracks: the input that records into the track. Both at their defaults = every input, any channel.
    static constexpr int kMaxMidiInputChannel = 16;
    juce::String midiInputId;   // the device's stable identifier; empty = all MIDI inputs
    juce::String midiInputName; // the device's display name, kept to name it while it is not connected
    int midiInputChannel = 0;   // 0 = any channel, else 1..kMaxMidiInputChannel
    bool recordsEveryMidiInput() const noexcept { return midiInputId.isEmpty() && midiInputChannel == 0; }
    AudioInputChoice audioInput;                 // Audio tracks only; None records nothing
    MonitorMode monitorMode = MonitorMode::Auto; // Audio tracks only
    std::vector<Clip> clips;
    std::vector<TakeSet> takeSets; // Audio tracks: recorded takes and their comps (Timeline/TakeComp.h)
    std::vector<AutomationLane> lanes;
    TrackFreeze freeze; // frozen playback (docs/timeline/freeze.md); a frozen track's clips and notes are locked

    // RUNTIME-ONLY: same contract as AutomationLane::orphaned, but for bindingUuid — see
    // that field's comment for the full unbound-vs-orphaned distinction. Never written by toVar,
    // always false after fromVar, and the only writer is TimelineDoc::reconcileBindings.
    bool orphaned = false;
};

// One named position in the arrangement, drawn as a flag on the ruler.
struct Marker {
    MarkerId id;
    double beat = 0.0;
    juce::String text;
    juce::uint32 colourArgb = 0xffE0A33D; // amber; the editor overwrites this from the theme
};

// A placement's music, relative to its start and ignoring ids: clips by track, breakpoints by lane.
struct PlacementContent {
    std::map<std::int64_t, std::vector<Clip>> clips;
    std::map<std::int64_t, std::vector<AutomationLane::Breakpoint>> points;
};

// One take of a section's music. Letter 0 (A) owns every track; any other variation holds only `ownTracks` itself
// and shares every other track with A, so an edit to a shared track reaches every placement that shares it.
// `stored` keeps the music while no placement plays the variation (all tracks for A, own tracks otherwise).
struct SectionVariation {
    int letter = 0;
    std::set<std::int64_t> ownTracks;
    PlacementContent stored;
};

// A named stretch of bars across every track. It plays at one or more placements; each placement plays one of the
// section's variations, and placements that play the same variation hold the same music on the tracks it owns.
struct Section {
    SectionId id;
    juce::String name;
    juce::uint32 colourArgb = 0xff4FC1FF;
    double lengthBeats = 16.0;
    std::vector<SectionVariation> variations = std::vector<SectionVariation>(1); // never empty; [0] is letter 0
};

// One place a section plays: [startBeat, startBeat + the section's length). Placements never overlap.
struct SectionPlacement {
    PlacementId id;
    SectionId section;
    double startBeat = 0.0;
    int variation = 0; // a letter present in its section
};

// Time opened at one placement's end when a section grows to hold a clip (TimelineDoc::growSectionsToFit): everything
// from `atBeat` on moved later by `lengthBeats`.
struct SectionGrowth {
    double atBeat = 0.0;
    double lengthBeats = 0.0;
};

// What to do with the music already at a drop target.
enum class SectionDropMode { MakeRoom, Cover };

// True when two clips hold the same music and settings, ignoring ids and link groups; startBeat is compared as given.
bool sameClipContent(const Clip& a, const Clip& b);
// True when two contents are equal as above.
bool samePlacementContent(const PlacementContent& a, const PlacementContent& b);

// The timeline's message-thread document model: tracks, clips, notes, automation lanes, markers and sections.
class TimelineDoc {
public:
    TimelineDoc() = default;

    class Listener {
    public:
        virtual ~Listener() = default;
        // Fired once per effective mutation, after the edit is complete and the revision has
        // been bumped. The doc is fully consistent (all sorted invariants hold) when this runs.
        virtual void timelineChanged(const TimelineDoc& doc) = 0;
    };

    void addListener(Listener* listener);
    void removeListener(Listener* listener);

    // While one is alive, edits still apply and bump the revision, but listeners hear nothing; when the outermost one
    // ends, they hear one timelineChanged if anything changed. For a caller that makes many edits in a row (an AI
    // plan placing a song's notes), so the panels refresh once instead of once per note.
    class NotificationBatch {
    public:
        explicit NotificationBatch(TimelineDoc& doc);
        ~NotificationBatch();
        NotificationBatch(const NotificationBatch&) = delete;
        NotificationBatch& operator=(const NotificationBatch&) = delete;

    private:
        TimelineDoc& doc_;
    };

    // -- Hard caps ------------------------------------------------------------
    // The model is bounded before validateTimeline ever sees untrusted input: both the
    // mutation API and fromVar REJECT anything that would exceed a cap rather than clamping or
    // truncating, so a doc in memory can never be larger than these allow. Sized well above
    // anything a human would author by hand.
    static constexpr int kMaxTracks = 256;
    static constexpr int kMaxClipsPerTrack = 4096;
    static constexpr int kMaxNotesPerClip = 16384;
    static constexpr int kMaxLanesPerTrack = 512;
    static constexpr int kMaxBreakpointsPerLane = 16384;
    static constexpr int kMaxMarkers = 1024;
    static constexpr int kMaxSections = 256;
    static constexpr int kMaxPlacements = 1024;
    static constexpr int kMaxVariations = 26; // letters A..Z
    // Clips held by variations no placement plays, across the whole document (they are not on any track).
    static constexpr int kMaxStoredVariationClips = 100000;
    // Longest marker label the model holds. A label is a cue name, not a document: an over-long
    // one is REJECTED (by the mutation API, by fromVar and by synth::validateTimeline alike),
    // never truncated — truncating would silently store something other than what was asked for.
    static constexpr int kMaxMarkerTextLength = 128;

    // Upper bound on any id or next-id counter fromVar() accepts, so `id + 1` on the next
    // allocation can never signed-overflow. Generous relative to anything kMaxTracks etc. could
    // ever assign, but far below INT64_MAX.
    static constexpr std::int64_t kMaxIdValue = 1'000'000'000'000'000; // 1e15

    // Written as the "version" field of toVar() and required (exactly) by fromVar(). Bump only
    // for a genuinely breaking change — adding a field is additive and must not bump it.
    static constexpr int kFormatVersion = 1;

    // -- Tracks ---------------------------------------------------------------
    // Appends a track; Automation tracks stay last on every path. Invalid TrackId at kMaxTracks.
    TrackId addTrack(TrackKind kind, const juce::String& name);
    // Removes the track and everything on it. The id is retired, never reissued.
    bool removeTrack(TrackId id);
    // Moves the track to newIndex in tracks[] — display/serialization order only; the track's id,
    // clips, lanes and binding are untouched, and nothing downstream (the audio-thread snapshot,
    // TimelineClipLaneArea) keys a track by its position, only by id/uuid, so this is safe to call
    // at any time. newIndex is clamped to the non-Automation slots (an Automation track never
    // moves). No-op (no revision bump, no notification) when id doesn't resolve or is at newIndex.
    bool moveTrack(TrackId id, int newIndex);
    // The whole order in one step (a permutation of the non-Automation ids); false when it is not one, or when it
    // tears a moved folder from its block. `moved` are the tracks the user dragged: where they landed decides their
    // folder (planTrackOrder, TrackFolderNesting.h).
    bool setTrackOrder(const std::vector<TrackId>& order, const std::vector<TrackId>& moved = {});
    // Track folders (TimelineDocFolders.cpp), each one step. placeTracks puts `moved` in the folder and at the place
    // named; stepTracks moves each one place up (-1) or down (+1); both false when nothing can move. groupTracks puts
    // `members` (tracks and folders) in a new Folder row where the first of them stood; invalid TrackId when nothing
    // qualifies. ungroupFolder removes the row and leaves its members in the folder that held it. A Folder's own
    // muted/soloed (setTrackMuted/Soloed) apply at play to everything inside it.
    bool placeTracks(const std::vector<TrackId>& moved, const TrackSpot& spot);
    bool stepTracks(const std::vector<TrackId>& moved, int direction, bool pastTracks = false);
    TrackId groupTracks(const std::vector<TrackId>& members, const juce::String& name, juce::uint32 colourArgb);
    bool ungroupFolder(TrackId folder);
    bool setFolderCollapsed(TrackId folder, bool collapsed);
    // Removes every lane-less, clip-less Automation track as one mutation; false when none.
    bool removeEmptyAutomationTracks();
    bool setTakeSets(TrackId track, std::vector<TakeSet> sets); // Audio tracks; validated (TimelineDocTakes.cpp)
    bool setTrackName(TrackId id, const juce::String& name);
    bool setTrackColour(TrackId id, juce::uint32 colourArgb);
    bool setTrackMuted(TrackId id, bool muted);
    bool setTrackSoloed(TrackId id, bool soloed);
    bool setTrackArmed(TrackId id, bool armed);
    // Clamped to [Track::kMinHeightScale, Track::kMaxHeightScale]; non-finite is refused.
    bool setTrackHeightScale(TrackId id, double scale);
    // Puts every track back at the default height scale as one mutation; false when none differed.
    bool resetTrackHeightScales();
    // MIDI tracks only; `channel` in [0, Track::kMaxMidiInputChannel]. An empty `deviceId` means all inputs.
    bool setTrackMidiInput(TrackId id, const juce::String& deviceId, const juce::String& deviceName, int channel);
    // Audio tracks only; refuses an invalid choice. A non-Device choice drops the channels and device name.
    bool setTrackAudioInput(TrackId id, const AudioInputChoice& choice);
    // Audio tracks only.
    bool setTrackMonitorMode(TrackId id, MonitorMode mode);
    // Binds the track to a graph node by its "uuid" property. Pass an empty string to unbind.
    bool setTrackBinding(TrackId id, const juce::String& nodeUuid);
    bool setTrackFreeze(TrackId id, const TrackFreeze& freeze); // freeze.md; an inactive one unfreezes
    bool hasFrozenTrack() const noexcept;                       // true while any track plays frozen
    // Why time and sections cannot move now ("Unfreeze <track> to ..."), or empty. Every op that would move them
    // refuses then and keeps this line until takeRefusal() reads it.
    juce::String timeEditRefusal() const;
    juce::String takeRefusal();
    bool hasRefusal() const noexcept { return pendingRefusal.isNotEmpty(); }
    // Copies `source` directly below it with fresh ids; `uuidRemap` rebinds the copy (see the definition).
    TrackId duplicateTrack(TrackId source, const juce::String& name, juce::uint32 colourArgb,
                           const std::map<juce::String, juce::String>& uuidRemap);

    // nullptr once the track is gone. The pointer is invalidated by the next mutation — never
    // hold it across one.
    const Track* getTrack(TrackId id) const;
    const std::vector<Track>& getTracks() const noexcept { return tracks; }

    // Beat of the last clip's end across every track (startBeat + lengthBeats, maximised), 0.0 if
    // no track has a clip. This is "the whole arrangement" for export/bounce — deliberately blind
    // to automation lanes and markers, which have no audible length of their own.
    double getArrangementEndBeat() const noexcept;

    // -- Clips ----------------------------------------------------------------
    // startBeat must be finite and >= 0, lengthBeats finite and > 0. Inserted in sorted
    // position; returns an invalid ClipId on rejection.
    ClipId addClip(TrackId trackId, double startBeat, double lengthBeats, const juce::String& name);
    bool removeClip(ClipId id);
    // Re-seats the clip at its new sorted position; notes move with it (they are clip-relative).
    bool moveClip(ClipId id, double newStartBeat);
    // moveClip's cross-track sibling — the model half of dragging a clip onto another lane.
    // Validates exactly what moveClip and addClip do (finite newStartBeat >= 0; no clamping, no
    // overlap policy — overlapping clips are legal in this model; the DESTINATION track's
    // kMaxClipsPerTrack cap applies, since that is the vector the clip ends up in) plus two rules
    // of its own:
    //   - `destTrack` must exist, and
    //   - the clip's PAYLOAD must match what the destination track plays: a clip with a non-empty
    //     assetRef may only land on a TrackKind::Audio track, and a MIDI clip (empty assetRef) only
    //     on a TrackKind::Midi one. Automation tracks accept neither.
    // That kind check is deliberately stricter than the rest of the model, which is permissive on
    // purpose (see synth::Clip — the track's kind, not the clip's contents, decides which half is
    // flattened, so a stray note or a stray assetRef is inert rather than half-played). A DRAG is
    // the one moment where the user states an intent about which lane a clip belongs to, so
    // refusing the drop is far better than silently parking an audio clip somewhere that will
    // never make a sound.
    //
    // `destTrack` == the clip's current track is not a special case to the caller: it behaves
    // EXACTLY like moveClip(id, newStartBeat), no-op included (moving to where it already is
    // returns true without bumping the revision), and skips the kind check — an in-place drag must
    // never fail on data the model already tolerates.
    //
    // Notes are clip-relative, so the payload moves untouched; the clip keeps its id, its name, its
    // muted flag and every audio field. One mutation.
    bool moveClipToTrack(ClipId id, TrackId destTrack, double newStartBeat);
    bool resizeClip(ClipId id, double newLengthBeats);
    // Renames the clip. The name is TRIMMED first and a name that is empty after trimming is REJECTED (no mutation)
    // rather than stored: a blank title looks like a rendering bug in the lane. No length cap and no other
    // sanitisation, matching setTrackName. Setting the name the clip already has (post-trim) is a no-op.
    bool setClipName(ClipId id, const juce::String& name);
    // Mutes / un-mutes the clip: a muted clip is excluded WHOLESALE from TimelineSnapshot (see
    // Clip::muted). Setting the flag it already has is a no-op — no revision bump, no notification.
    bool setClipMuted(ClipId id, bool muted);
    // Drum-machine settings; a no-op change returns true, a value out of range false. The two grids replace each other
    // and are a view: every setting below keeps the grid it was written on, `step` or, when unset, the clip's now.
    bool setClipStepsPerBar(ClipId id, int stepsPerBar);
    bool setClipDrumStep(ClipId id, DrumStep step);
    // Swing must be 0.5 to 0.75, else false.
    bool setClipSwing(ClipId id, double swing, OwnStep step = {});
    // Humanise 0..1.
    bool setClipHumanise(ClipId id, double amount, OwnStep step = {});
    // The Ideas genre (-1 clears, else 0..Clip::kMaxDrumStyle).
    bool setClipDrumStyle(ClipId id, int style);
    // A drum's own length (0 clears, else 1..kMaxRowLengthSteps) and swing (< 0 clears, else isValidSwing).
    bool setClipRowLength(ClipId id, int pitch, int lengthSteps, OwnStep step = {});
    bool setClipRowSwing(ClipId id, int pitch, double swing, OwnStep step = {});
    bool setClipScale(ClipId id, std::optional<synth::MusicalScale> scale, bool visible);
    bool setClipNoteRange(ClipId id, std::optional<std::pair<int, int>> range);
    bool setClipControllerLane(ClipId id, int controller, std::vector<CcPoint> points); // empty points remove it
    bool setClipPitchMuted(ClipId id, int pitch, bool muted);
    bool setClipPitchSoloed(ClipId id, int pitch, bool soloed);

    const Clip* getClip(ClipId id) const;
    const Track* getTrackForClip(ClipId id) const;

    // Splits the clip at atBeat (CLIP-RELATIVE, must land strictly inside (0, length), else
    // rejected). The original id stays on the left part (selection stability); the right part
    // gets a freshly-assigned id. Notes entirely before the split stay on the left clip
    // untouched; notes entirely at/after it move to the right clip, re-based to its new start;
    // a note straddling the boundary is itself split in two — the left half keeps the original
    // note's id and is truncated to end exactly at the boundary, the right half gets a new id,
    // starts at beat 0, and runs for the remainder, with the same pitch/velocity/channel/muted.
    // BOTH halves inherit the source clip's `muted` flag: a split is a cut, not an edit of what
    // the user muted, so cutting a muted clip in two must not make half of it audible. One
    // mutation. Returns a pair of invalid ids if the clip doesn't exist, atBeat is out of range,
    // or the track is already at kMaxClipsPerTrack.
    std::pair<ClipId, ClipId> splitClip(ClipId id, double atBeat);
    // Joins clip b into clip a: both must be on the same track, a must start strictly before b,
    // and they must not overlap (a gap between them is legal and becomes silence) — overlapping
    // clips are rejected so note re-basing stays unambiguous. On success, a is extended to span
    // [a.start, b.end), b's notes are re-based by (b.start - a.start) and merged into a's note
    // list (sorted merge), b is removed, and one mutation fires. The result keeps A's `muted`
    // flag — a is the clip that survives, so its state is the one that survives with it, the same
    // rule its asset, gain and source offset already follow. Each merged NOTE keeps its own muted
    // flag, which is a property of the note rather than of either clip. Rejected if the merged note
    // count would exceed kMaxNotesPerClip.
    bool joinClips(ClipId a, ClipId b);
    // Appends a copy of the clip immediately after it (new start = start + length), same name,
    // length and `muted` flag, with a fresh id for the clip and for every one of its (deep-copied)
    // notes — each of which keeps its own muted flag. Rejects if the track is already at
    // kMaxClipsPerTrack.
    ClipId duplicateClip(ClipId id);
    // duplicateClip whose copy shares the source's link group. MIDI clips only (invalid id for audio).
    ClipId duplicateClipLinked(ClipId id);
    // Takes the clip out of its link group, keeping its notes; false when it is not linked.
    bool makeClipUnique(ClipId id);
    // How many OTHER clips share this clip's link group; 0 when it is unlinked or missing.
    int countLinkedClips(ClipId id) const;

    // -- Ranges (the Range tool's composed edits; see TimelineDocRanges.cpp) -----------------
    // Every call below takes the caller's `secondsPerBeat` (finite, > 0, else rejected) — this doc
    // has no tempo, and moving an audio clip's left edge must advance its sourceStartSeconds.
    // splitClip plus that advance for an audio right half. Same rejections as splitClip.
    std::pair<ClipId, ClipId> splitClipAtTempo(ClipId id, double atBeat, double secondsPerBeat);
    // Left edge to absolute `newStartBeat`, strictly inside the clip; the end stays put.
    bool trimClipStart(ClipId id, double newStartBeat, double secondsPerBeat);
    // MIDI clips only: left edge to `newStartBeat`, end fixed, notes keep their absolute beat.
    bool resizeClipLeft(ClipId id, double newStartBeat);
    // The dragged edge to absolute `edgeBeat` (the other fixed), notes per `mode`. Audio: left Trim with `tempo` only.
    bool resizeClipEdge(ClipId id, ClipEdge edge, ClipSizingMode mode, double edgeBeat,
                        const TempoMapData* tempo = nullptr);
    // Right edge to absolute `newEndBeat`, strictly inside the clip; notes past it are cut.
    bool trimClipEnd(ClipId id, double newEndBeat);
    // Splits one clip at whichever of the two beats lie inside it; returns the piece between them (`id` if uncut).
    ClipId splitClipAtRangeEdges(ClipId id, double startBeat, double endBeat, double secondsPerBeat);
    // Splits `tracks`' clips at both edges; returns the clips then wholly inside [start, end).
    std::vector<ClipId> splitClipsAtRangeEdges(const std::vector<TrackId>& tracks, double startBeat, double endBeat,
                                               double secondsPerBeat);
    // Clears [start, end) on `tracks`; `closeGap` pulls later clips left. False if nothing changed.
    bool deleteRange(const std::vector<TrackId>& tracks, double startBeat, double endBeat, bool closeGap,
                     double secondsPerBeat);
    // The part of `clip` inside [start, end) as a detached copy, or nullopt if they don't overlap.
    static std::optional<Clip> clipToRange(const Clip& clip, double startBeat, double endBeat, double secondsPerBeat);

    // -- Audio clips ------------------------------------------------------------
    // Points the clip at an audio asset. `assetRef` MUST be bundle-root-relative — an absolute
    // path, a Windows drive letter, a leading '/' or '\', or any `..` segment is REJECTED outright
    // (no mutation, returns false), because a bundle is a document that gets handed to other
    // machines. Passing an EMPTY assetRef is legal and means "this clip has no asset" (the MIDI
    // default); `sourceStartSeconds` must be finite and >= 0. Setting exactly what the clip
    // already has is a no-op, like every other setter here.
    bool setClipAsset(ClipId id, const juce::String& assetRef, double sourceStartSeconds);
    // Records (or, with nullopt, forgets) the original a stretched clip's asset came from. Rejects a non-bundle-
    // relative or empty ref, a negative or non-finite offset and a non-finite or non-positive ratio.
    bool setClipStretchOrigin(ClipId id, const std::optional<Clip::StretchOrigin>& origin);
    // The tempo the clip's asset was made at (0 = plays at its own speed); rejects what Clip::isValidSourceBpm does.
    bool setClipSourceBpm(ClipId id, double sourceBpm);
    bool setClipPitchSemitones(ClipId id, double semitones); // audio only, kept to the cent (ClipPitch.h)
    bool setClipHumTake(ClipId id, std::shared_ptr<const melody::HumTake> take); // nullptr forgets; checks it
    // Playback gain in dB. Rejects a non-finite value; otherwise unbounded (see Clip::gainDb).
    bool setClipGainDb(ClipId id, double gainDb);
    // Fade lengths in beats from the clip's start / end. Both must be finite and >= 0; they are
    // NOT clamped against the clip's length, so a later resize cannot silently rewrite them.
    bool setClipFades(ClipId id, double fadeInBeats, double fadeOutBeats);

    /** True if `ref` is a legal bundle-relative asset reference: empty (no asset), or a relative
     *  path with no `..` segment, no leading separator and no drive letter. The single predicate
     *  setClipAsset and fromVar both gate on — see Clip::assetRef for why it is a security rule
     *  rather than a formatting one. */
    static bool isValidAssetRef(const juce::String& ref);

    // -- Notes ----------------------------------------------------------------
    // Assigns and returns a stable NoteId; an invalid id means the note was rejected — a
    // non-finite or negative startBeat, a non-positive length, pitch outside 0..127, velocity
    // outside 1..127, channel outside 1..16, or a clip already at kMaxNotesPerClip.
    NoteId addNote(ClipId clipId, const MidiNote& note);
    bool clearNotes(ClipId clipId);

    // Note editing API. Each validates first and only then mutates: a rejection or a
    // no-op (the value asked for is what's already there) returns without bumping the revision
    // or notifying listeners.
    bool removeNote(NoteId id);
    // newStartBeat is CLIP-RELATIVE. Rejects a non-finite/negative start or a pitch outside
    // 0..127. Keeps the clip's note list sorted by re-positioning the moved note in place, not
    // by re-sorting the whole vector.
    bool moveNote(NoteId id, double newStartBeat, int newPitch);
    bool resizeNote(NoteId id, double newLengthBeats); // rejects non-positive/non-finite
    bool setNoteVelocity(NoteId id, int velocity);     // rejects outside 1..127
    // Per-hit drum settings (see MidiNote); each rejects an out-of-range value, a no-op returns true.
    bool setNoteChance(NoteId id, int chance);
    bool setNoteRepeat(NoteId id, int repeat, bool flam);
    bool setNoteNudge(NoteId id, double nudge);
    bool setNoteCondition(NoteId id, int hit, int of);
    // Mutes / un-mutes a single note inside its clip: the note is skipped when the clip is
    // flattened into TimelineSnapshot, and is otherwise untouched (see MidiNote::muted). Setting
    // the flag it already has is a no-op — no revision bump, no notification. Note that a muted
    // CLIP already contributes nothing, so a note's own flag only decides anything inside an
    // unmuted clip.
    bool setNoteMuted(NoteId id, bool muted);

    // Snaps every note in the clip toward the nearest multiple of gridBeats (rejected if <= 0 or
    // non-finite): newStart = start + strength * (nearestGridMultiple(start) - start), with
    // strength clamped to [0, 1] (0 = no movement, 1 = hard snap). Lengths are untouched; a
    // result is clamped at 0. The whole clip re-sorts once at the end and the edit is one
    // mutation, however many notes move. A call that moves nothing is a no-op.
    bool quantiseNotes(ClipId clipId, double gridBeats, double strength);

    // Rounds every note's lengthBeats in the clip to the nearest positive multiple of gridBeats
    // (rejected if <= 0 or non-finite), floored at one grid unit so a note can never become
    // zero-length. Start beats are untouched. One mutation, however many notes change; a call that
    // changes nothing is a no-op (no revision bump, no notification).
    bool quantiseNoteLengths(ClipId clipId, double gridBeats);

    const MidiNote* getNote(NoteId id) const;
    const Clip* getClipForNote(NoteId id) const;

    // -- Automation lanes ------------------------------------------------------
    // One lane per bound parameter, doc-wide: if a lane for (nodeUuid, paramId) already exists
    // ANYWHERE in the doc, its id is returned and nothing is mutated (no revision bump, no
    // notification) — even if the existing lane sits on a different track.
    // `paramIndexHint` is a hosted-plugin fallback capture (-1 = none; see
    // AutomationLane::paramIndexHint). Every non-plugin caller omits it.
    LaneId addLane(TrackId trackId, const juce::String& nodeUuid, const juce::String& paramId,
                   const AutomationLane::RangeSnapshot& range, int paramIndexHint = -1);
    bool removeLane(LaneId id);
    bool moveLaneToTrack(LaneId laneId, TrackId destTrack);
    bool moveLane(LaneId laneId, int newIndex);
    // Sorted insert. A point at the exact same beat REPLACES the existing one. `value` is
    // denormalised and clamped into the lane's range snapshot; `tension` is clamped to +-kMaxLaneTension (7);
    // `curve` must be a BreakpointCurve value.
    bool addBreakpoint(LaneId laneId, double beat, double value, float tension = 0.0f,
                       int curve = static_cast<int>(BreakpointCurve::Linear));
    bool removeBreakpoint(LaneId laneId, double beat);

    // The automation lane editor's ONE batched commit primitive. A single user gesture
    // (a pencil stroke, a straight line, a dragged handle, an eraser sweep) can touch several
    // points at once, and each such gesture must cost exactly one revision bump / one
    // Listener::timelineChanged call — never one per point moved, or every downstream republish
    // (audio-thread snapshot, undo capture) fires once per point instead of once per gesture.
    //
    // Removes every existing point whose beat is in `removeBeats` (a beat with no matching point
    // is silently skipped, same as removeBreakpoint), then inserts every point in `addPoints`,
    // each validated and clamped exactly like addBreakpoint (finite beat >= 0, finite value/
    // tension, a legal curve; value clamped into the lane's range, tension into +-kMaxLaneTension; a point
    // whose beat collides with an earlier one already inserted from `addPoints` replaces it, the
    // same "last one wins" rule a single addBreakpoint call has for a repeated beat). Order and
    // duplicates within `removeBeats` don't matter.
    //
    // Rejected outright — no mutation — if the lane doesn't resolve, if ANY point in `addPoints`
    // is invalid, or if the resulting point count would exceed kMaxBreakpointsPerLane. Both lists
    // empty is a no-op (no revision bump, no notification), like every other mutator here.
    bool editBreakpoints(LaneId laneId, const std::vector<double>& removeBeats,
                         const std::vector<AutomationLane::Breakpoint>& addPoints);

    // Sets the lane's record mode. `mode` must be a LaneRecordMode value (0..4) — anything
    // else is rejected outright rather than clamped, so an out-of-range int can never reach the
    // snapshot the audio thread switches on. Setting the mode the lane already has is a no-op (no
    // revision bump, no notification), like every other setter here.
    //
    // NOT a user edit in the undo sense: a mode flip records no musical intent and is deliberately
    // never wrapped in AppUndoManager::recordTimelineChange — synth::AutomationRecorder's
    // Write-drops-to-Touch-on-stop rule calls this directly, and undoing the data a take wrote must
    // not silently re-arm the lane.
    bool setLaneRecordMode(LaneId id, int mode);

    // Replaces the lane's modulatorOrder; false when unchanged (see the .cpp).
    bool setModulatorOrder(LaneId id, std::vector<juce::String> order);

    // Sets the lane's height scale (clamped); a user edit (see the .cpp).
    bool setLaneHeightScale(LaneId id, double scale);
    // Sets one modulator row's height scale (clamped), by modulatorOrder key; a user edit (see the .cpp).
    bool setModulatorHeightScale(LaneId id, const juce::String& key, double scale);
    // Replaces every modulator row's own height scale; false when unchanged (see the .cpp).
    bool setModulatorHeightScales(LaneId id, std::map<juce::String, double> scales);
    // Moves each row height stored under an old key of `newKeys` to its new key; false when nothing moved.
    bool rekeyModulatorHeights(LaneId id, const std::map<juce::String, juce::String>& newKeys);

    // The value an automation lane holds while it has no breakpoints; a user edit (see the .cpp).
    bool setLaneConstantValue(LaneId id, double value);

    const AutomationLane* getLane(LaneId id) const;
    const Track* getTrackForLane(LaneId id) const;
    // The lane bound to (nodeUuid, paramId), or nullptr — the doc-wide identity lookup addLane
    // dedupes against.
    const AutomationLane* getLaneForParam(const juce::String& nodeUuid, const juce::String& paramId) const;
    // The paramIds of every lane bound to `nodeUuid` (the knob markers' source). Empty for an empty uuid.
    std::set<juce::String> automatedParamIds(const juce::String& nodeUuid) const;

    // -- Bindings / reconciliation -----------------------------------------------
    // Recomputes EVERY track's and lane's `orphaned` flag: orphaned = binding is non-empty AND
    // uuidResolves(binding) returns false. This doc never sees an AudioProcessorGraph itself —
    // synth::TimelineReconciler is the bridge that builds `uuidResolves` from a real graph's live
    // node uuids and is the intended caller for anything graph-aware; this overload exists so the
    // doc (and its tests) stay graph-agnostic and headless.
    //
    // Routed through the single applyMutation choke point ONLY if at least one flag actually
    // changes: one revision bump and one Listener::timelineChanged call cover however many
    // bindings flipped in this pass. A reconcile that changes nothing (including one run against
    // an empty doc) is a genuine no-op — returns false, no bump, no notification.
    //
    // NOT a user edit: reconciliation derives runtime state from the current graph, it doesn't
    // record an intent a user should be able to undo. Callers must never wrap this in
    // AppUndoManager::recordTimelineChange/recordCombinedChange — see docs/architecture/module-base.md#timeline-undo.
    //
    // `laneResolves` is an OPTIONAL richer predicate for lane orphaning specifically: a lane
    // whose node resolves may still need to orphan when that node is a HostedPluginModule and its
    // parameter set no longer safely matches (see Source/Timeline/AutomationBinding.h). Left unset
    // (the graph-agnostic overload every headless TimelineDoc test uses), a lane's orphan status
    // falls back to `uuidResolves(nodeUuid)` alone. Track
    // bindings are never affected: a track binds to a node, not a parameter, so `uuidResolves` alone
    // decides `Track::orphaned` either way.
    bool reconcileBindings(const std::function<bool(const juce::String& uuid)>& uuidResolves,
                           const std::function<bool(const juce::String& uuid, const juce::String& paramId,
                                                    int paramIndexHint)>& laneResolves = {});

    // The one-click "re-bind" gesture's model half: retargets an orphaned (or any) lane's
    // nodeUuid. Rejected — no mutation — if newNodeUuid is empty, if `id` doesn't resolve to a
    // lane, or if ANOTHER lane anywhere in the doc already owns (newNodeUuid, this lane's
    // paramId): the same doc-wide one-lane-per-parameter invariant addLane enforces.
    //
    // On success, clears `orphaned` to false OPTIMISTICALLY — this does not itself confirm
    // newNodeUuid resolves to a live node; the next reconcileBindings re-derives the true state
    // from the graph. A normal mutation: bumps the revision and notifies listeners exactly like
    // any other mutator (unlike reconcileBindings, this IS a user gesture and callers should wrap
    // it in recordTimelineChange).
    bool rebindLane(LaneId id, const juce::String& newNodeUuid);

    // See TimelineDocAutomation.cpp.
    bool retargetLane(LaneId id, const juce::String& nodeUuid, const juce::String& paramId,
                      const AutomationLane::RangeSnapshot& range, int paramIndexHint = -1);

    LaneId duplicateLane(LaneId source, const juce::String& nodeUuid, const juce::String& paramId,
                         const AutomationLane::RangeSnapshot& range, int paramIndexHint = -1);

    // Rebinds whichever of (nodeUuid, paramA)/(nodeUuid, paramB) has a lane to the other paramId, in place.
    bool swapLaneParams(const juce::String& nodeUuid, const juce::String& paramA, const juce::String& paramB);

    // -- Markers ---------------------------------------------------------------
    // Adds a marker at `beat`. Inserted in sorted position; returns an invalid MarkerId on
    // rejection — a non-finite or negative `beat`, a `text` longer than kMaxMarkerTextLength, or a
    // doc already at kMaxMarkers. `text` may be EMPTY (an unlabelled flag is legal) and is stored
    // verbatim: unlike setClipName there is no trim-and-reject, because a marker is identified by
    // its position, not by its name, so a blank one is still a usable cue point.
    MarkerId addMarker(double beat, const juce::String& text, juce::uint32 colourArgb);
    // Removes the marker. The id is retired, never reissued.
    bool removeMarker(MarkerId id);
    // Rejects a `text` over kMaxMarkerTextLength; setting the text it already has is a no-op.
    bool setMarkerText(MarkerId id, const juce::String& text);
    bool setMarkerColour(MarkerId id, juce::uint32 colourArgb);
    // Re-seats the marker at its new sorted position. Rejects a non-finite or negative beat;
    // moving it to where it already is is a no-op.
    bool moveMarker(MarkerId id, double newBeat);

    // nullptr once the marker is gone. Invalidated by the next mutation, like getTrack's pointer.
    const Marker* getMarker(MarkerId id) const;
    const std::vector<Marker>& getMarkers() const noexcept { return markers; }

    // -- Sections -------------------------------------------------------------
    // Every op validates first and changes nothing when it rejects. `secondsPerBeat` must be finite and > 0.
    // Splits clips at both edges on every non-Automation track, then adds the section and its first placement.
    SectionId makeSection(double startBeat, double endBeat, const juce::String& name, juce::uint32 colourArgb,
                          double secondsPerBeat);
    // Plays the section once more at atBeat, playing variation `letter` (rejected when the section has none). MakeRoom
    // pushes later what is at and after atBeat only when a section or a clip overlaps the new one's span; a free span
    // moves nothing (same for placeSectionsTogether; a move always opens its span again).
    PlacementId placeSection(SectionId id, double atBeat, SectionDropMode mode, double secondsPerBeat, int letter = 0);
    // Moves a placement, music and all; the placement keeps its id. `newStartBeat` is its start after the move (with
    // MakeRoom, counted with its old bars already closed up).
    bool movePlacement(PlacementId id, double newStartBeat, SectionDropMode mode, double secondsPerBeat);
    // Moves the placements as one group, its first start at `landingBeat` (its start after the move, as for
    // movePlacement); each keeps its distance from the group's first start, so gaps between them stay. With MakeRoom
    // the sections between them go along at their places. False, with nothing changed, when an id is unknown.
    bool movePlacementsTogether(const std::vector<PlacementId>& ids, double landingBeat, SectionDropMode mode,
                                double secondsPerBeat);
    // placeSection (variation A) for each placement's section, keeping their distances from the first one's start,
    // the first copy at atBeat; returns the new
    // placements in that order, or none when an id is unknown or the placement cap would be passed.
    std::vector<PlacementId> placeSectionsTogether(const std::vector<PlacementId>& ids, double atBeat,
                                                   SectionDropMode mode, double secondsPerBeat);
    // Removes the placement only; the section goes with its last placement.
    bool removePlacementKeepMusic(PlacementId id);
    // Removes the placement and its bars, closing the gap on every track only for the run of placements touching it
    // (each starting where the one before ends); what starts after a gap stays where it is, and with nothing touching,
    // the bars are left empty.
    bool deletePlacementAndBars(PlacementId id, double secondsPerBeat);
    // Moves the placement to a new section of the same length. Rejected for a section's only placement.
    SectionId makePlacementUnique(PlacementId id, const juce::String& newName, juce::uint32 newColourArgb);
    bool renameSection(SectionId id, const juce::String& name);
    bool setSectionColour(SectionId id, juce::uint32 colourArgb);
    // Variations. A new one is a full copy of the placement's music that the placement then plays; returns its
    // letter, or -1 on rejection (unknown placement, 26 variations).
    int addVariation(PlacementId placement);
    // Like addVariation, but the new variation owns only the placement's current own tracks plus the clip's track.
    // -1 when the clip is in no placement.
    int addVariationForTrack(ClipId clip);
    // Rewrites only this placement's music to variation `letter`; false for the letter it already plays.
    bool setPlacementVariation(PlacementId placement, int letter);
    // setPlacementVariation on every placement of the section, as one mutation.
    bool playVariationEverywhere(SectionId section, int letter);
    // Placements playing it switch to A first. Rejected for A.
    bool removeVariation(SectionId section, int letter);
    const SectionVariation* getVariation(SectionId section, int letter) const;
    // Calls `visit` for every clip held by a variation that no placement plays (its audio files must be kept).
    void forEachStoredVariationClip(const std::function<void(const Clip&)>& visit) const;
    // Rewrites the audio refs of those clips (and their stretch origins) through `rewrite`; false when none matched.
    bool remapStoredAssetRefs(const std::map<juce::String, juce::String>& rewrite);
    // Calls `visit` for every audio file ref the document holds, wherever it sits; a ref may come more than once.
    void forEachAssetRef(const std::function<void(const juce::String&)>& visit) const;
    // Rewrites every one of those refs through `rewrite`, frozen tracks included; false when none matched.
    bool remapAssetRefs(const std::map<juce::String, juce::String>& rewrite);
    // Turns each marker into a section up to the next marker (the last up to endBeat); returns placements made.
    int makeSectionsFromMarkers(double endBeat, const std::function<juce::uint32(int index)>& colourFor,
                                double secondsPerBeat);
    // Whole-song time edits on every track, lane, marker and placement.
    bool insertTime(double atBeat, double lengthBeats, double secondsPerBeat);
    bool deleteTime(double startBeat, double endBeat, double secondsPerBeat);

    const std::vector<Section>& getSections() const noexcept { return sections; }
    const std::vector<SectionPlacement>& getPlacements() const noexcept { return placements; }
    const Section* getSection(SectionId id) const;
    const SectionPlacement* getPlacement(PlacementId id) const;
    const SectionPlacement* placementAt(double beat) const;
    // A gesture-authored clip's end: `end` cut back to the end of the placement holding `start`, so a new clip
    // never crosses into the next section. No placement at `start` (or no sections) leaves `end` as given.
    double capToPlacementEnd(double start, double end) const;
    // Trims an existing clip's end to the end of the placement its start lies in; true when it was shortened.
    bool capClipToPlacement(ClipId id);
    // Option-drag / Option-paste: makes every section that a span [start, end) in `spans` runs past the end of longer,
    // by the most any of its spans overshoots, to a length of whole bars (`beatsPerBar` <= 0: the exact overshoot).
    // Each of the section's placements opens that time at its end (the music and placements after it move later; the
    // new bars are empty), so repeats stay the same length. One edit; empty when no span overshoots a placement.
    // Callers add the clips AFTER it and place them with beatAfterGrowth, since a span's start moves with what grew
    // before it.
    std::vector<SectionGrowth> growSectionsToFit(const std::vector<std::pair<double, double>>& spans,
                                                 double beatsPerBar, double secondsPerBeat);
    // Where a beat that was `beat` before growSectionsToFit sits after it.
    static double beatAfterGrowth(const std::vector<SectionGrowth>& growth, double beat);
    std::vector<PlacementId> placementsOf(SectionId id) const;
    // 1-based position of the placement among its section's placements; 0 when unknown.
    int placementOrdinal(PlacementId id) const;
    const SectionPlacement* placementForClip(ClipId id) const;
    // Runtime only: counts syncs that rewrote a placement, and names the placements the last mutation rewrote.
    std::int64_t getSectionStampRevision() const noexcept { return sectionStampCount; }
    const std::vector<PlacementId>& getLastStampedPlacements() const noexcept { return lastStampedPlacements; }
    // Runtime only: bumped once by the last step of a section move, place or delete-with-bars that changed the doc.
    std::int64_t getSectionEditRevision() const noexcept { return sectionEditCount; }
    // True between the steps of such an op: a notification then shows a state halfway through it.
    bool isSectionEditUnfinished() const noexcept { return sectionEditOpen; }

    // While one is alive, edits do not copy between placements; the last one to end runs a single sync, and only
    // when it would change something.
    class SectionEditScope {
    public:
        explicit SectionEditScope(TimelineDoc& d);
        ~SectionEditScope();
        SectionEditScope(const SectionEditScope&) = delete;
        SectionEditScope& operator=(const SectionEditScope&) = delete;

    private:
        TimelineDoc& doc;
    };

    // -- Document-level --------------------------------------------------------
    // Drops every track AND every marker. Id counters are NOT reset — ids stay unique for the
    // doc's lifetime. No-op (and no notification) on an already-empty doc.
    void clear();

    // TRACKS only, deliberately: this is what ArrangementContext asks to decide whether there is
    // an arrangement to describe, and a document holding nothing but cue points has no
    // arrangement. Markers are chrome on the timebase, not content.
    bool isEmpty() const noexcept { return tracks.empty(); }

    // Bumped once per effective mutation. Starts at 0 on a fresh doc; consumers cache it to
    // tell "nothing happened" from "something did" without diffing the model.
    std::int64_t getRevision() const noexcept { return revision; }
    // Bumped by every fromVar that lands (a project load, an undo or redo restore): the whole doc was replaced.
    std::int64_t getReplaceCount() const noexcept { return replaceCount; }

    // -- Serialisation ---------------------------------------------------------
    // The dialect PatchDocument embeds under the reserved top-level "timeline" key.
    // Field names are lowerCamelCase; the next-id counters ride along so ids stay stable
    // across save/load. Track::orphaned / AutomationLane::orphaned are NOT written — they are
    // runtime-derived, not part of the document's persistent identity.
    //
    // "markers" (and its "nextMarkerId" counter) is an ADDITIVE top-level array: a file written
    // before markers existed simply has no key and loads with none, and kFormatVersion stays 1.
    // synth::validateTimeline allow-lists both keys with its own strict per-marker rules — a new
    // top-level key that gate does not know about is REFUSED, so the two must be extended together.
    juce::var toVar() const;

    // All-or-nothing: on ANY malformed field (wrong type, out-of-range value, duplicate id,
    // unknown track kind, a cap exceeded, a wrong "version") this returns false and leaves the
    // doc completely untouched — same content, same revision, no notification. On success it
    // replaces the whole doc, bumps the revision once and fires one notification.
    //
    // Ordering is repaired rather than trusted: a hand-edited file with mis-ordered clips,
    // notes or breakpoints loads fine and comes back sorted, because no reader downstream
    // should have to defend against a broken sort invariant.
    //
    // Every loaded Track/AutomationLane starts with orphaned == false, whatever a hand-edited
    // file might claim (the field isn't read at all) — there is no graph at load time to check
    // bindings against, so the caller must run reconcileBindings (via TimelineReconciler)
    // afterwards to get correct flags.
    bool fromVar(const juce::var& state);

private:
    // The one place the doc is allowed to change. Callers validate first and only enter here
    // when the edit is guaranteed to be effective, which is what keeps "one notification per
    // real change" true without any diffing.
    template <typename Fn>
    auto applyMutation(Fn&& mutate) -> std::invoke_result_t<Fn> {
        if constexpr (std::is_void_v<std::invoke_result_t<Fn>>) {
            mutate();
            finishMutation();
        } else {
            auto result = mutate();
            finishMutation();
            return result;
        }
    }

    void finishMutation();
    int batchDepth_ = 0;
    bool changedInBatch_ = false;
    // `list` with its Automation tracks moved last, each group keeping its order.
    static std::vector<Track> automationTracksLast(std::vector<Track> list);
    // splitClip's body; `secondsPerBeat` 0 keeps sourceStartSeconds unchanged.
    std::pair<ClipId, ClipId> splitClipImpl(ClipId id, double atBeat, double secondsPerBeat);
    ClipId duplicateClipImpl(ClipId id, bool linked);
    void syncLinkedClips(const Clip& source);
    void dissolveLoneLinkGroups();
    void syncSections();
    void writeSections(juce::DynamicObject& root) const;
    static bool readSections(const juce::DynamicObject& root, const std::vector<Track>& parsedTracks,
                             std::vector<Section>& sectionsOut, std::vector<SectionPlacement>& placementsOut,
                             std::int64_t& nextIdOut);
    bool sectionsNeedSync() const;
    PlacementContent contentOf(double startBeat, double lengthBeats) const;
    double sectionLength(SectionId id) const;
    // Clip and note ids in the doc; a stamp given one keeps a source clip's ids that are free and claims them.
    struct UsedIds {
        std::set<std::int64_t> clips, notes;
    };
    void stampContent(const PlacementContent& source, double targetStart, double length, bool keepFreeIds = false);
    void stampTrack(Track& track, const PlacementContent& source, double targetStart, double length,
                    UsedIds* keepFree = nullptr);
    bool deleteTimeSteps(double startBeat, double endBeat, double secondsPerBeat, bool finishesSectionEdit);
    bool insertTimeSteps(double atBeat, double lengthBeats, double secondsPerBeat, bool finishesSectionEdit);
    void beginSectionEdit() noexcept { sectionEditOpen = true; }
    void finishSectionEdit() noexcept;
    // Section variations (TimelineDocSectionVariations.cpp).
    void refreshStoredVariations(Section& section);
    bool refuseTimeEdit(); // true, keeping the reason for takeRefusal(), while a track is frozen
    PlacementContent variationContent(const Section& section, int letter) const;
    bool switchPlacementVariation(PlacementId placement, int letter);
    int newVariation(const SectionPlacement& placement, const std::set<std::int64_t>& ownTracks);
    void forgetTrackInVariations(TrackId track);
    void forgetLaneInVariations(LaneId lane);
    void eraseLanePoints(double startBeat, double endBeat);
    std::vector<TrackId> trackIds(bool includeAutomation) const;
    bool applyTrackRows(const std::vector<TrackRow>& rows); // a plan (TrackFolderNesting.h) as one edit
    void arrangeTracks(const std::vector<TrackRow>& rows);
    void adoptLoadedTracks(std::vector<Track> loaded); // a load: Automation last, folder references repaired
    void settleFolderMembership();
    void handMembersToParent(TrackId folder);
    void removePlacementsOverlapping(double startBeat, double endBeat, PlacementId except);
    bool placementOverlaps(double startBeat, double endBeat) const;
    void openRoomAt(double atBeat, double length, double secondsPerBeat);
    bool moveSpanTogether(const std::vector<SectionPlacement>& members, double landingBeat, double secondsPerBeat);
    void insertPlacementSorted(const SectionPlacement& placement);

    Track* findTrack(TrackId id);
    const Track* findTrack(TrackId id) const;
    Clip* findClip(ClipId id, Track** ownerOut = nullptr);
    MidiNote* findNote(NoteId id, Clip** ownerOut = nullptr);
    AutomationLane* findLane(LaneId id, Track** ownerOut = nullptr);
    AutomationLane* findLaneForParam(const juce::String& nodeUuid, const juce::String& paramId);
    Marker* findMarker(MarkerId id);

    std::vector<Track> tracks;
    std::vector<Marker> markers;
    std::vector<Section> sections;                                // creation order
    std::vector<SectionPlacement> placements;                     // sorted by (startBeat, id)
    std::map<std::int64_t, PlacementContent> sectionContentCache; // runtime only, by placement id
    int sectionSyncSuspended = 0;
    std::int64_t sectionStampCount = 0;
    std::vector<PlacementId> lastStampedPlacements;
    juce::String pendingRefusal; // runtime only
    std::int64_t sectionEditCount = 0;
    bool sectionEditOpen = false;
    std::set<std::int64_t> storedStale; // runtime only: sections whose variations' stored music needs a refresh

    std::int64_t nextTrackId = 1;
    std::int64_t nextClipId = 1;
    std::int64_t nextLaneId = 1;
    std::int64_t nextNoteId = 1;
    std::int64_t nextMarkerId = 1;
    std::int64_t nextSectionId = 1; // one counter for section and placement ids
    std::int64_t revision = 0;
    std::int64_t replaceCount = 0;

    juce::ListenerList<Listener> listeners;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimelineDoc)
};

} // namespace synth
