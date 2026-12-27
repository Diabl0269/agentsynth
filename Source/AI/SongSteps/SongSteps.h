#pragma once

#include <cstdint>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

// The client side of the server's song steps (POST /v1/song/plan and /v1/song/build, documented in the platform's
// the platform's song steps doc and in docs/ai/song-steps.md here). Pure data and parsing, no UI and no network: the
// plan the server prices, the NDJSON lines a build streams, and the model of a running build that the build card reads.
namespace synth::planplace {

/** What a change does to the project: the three groups of an edit plan card. */
enum class Effect { added, removed, changed };

} // namespace synth::planplace

namespace synth::songsteps {

/** The kinds of step a build or an edit plan row can show. `mix` is reserved for a later optional step. */
enum class StepKind { plan, track, pattern, sections, automation, module, connect, settings, modulation, fix, mix };

juce::String stepKindToString(StepKind kind);
/** An unknown or empty name reads as `plan`, so a newer server's new kind still gets an icon. */
StepKind stepKindFromString(const juce::String& name);

enum class StepStatus { waiting, running, fixing, done, skipped };
juce::String stepStatusToString(StepStatus status);
StepStatus stepStatusFromString(const juce::String& name, bool& known);

struct StepInfo {
    juce::String id;
    StepKind kind = StepKind::plan;
    juce::String label;
};

struct PlanSection {
    juce::String name;
    int bars = 0;
    int energy = 1; // 1 (quiet) to 5 (full)
    juce::String chords;
    juce::String description;
    juce::String key; // the key this section is in when it changes key (the plan schema has a per-section key)
};

/** A point where the song's key changes: the 1-based bar the section starts at, its name, and the new key. */
struct PlanKeyChange {
    int bar = 1;
    juce::String section;
    juce::String key;
};

struct PlanTrack {
    juce::String name;
    juce::String role;
    juce::String instrument;
    juce::String sound;
    juce::String coreSound; // one of the sound ids in CoreSounds.h, or empty
    juce::StringArray sections;
};

/** The server's SongPlanV1, read for display. `raw` is the object exactly as received: it is what goes back to
 *  /v1/song/build and as `previousPlan` to /v1/song/plan, never rebuilt from the fields below. */
struct SongPlan {
    juce::String title;
    juce::String key;
    int bpm = 0;
    std::vector<PlanSection> sections;
    std::vector<PlanTrack> tracks;
    int laneCount = 0;
    juce::String special;
    // The genre the server names for the song ("Drum and bass"); empty when the plan carries none.
    juce::String genre;
    // The lead track the server built around the melody the request carried, and that melody's name and length; empty
    // and 0 when the plan is not built around one (an older server, or none was sent).
    juce::String melodyTrack, melodyName;
    int melodyBars = 0;
    juce::var raw;

    int totalBars() const;
    /** Each section that names a key other than the one before it (the song key leads), with the bar it starts at. */
    std::vector<PlanKeyChange> keyChanges() const;
    /** The core pack sounds the tracks ask for, in track order (may repeat). */
    std::vector<juce::String> coreSounds() const;
    /** 4/4 bars at `bpm`; 0 without a tempo. */
    double seconds() const;
    /** "3:20". */
    juce::String durationText() const;
};

/** A reply of /v1/song/plan. */
struct PlanReply {
    SongPlan plan;
    int units = 1; // what Build costs, in monthly uses
    double estimatedUsd = 0.0;
    std::vector<StepInfo> steps;
    juce::String token;
};

/** Reads the `data` of a plan reply (the JSON text the provider delivers). False, with `error` set, when it is not a
 *  usable plan (no sections or tracks, no token). */
bool parsePlanReply(const juce::String& dataJson, PlanReply& out, juce::String& error);
bool parseSongPlan(const juce::var& planVar, SongPlan& out);

/** "3:20 · 174 BPM · A minor · 7 sections": the line under the song's name on both song cards (tempo and key lead it),
 *  shared with the history and a screen reader. */
juce::String planMetaText(const SongPlan& plan);

/** "Key A minor, changes to C major at bar 17 (Chorus)": the plan card's key line. Empty unless the key changes during
 *  the song (a single key is already in the meta line), so nothing shows for the usual plan. */
juce::String planKeyChangesText(const SongPlan& plan);

/** One note of a clip, as the plan request reads it: beats from the clip's start. */
struct MelodyNoteIn {
    double start = 0.0;
    double length = 0.0;
    int pitch = 60;
    int velocity = 100;
    bool muted = false;
};

/** The melody a song request carries: the clip's first 8 bars as text the server reads. */
struct GivenMelody {
    juce::String name;
    int bars = 0;
    juce::String notes; // "start:length:pitch:velocity ..." in beats from the clip start, sorted by start then pitch
    double bpm = 120.0;
    int noteCount = 0;
    std::int64_t clipId = 0; // the timeline clip the notes came from (0 when unknown); never sent to the server

