#pragma once

// Private to the AIIntegrationService units: the edit plan ("project edit") reader and runner that
// AIIntegrationServiceProjectEdit.cpp drives for both preview and apply. Never included outside
// this directory. The mechanism is documented in docs/ai/timeline-ops.md#one-edit-plan.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/ModuleRequest.h"
#include "AI/PlanRevert/PlanPlacement.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineOps.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <optional>
#include <set>
#include <vector>

namespace synth {
struct PlanChangeRow; // AIIntegrationService.h, like ConnectionRouter
using ConnectionRouter = std::function<bool(const std::function<bool()>& mutation)>;
} // namespace synth

namespace synth::projectedit {

/** One id an addInstrumentTrack op reserves: its instrument, its envelope, its default Filter or one insert. */
struct Reservation {
    static constexpr int kInstrument = -1;
    static constexpr int kEnvelope = -2;
    static constexpr int kDefaultFilter = -3; // the bypassed Filter the build adds; binds nothing if it adds none
    juce::uint32 id = 0;
    int buildIndex = 0;            // which addInstrumentTrack op of the plan, counting only those
    int insertIndex = kInstrument; // kInstrument, kEnvelope, or the insert's index in op order
};

/** The most bad details (skipped ops, ignored ids) a plan may carry and still be applied; one more refuses it. */
inline constexpr int kMaxBadDetails = 3;

/** One small mistake an edit plan was repaired around instead of being refused for. */
struct PlanNote {
    enum class Kind {
        Skipped, // an op was dropped
        Ignored, // an id that clashed was left out
        Clamped, // a value was moved into its range
        Repaired // a part was dropped because the app built a different instrument than the plan named
    };
    Kind kind = Kind::Skipped;
    juce::String error; // the rejection a model would have been given, for when the plan is refused after all
    juce::String text;  // plain words for the chat card
    // The row the card puts the note under: the lane op it is about, or the module the app switched on.
    int op = -1;              // index in the response's "timelineOps"
    juce::String module = {}; // node uuid
    bool turnedOn = false;    // the app un-bypassed `module`, which is itself a change to list
};

inline constexpr const char* kChangedWasOff = "the Filter it changes was off, so it was turned on";
inline constexpr const char* kSweptWasOff = "the Filter it automates was off, so it was turned on";

/** Adds one applied phase's sentence and effects, each effect's `op` mapped back to the response's own list. */
void collectPhase(const TimelineOpsResult& applied, const std::vector<int>& originalIndex, juce::StringArray& preview,
                  std::vector<TimelineEffect>& effects);

/** True when `notes` hold more bad details than a plan may carry (clamps and repairs are not bad details). */
bool exceedsBadDetailLimit(const std::vector<PlanNote>& notes);

/** The first rejection among `notes` that counts as a bad detail, worded for the model. */
juce::String firstBadDetailError(const std::vector<PlanNote>& notes);

/** A plan id: a whole number in uint32 range, the type a patch node id has. False for anything else. */
bool readPlanId(const juce::var& v, juce::uint32& out);

/** A response root split into the three phases it applies in, with its id namespace checked. */
struct Plan {
    bool hasPatch = false;
    bool hasTrackOps = false;
    bool modeStated = false; // "mode" was given; false lets a replace that only validates as a merge repair
    bool merge = false;      // the mode the patch phase starts in
    juce::var trackOps;      // {"timelineOps": [addTrack/addInstrumentTrack ...]}, void when none
    juce::var otherOps; // {"timelineOps": [placeClips/writeLane/placeMidiClip/setTempo/addMarker ...]}, void when none
    std::vector<int> trackOpIndex, otherOpIndex; // each phase op's index in the response's own list
    std::vector<Reservation> reservations;
    std::set<juce::uint32> patchNodeIds;
    bool buildsInstrumentTracks = false;
    juce::var
        repairedRoot; // the response with the app's repairs (readPlan); the patch phase reads this, not the raw root
    const TempoMapData* meter = nullptr; // the song's bar lines, for notes that name a bar
    juce::String request;                // the user's words the plan answers (readPlan's `request`)
    std::vector<PlanNote> notes;         // what readPlan dropped or ignored; those ops are already out of otherOps
    std::set<juce::uint32> unusableIds;  // ids that clashed: a writeLane naming one is ambiguous, so it is skipped
    std::optional<ModuleRequest> module; // the "module" request, read; checked against real nodes in runPlan
    std::function<juce::var(const juce::var&)> place; // set by the caller: moves the repaired plan's new parts
    std::vector<planplace::Copy> copies;              // tracks to copy before the plan runs, filled by `place`
    /** The repaired plan with its new parts where the person wants them. */
    juce::var placed(const juce::var& repaired) const { return place ? place(repaired) : repaired; }
};

/** Points every writeLane on `cutoff` or `resonance` that names a module the answer never created at a Filter that
 * exists (see docs/ai/timeline-ops.md#default-stages-and-inserts), noting each repair in `out`; a default Filter
 * the lane lands on is reserved in `out.reservations`. With `localSong` (the answer came as a "song", which only a
 * local model sends the app) a cutoff sweep put on a default Filter is also widened to a range that is heard. `root` is
 * the response's object, changed in place; `liveIds` = every node uid now live. Run after the plan's other repairs and
 * before ids are reserved. */
void repairOrphanLanes(juce::DynamicObject& root, const std::set<juce::uint32>& liveIds, bool localSong, Plan& out);

/** Reads `root` into `out`; empty on success, else the rejection. `liveIds` = every node uid now live. `request` is
 * the user's words, read only to judge whether accents were asked for. `existingTrackCount` = the timeline's
 * tracks other than Automation, so a `{"index": N}` track selector is matched to the tracks the plan adds. */
juce::String readPlan(const juce::var& root, const std::set<juce::uint32>& liveIds, Plan& out,
                      const juce::String& request = {}, int existingTrackCount = 0);

/** The project's tracks as a placement reads them (AIIntegrationServicePlacement.cpp). */
planplace::Project describeProject(const TimelineDoc& doc, const juce::AudioProcessorGraph& graph,
                                   const TimelineOpsHost* host);

/** Makes each second track through `host`, sources looked up in `doc` first. Empty on success, else the failure. */
juce::String makeCopies(const std::vector<planplace::Copy>& copies, const TimelineDoc& doc, TimelineOpsHost& host);

/** The preview sentence for `copies`; empty without any. `doc` = the project before them. */
juce::String describeCopies(const std::vector<planplace::Copy>& copies, const TimelineDoc& doc);

/** `root` with a merge's removal of the track's own Gate, EQ and Compressor undone and the new cables pointed at the
 * first of them; `root` itself (and no note) when `request` asks for the removal or the stages are not one clean run.
 */
juce::var keepChannelStages(const juce::var& root, const juce::AudioProcessorGraph& graph, const juce::String& request,
                            std::vector<PlanNote>& notes);

/** What the person asked, without the reply-context block a card reply puts in front of it. */
juce::String userWordsOf(const juce::String& request);

/** The uids of the nodes `graph` has that `before` lacks. */
std::set<juce::uint32> addedSince(const juce::AudioProcessorGraph& graph,
                                  const std::set<juce::AudioProcessorGraph::NodeID>& before);

/** Inside a merge's patch, before macro ports are minted for its cables: a stereo source whose left leg the patch
 * routed through new modules (`freshIds`) to a module it already fed in `before` gets its right leg routed the same
 * way. The old cables stay for cutCablesUnderInsertedEffects. Nothing for a request it would not cut for. */
void routeRightLegsWithTheLeft(juce::AudioProcessorGraph& graph,
                               const std::vector<juce::AudioProcessorGraph::Connection>& before,
                               const std::set<juce::uint32>& freshIds, const juce::String& request);

/** After a merge's patch: every cable in `before` between two modules that were already there and that the patch also
 *  routed through new modules only (`freshIds`) is cut so the new modules sit in the chain. No
 *  cut when `request` asks for parallel, send, alongside or blend. Adds one note per route. */
void cutCablesUnderInsertedEffects(juce::AudioProcessorGraph& graph,
                                   const std::vector<juce::AudioProcessorGraph::Connection>& before,
                                   const std::set<juce::uint32>& freshIds, const juce::String& request,
                                   std::vector<PlanNote>& notes);

/** What one run of the three phases produced. */
struct RunResult {
    bool ok = true;
    juce::String message;
    juce::String opsPreview; // the TimelineOps sentences of phases 1 and 3, joined
    bool merge = false;      // the mode the patch phase ran in
    juce::var patchBefore;   // graphToJSON before / after the patch phase (void without a patch)
    juce::var patchAfter;
    std::vector<PlanNote> notes;          // every skipped, ignored and clamped detail, in plan order
    std::optional<ResolvedModule> module; // the plan's custom module, resolved against the graph the patch ran on
    std::vector<TimelineEffect> effects;  // the timeline phases' changes, in op order
};

/** Runs phases 1-3 of `plan` against `doc`/`graph`, building through `buildHost`. `root` is the patch.
 *  A non-null `router` (live graph only, never a scratch copy) wraps the patch phase's graph mutation. */
RunResult runPlan(const Plan& plan, const juce::var& root, TimelineDoc& doc, juce::AudioProcessorGraph& graph,
                  TimelineOpsHost& buildHost, bool checkStructure, const ConnectionRouter* router = nullptr);

/** Every change of `run` as a card row (patch, custom module, then timeline), notes on the rows they explain,
 *  worded from `scratch` (the graph the preview ran on). Past a card's limit, one row per group and kind. */
std::vector<PlanChangeRow> buildChangeRows(const RunResult& run, const juce::AudioProcessorGraph& scratch);

/** A TimelineOpsHost that builds stand-ins on a scratch doc and graph, for previewing a plan. */
class StandInHost final : public TimelineOpsHost {
public:
    StandInHost(TimelineDoc& doc, juce::AudioProcessorGraph& graph, const TempoMapData* meter = nullptr)
        : doc_(doc)
        , graph_(graph)
        , meter_(meter) {}
    const TempoMapData* tempoMap() const override { return meter_; }
    std::optional<InstrumentTrackBuildResult> addInstrumentTrack(const juce::String& name,
                                                                 const juce::String& instrumentType, bool poly,
                                                                 const std::vector<InstrumentTrackInsert>& inserts,
                                                                 const juce::var& envelopeParams,
                                                                 const juce::var& instrumentParams) override;
    std::optional<InstrumentTrackBuildResult>
    addInstrumentTrackWithSound(const juce::String& name, const juce::String& instrumentType, bool poly,
                                const std::vector<InstrumentTrackInsert>& inserts, const juce::var& envelopeParams,
                                const juce::var& instrumentParams, const juce::String& sound) override;
    bool recordBatch(const std::function<void()>& mutation) override;
    TimelineDoc* editableTimelineDoc() override { return &doc_; }
    bool canSetTempo() const override { return true; }
    bool setTempo(double bpm) override;
    bool canSetSongKey() const override { return true; }
    bool setSongKey(const MusicalScale& key) override;
    bool canDuplicateTracks() const override { return true; }
    bool duplicateTrackSound(TrackId source, const juce::String& name) override;

private:
    std::optional<InstrumentTrackBuildResult>
    buildStandIns(const juce::String& name, const juce::String& instrumentType, const juce::String& envelopeShapeType,
                  const std::vector<InstrumentTrackInsert>& inserts, const juce::var& envelopeParams,
                  const juce::var& instrumentParams);
    TimelineDoc& doc_;
    juce::AudioProcessorGraph& graph_;
    const TempoMapData* meter_ = nullptr;
};

} // namespace synth::projectedit