    /** The request body's `melody` object. */
    juce::var toVar() const;
};

inline constexpr int kMaxMelodyBars = 8;
inline constexpr int kMaxMelodyNotes = 2000;
inline constexpr int kMaxMelodyNameLength = 60;

/** The clip's notes cut to its first 8 bars; nullopt when no unmuted note is left. */
std::optional<GivenMelody> givenMelodyFromNotes(const juce::String& clipName, const std::vector<MelodyNoteIn>& notes,
                                                double clipLengthBeats, double bpm);

/** The plan card's melody line: which lead plays the melody, or that the server ignored the one sent
 *  (`sentMelodyName` not empty). Empty when no melody was involved. */
juce::String planMelodyText(const SongPlan& plan, const juce::String& sentMelodyName);

// -- the build stream ----------------------------------------------------------------------------------------------

enum class EventType { steps, step, ping, superseded, done, error };

struct StreamEvent {
    EventType type = EventType::ping;
    juce::var raw;               // the line as received, parsed (the chat export keeps it)
    std::vector<StepInfo> steps; // steps
    juce::String buildId;        // steps: names the build to change; empty = it cannot be changed
    juce::String stepId;         // step
    StepStatus status = StepStatus::running;
    int ms = -1;              // step: how long it took, when finished
    bool reused = false;      // step: taken from the song this build changes
    std::optional<int> spent; // steps, running step: the uses a Cancel costs from here on; unset = the whole price
    juce::String stepSummary; // step: the tooltip text
    juce::var envelope;       // done: the ProjectEditEnvelope
    juce::StringArray notes;  // done: what an optional step skipped
    int tracks = 0, sections = 0, bars = 0;
    double seconds = 0.0;  // done: the song summary
    juce::String message;  // error
    bool refunded = false; // error
};

/** One NDJSON line, or nullopt for a blank line, bad JSON or a line that is not a known event (skipped, never fatal).
 */
std::optional<StreamEvent> parseStreamLine(const juce::String& line);

// -- a running build -------------------------------------------------------------------------------------------------

struct StepState {
    StepInfo info;
    StepStatus status = StepStatus::waiting;
    int ms = -1;
    juce::String summary;
};

/** What the build card shows, driven by the stream's events. Pure: the card only reads it. */
class BuildModel {
public:
    /** Applies one event. Returns true when anything the card shows changed. */
    bool apply(const StreamEvent& event);
    /** From now on a finished step may run again (the server goes back to a song whose change failed). */
    void allowStepsToRunAgain() { mayRunAgain = true; }

    const std::vector<StepState>& steps() const { return stepStates; }
    /** The last `spent` the server sent. */
    std::optional<int> spent() const { return usesSpent; }
    int total() const { return (int)stepStates.size(); }
    /** Steps that are over, finished or skipped. */
    int finishedCount() const;
    /** The step to show as "now": the first fixing one, else the first running one; -1 when none is. */
    int currentIndex() const;
    /** "step N of M": N is the finished count plus one, never past M. */
    int currentNumber() const;
    /** 0 to 1, finished steps over all steps (0 until the list is known). */
    float progress() const;
    bool isFixing() const {
        return currentIndex() >= 0 && stepStates[(size_t)currentIndex()].status == StepStatus::fixing;
    }
    bool hasSkipped() const;

    bool isDone() const { return finished && !failed; }
    bool isFailed() const { return failed; }
    bool isFinished() const { return finished; }
    juce::String failureMessage() const { return failure; }
    bool wasRefunded() const { return refunded; }
    const StreamEvent& doneEvent() const { return finalEvent; }

    /** Marks the build over without a terminal event (cancelled by the user, or the connection dropped). */
    void markFailed(const juce::String& message, bool refundedUses);
    void markDone(const StreamEvent& doneEventIn);

    /** One-line result: "12 steps, 7 sections, 3:20" (skipped steps are named). */
    juce::String resultLine() const;

private:
    std::optional<int> usesSpent;
    std::vector<StepState> stepStates;
    bool mayRunAgain = false;
    bool finished = false;
    bool failed = false;
    bool refunded = false;
    juce::String failure;
    StreamEvent finalEvent;
};

} // namespace synth::songsteps
