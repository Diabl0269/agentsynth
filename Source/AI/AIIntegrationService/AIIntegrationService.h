#pragma once

#include "AI/AIProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/SongSteps/SongSteps.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "Timeline/TimelineOps.h"

class AppUndoManager; // Forward declaration — the service only holds a non-owning pointer.

namespace synth {
class TempoMapData; // Transport/TempoMap.h
class TransportService;
} // namespace synth
namespace synth::planrevert {
struct PlanSnapshot;
}
namespace synth::songsteps {
struct SongChange;
}
namespace synth::planplace {
enum class Choice;
struct Placement;
struct Project;
struct Request;
} // namespace synth::planplace

namespace synth {

namespace projectedit {
struct Plan;
struct RunResult;
} // namespace projectedit

class MacroSet;

/** Runs a graph mutation and routes every cable it adds across a macro boundary through macro ports; returns the
 *  mutation's own result. Must call `mutation` exactly once, synchronously. */
using ConnectionRouter = std::function<bool(const std::function<bool()>& mutation)>;

/** One change of a plan's patch as the card lists it: "Filter 1 | Cutoff | 2.0 kHz -> 800 Hz". */
struct PlanChangeRow {
    juce::String part;    // the module ("Filter", "Filter 2" when two of a type are named) or "Cable" / "Modulation"
    juce::String setting; // the parameter, "New module", or the endpoints of a cable
    juce::String before;  // empty for something added
    juce::String after;   // "added" / "removed" for a module or cable
    songsteps::StepKind kind = songsteps::StepKind::settings; // the icon
    planplace::Effect effect = planplace::Effect::changed;    // the group the card lists it in
    juce::String reason = {};                                 // the muted second line: why the app did this
};

/** The outcome of previewing or applying one edit plan (a patch plus a sibling "timelineOps" list). */
struct ProjectEditResult {
    bool ok = true;
    juce::String message;           // on failure the first problem found, worded for the model
    juce::String previewText;       // on success: the patch phase, then the timeline ops, as sentences
    juce::StringArray previewLines; // the same sentences, one per phase, for a UI that lists them
    bool merge = false;             // the mode the patch phase ran in
    juce::var patchBefore;          // graphToJSON around the patch phase (preview: of the scratch); void without one
    juce::var patchAfter;
    // On success the plan with its tracks as repaired (skipped lanes are still in it): name and count tracks from this.
    juce::var playedPlan;
    // Small mistakes the plan was repaired around instead of being refused for, in plain words
    // (docs/ai/timeline-ops.md#one-bad-detail-does-not-sink-the-plan): `skippedCount` of them dropped an op or an
    // id, `adjustedCount` moved a value into its range. Empty for a plan with nothing to repair.
    juce::StringArray notes;
    int skippedCount = 0;
    int adjustedCount = 0;
    juce::String notDone; // the one "Not done" line for dropped automation curves; empty without any
    // Every change the plan makes as one row each, for the card. `patchLineCount` of the first previewLines are
    // sentences the rows stand in for: all of them when there are rows.
    std::vector<PlanChangeRow> changeRows;
    int patchLineCount = 0;
    juce::String intro;          // the chat's line above the card, when the plan has its own; else empty
    bool changesNothing = false; // the plan applies and would leave the project exactly as it is
    // A real apply that pushed an undo step: the live project around it (NOT patchBefore/After, which are of the
    // scratch graph and number new nodes differently), what a card's Undo and Apply again work from.
    std::shared_ptr<const planrevert::PlanSnapshot> liveBefore, liveAfter;
    // Where the plan's new parts go, when the caller asked (AI/PlanRevert/PlanPlacement.h); null otherwise.
    std::shared_ptr<const planplace::Placement> placement;
};

/**
 * @class AIIntegrationService
 * @brief Orchestrates AI interactions and bridges them with the synth engine.
 */
class AIIntegrationService {
public:
    /** @param undoManager Optional — when supplied, applyPatch() becomes undoable. Defaults to null
     *  so callers that don't own an undo manager (e.g. tests) keep working unchanged. */
    AIIntegrationService(juce::AudioProcessorGraph& graph, AppUndoManager* undoManager = nullptr);
    ~AIIntegrationService();

    /** Installs (or clears) the undo manager used to make applyPatch() undoable. */
    void setUndoManager(AppUndoManager* um) { undoManager = um; }

    /** Installs (or clears) the macro routing for a live-graph AI apply: `router` wraps the untrusted patch apply
     *  (see ConnectionRouter) and `macros` is the set the ports it mints land in, so the undo step captures both.
     *  Both must be set together; null/empty keeps the direct apply. Both must outlive the service or be cleared. */
    void setMacroRouting(MacroSet* macros, ConnectionRouter router);

    /** Installs (or clears) the read-only context that scopes what a request shows the model: with it, each track's
     *  macro is sent as one line unless the request names it or `selectedNodes()` touches it. Without it the whole
     *  patch is sent. Both must outlive the service or be cleared together. */
    void setScopeContext(const MacroSet* macros,
                         std::function<std::vector<juce::AudioProcessorGraph::NodeID>()> selectedNodes);

    /** True when the last request built left a track out of the patch it sent; a replace is then applied as a merge. */
    bool lastContextWasCollapsed() const { return lastContextCollapsed_; }

    /** True when the last request went to a local (non-hosted) model about a patch that had modules; its plan or patch
     *  then always runs as a merge, because a small model's "replace" would wipe the user's sound. */
    bool lastRequestWasMergeOnly() const { return lastRequestMergeOnly_; }

    /** Sets (or clears) the bearer token forwarded to the active provider. Safe to call before a
     *  provider is installed — the value is re-pushed once one is (see setProvider()). */
    void setAuthToken(const juce::String& token);

    /** Sets (or clears) the callback the provider uses to get a new access token after a 401. Same re-push contract as
     *  setAuthToken(). */
    void setAuthRefresher(AIProvider::AuthRefresher refresher);

    /** Sets the request timeout, in milliseconds, forwarded to the active provider. Same re-push
     *  contract as setAuthToken()/setConversationId() — safe to call before a provider exists. */
    void setRequestTimeoutMs(int timeoutMs);

    /** The currently configured request timeout, in milliseconds. Defaults to 240000 (4 minutes)
     *  until changed via setRequestTimeoutMs(). */
    int getRequestTimeoutMs() const { return currentRequestTimeoutMs; }

    /** Installs (or clears) the timeline/transport this service reads for arrangement context.
     *  Non-owning — MainComponent owns both for the app's lifetime.
     *
     *  Mirrors setProvider()/setUndoManager(): a plain pointer setter, safe to call with either
     *  argument null (arrangement context is then simply omitted from the outgoing request, same
     *  as an empty TimelineDoc would produce). */
    void setTimelineContext(const TimelineDoc* doc, const TransportService* transport) {
        timelineDoc = doc;
        transportService = transport;
        refreshSystemPrompt(); // the timeline tool section is gated on context being present
    }

    /** The timeline installed by setTimelineContext(), or null. */
    const TimelineDoc* getTimelineDoc() const { return timelineDoc; }

    /** Switches the LOCAL model's timeline/automation authoring on or off. `MainComponent` sets
     *  this unconditionally on at startup now that the timeline is GA (there is no more
     *  Preferences toggle to drive it). Kept as its own switch, separate from setTimelineContext(),
     *  so tests can flip authoring on/off without standing up or tearing down a timeline context.
     *
     *  On (and with a timeline context installed): the system prompt teaches the `timelineOps`
     *  grammar, the structured-output schema handed to the provider grows an optional
     *  `timelineOps` property (AIStateMapper::getPatchSchemaWithTimelineOps), and the outgoing
     *  request's context gains an "Automation targets" section (the (nodeUuid, paramId) pairs
     *  writeLane needs — see buildAutomationTargetsSection). Off: prompt, schema and context are
     *  byte-identical to the pre-timeline behaviour. Extraction/preview/apply stay wired either
     *  way — they act on what a response actually carries, and the Apply gate is the user's. */
    void setTimelineToolsEnabled(bool enabled) {
        if (timelineToolsEnabled == enabled)
            return;
        timelineToolsEnabled = enabled;
        refreshSystemPrompt();
    }

    // 0 = the shipped pin; see kProjectGeneratePromptVersion.
    void setProjectPromptVersion(int version) { projectPromptVersionOverride = version; }
    /** Which edit-plan prompt a local model gets: the app's own small one (default), or the vendored production prompt
     *  whole (kept only as the harness's reference). */
    enum class LocalPromptStyle { minimal, full };
    void setLocalPromptStyle(LocalPromptStyle style) { localPromptStyle = style; }
    /** The next edit plan asks for a whole song, track or beat: the local prompt then adds the song-layout rules and a
     *  worked song. The chat sets it from its song-request test before each send; it has no effect on a hosted send. */
    void setLocalSongRequest(bool wholeSong) { localSongRequest = wholeSong; }
    bool areTimelineToolsEnabled() const { return timelineToolsEnabled; }

    // -- Timeline operations -----------------------------------------------------------------
    // The write half of the timeline seam. A timelineOps envelope is a SIBLING of a patch
    // suggestion, never nested inside one — a "timeline" key inside patch JSON stays refused by
    // validatePatch forever. See AIIntegrationServiceTimelineOps.cpp for the full flow (also
    // documented in docs/ai/timeline-ops.md#sibling-never-nested).

    /** The timelineOps envelope carried by a model response, or a void var if it has none. Static
     *  and public so a harness/test can reproduce the real extraction. */
    static juce::var extractTimelineOps(const juce::String& response);

    /** True once MainComponent has wired the live timeline in (setTimelineContext). Without it
     *  there is nothing to validate against, and timeline suggestions are not offered at all. */
    bool hasTimelineContext() const { return timelineDoc != nullptr; }

    /** The names of the project's sounds as a request lists them, with every nested one `request` names. */
    juce::StringArray projectSoundNames(const juce::String& request = {}) const;

    /** Validates an envelope against the live timeline + graph WITHOUT applying it. Fails (applying
     *  nothing, as always) when no timeline context is installed. */
    TimelineOpsResult previewTimelineOps(const juce::var& envelope) const;

    /** Installed by the app-level owner (MainComponent) to route an Apply back to
     *  `TimelineOps::apply` with the real doc, graph and undo manager.
     *
     *  The service holds the timeline only as a CONST pointer (it is a context reader), and it
     *  owns no undo manager for the timeline — so the host supplies the write path, exactly as
     *  AIChatComponent supplies its own urlOpener. With no callback installed, applyTimelineOps()
     *  reports that it cannot apply rather than silently doing nothing. */
    using TimelineOpsApplyCallback = std::function<TimelineOpsResult(const juce::var& envelope)>;
    void setTimelineOpsApplyCallback(TimelineOpsApplyCallback callback) { timelineOpsApply = std::move(callback); }

    /** The app's graph-side builder for addInstrumentTrack ops; null (the default) rejects them. Not owned. */
    void setTimelineOpsHost(TimelineOpsHost* host) { timelineOpsHost = host; }
    /** The song's bar lines, for bar numbers shown to the person; null without a host (4/4). */
    const TempoMapData* tempoMap() const;

    /** Applies a previously previewed envelope through the host callback. One undo step. */
    TimelineOpsResult applyTimelineOps(const juce::var& envelope);

    /** Hard cap on how many paramTargets one arrange request offers — mirrors the server's
     *  MAX_PARAM_TARGETS (synth-platform automation-generate/capability.ts): a longer list would be
     *  rejected with a 400 before any model ever saw it. Targets past the cap are dropped from the
     *  tail, in graph order — the same "bound the request, never fail it" posture as
     *  buildAutomationTargetsSection()'s character cap. */
    static constexpr int kMaxRemoteParamTargets = 64;

    // -- Edit plans (AIIntegrationServiceProjectEdit.cpp) ---------------------------------------

    /** Checks a plan on scratch copies, mutating nothing live. With a `placement` request a new part that meets music
     *  already in the project goes where the request says (docs/ai/timeline-ops.md#where-a-new-part-goes); `root` is
     *  always the model's own plan. Without one the plan runs exactly as written. With `asOf`, against that earlier
     *  state of the project instead of the live one: whether the plan fitted the project its request saw. */
    ProjectEditResult previewProjectEdit(const juce::var& root, const planplace::Request* placement = nullptr,
                                         const planrevert::PlanSnapshot* asOf = nullptr) const;

    /** Previews, then applies the whole plan as ONE undo step through the host; all or nothing.
     *  With no host installed (a plugin build or a test without a timeline), a plan that carries no
     *  timeline ops still applies: its patch goes through applyPatch() in the mode the preview chose. */
    ProjectEditResult applyProjectEdit(const juce::var& root, const planplace::Request* placement = nullptr);

    /** The project's tracks as a placement reads them, and what `plan` would do with them, with no preview run. */
    planplace::Project describeProjectForPlacement() const;
    planplace::Placement placementOf(const juce::var& plan, const planplace::Request& request) const;

    /** What the live project holds that an edit plan can change; nullopt without a host (a plugin build). */
    std::optional<planrevert::PlanSnapshot> capturePlanSnapshot() const;

    /** Puts the project's graph, timeline, macros, tempo and song key to `target` as ONE new undo step on the shared
     *  stack (Cmd+Z brings the state before back), the way a card's Undo and Apply again do; the editor is told
     *  before and after like for an apply. Refused while the project loads. */
    ProjectEditResult restorePlanSnapshot(const planrevert::PlanSnapshot& target);

    /** Runs `hook` after every undo or redo step settles (not after this service's own applies and restores), while the
     * returned handle lives (null without an undo manager): how a card follows Cmd+Z and Shift+Cmd+Z. */
    [[nodiscard]] std::shared_ptr<void> addUndoSettledHook(std::function<void()> hook);

    /** The undo manager's edit serial (it moves with every edit, undo and redo); 0 without an undo manager. */
    int undoEditSerial() const;

    /** Asks for an edit plan: hosted `project.generate`, or the local model with the same fields. `refusedRetry`
     *  marks the one retry of a refused plan (hosted only): the request carries `refusedRetry: true`. */
    AIProvider::RequestId sendProjectMessage(const juce::String& text, AIProvider::CompletionCallback callback,
                                             bool refusedRetry = false);

    // -- Song steps (AIIntegrationServiceSongSteps.cpp, docs/ai/song-steps.md)
    // ------------------------------------------ A whole song asked of the hosted service: a free, priced plan first,
    // then a build streamed step by step that ends in the same edit plan sendProjectMessage() returns. Only a hosted
    // provider whose service has the routes offers it; everything else keeps the single project.generate request.

    /** What a plan request came back with: a plan to show, "the service has no song routes" (the caller falls back to
     *  sendProjectMessage()), or a failure to word for the user. */
    struct SongPlanOutcome {
        enum class Kind { plan, unsupported, failed };
        Kind kind = Kind::failed;
        songsteps::PlanReply reply;
        AIProvider::AIError error;
        juce::String sentMelodyName;     // the melody the request carried, empty when it carried none
        std::int64_t sentMelodyClip = 0; // that melody's timeline clip id (0 when none)
    };
    using SongPlanCallback = std::function<void(const SongPlanOutcome&)>;

    /** True while a hosted provider is installed and has not answered a plan request with "no such route" (404). */
    bool canPlanSongs() const { return provider != nullptr && provider->isHosted() && !songRoutesMissing; }

    /** Asks for a priced plan (free). `length` is "short", "medium" or "long" and `detail` "light", "full" or "rich",
     *  each empty to let the prompt decide; `previousPlan` (the plan object of an earlier reply, or void) makes `text`
     *  a change request to that plan. The callback fires once, on the message thread. A 404 sets canPlanSongs() false
     *  for this provider and answers `unsupported`. */
    AIProvider::RequestId planSong(const juce::String& text, const juce::String& length, const juce::String& detail,
                                   const juce::var& previousPlan, SongPlanCallback callback);

    struct SongBuildOutcome {
        // superseded: a change of this song took its place. held: the song is ready and waits for replaceSong().
        enum class Kind { applied, rejected, failed, cancelled, expired, quotaExceeded, superseded, held };
        Kind kind = Kind::failed;
        juce::String message;        // failed, rejected, expired and quotaExceeded: the reason, in words for the user
        bool refunded = false;       // failed: the server gave the uses back
        ProjectEditResult edit;      // applied: what the one undo step did
        songsteps::StreamEvent done; // applied, rejected and held: the final event (notes, summary)
        // Ended without a last line: the server is being told to stop, and what it cost follows on onDroppedCharge.
        bool dropped = false;
        int httpStatus = 0; // the server refused the request: its status and error code
        juce::String code;
    };
    /** The uses a build the app gave up cost in the end; unset = not known. */
    using SongChargeCallback = std::function<void(std::optional<int>)>;
    /** What becomes of a song that has arrived: into the project, kept for replaceSong(), or dropped for a newer. */
    enum class SongArrival { apply, hold, discard };
    struct SongBuildCallbacks {
        std::function<void(const songsteps::StreamEvent&)> onEvent; // every event of the stream, in order
        std::function<void(const SongBuildOutcome&)> onFinished;    // exactly once
        std::shared_ptr<const planplace::Request> placement;        // where the song goes next to music that is there
        std::function<SongArrival()> onArrival;                     // asked when the song arrives; none = apply
        SongChargeCallback onDroppedCharge; // at most once, after onFinished reported an outcome with `dropped`
    };

    /** Spends the plan's price and builds it: streams the steps to `callbacks.onEvent`, and on the final `done`
     * previews and applies its edit plan as one undo step. `requestText` is the user's own words, kept in the chat
     * history with a one-line answer so later edits have the context. Give the build up with cancelSongBuild(); plain
     * cancelRequest() only closes the stream, which the hosted server never sees, so it builds and charges to the end.
     */
    AIProvider::RequestId buildSong(const juce::String& requestText, const songsteps::PlanReply& reply,
                                    SongBuildCallbacks callbacks);

    /** Asks what changing the running build `buildId` to `text` would do and cost. The callback fires once, with the
     *  answer, or null and the error. */
    AIProvider::RequestId
    changeSong(const juce::String& buildId, const juce::String& text,
               std::function<void(const songsteps::SongChange*, const AIProvider::AIError&)> callback);
    /** Spends a change's price and builds the changed song, beside the first build's open stream; as buildSong(). */
    AIProvider::RequestId buildSongChange(const juce::String& changeId, const songsteps::SongPlan& plan,
                                          const juce::String& requestText, SongBuildCallbacks callbacks);
    /** Gives up the build streaming as `id`: the server is told to stop and the stream is closed; before the build has
     *  named itself the stream stays open, unseen, until it does. `onCharged` fires at most once, possibly inside this
     *  call, and never after the service is gone. */
    void cancelSongBuild(AIProvider::RequestId id, SongChargeCallback onCharged);
    /** Puts a held song into the project as ONE undo step, first taking the project back to `backTo` (the project
     *  without the song it replaces) when given. A refused song leaves the project as it was. */
    ProjectEditResult replaceSong(const planrevert::PlanSnapshot* backTo, const juce::var& envelope,
                                  const planplace::Request* placement, const juce::String& requestText,
                                  const juce::String& title);

    /** Where the Knowledge lines of a request come from (the store's `linesToSend`); empty source = none. Read at each
     *  hosted `patch.generate` and `project.generate` request, never cached. */
    void setKnowledgeSource(std::function<juce::StringArray()> source) { knowledgeSource = std::move(source); }

    /** The `project.generate` request body for `text`; public so tests reproduce the real request. */
    juce::var buildProjectRequestBody(const juce::String& text) const;
    juce::String buildProjectAugmentedContent(const juce::String& text) const;
    juce::String buildLocalProjectSystemPrompt(const juce::String& text) const;

    /** Builds the `timeline.generate` request body for `text`. Public for the same reason
     *  extractTimelineOps() is: tests and harnesses reproduce the real request rather than
     *  approximating it. See its definition for the field-by-field breakdown. */
    juce::var buildArrangeRequestBody(const juce::String& text) const;

    /** Sets (or clears) the conversation id forwarded to the active provider. Same re-push contract
     *  as setAuthToken(). Callers normally never call this directly — sendMessage() manages it —
     *  except AIChatComponent, which clears it (empty string) on a plan downgrade. */
    void setConversationId(const juce::String& id);

    /** The current server-side conversation id, i.e. what setConversationId()/the
     *  conversationId re-push contract above most recently stored — NOT the client's own
     *  local-history id (AIChatComponent::currentLocalConversationId is a different, unrelated
     *  identifier). Empty when nothing has been persisted server-side yet (free plan, or no
     *  successful hosted response so far this session). Used by AIChatComponent's rating sync
     *  to key the feedback POST against the right server conversation. */
    juce::String getConversationId() const { return currentConversationId; }

    /**
     * @class Listener
     * @brief Interface for observing AI-driven changes to the synthesizer state.
     */
    class Listener {
    public:
        virtual ~Listener() = default;
        // Called BEFORE the patch is applied to the graph — listeners must tear down any UI that holds
        // references into the graph's processors (e.g. detach module components so ScopeComponent timers
        // stop) before the old processors/VisualBuffers are freed. Default no-op for listeners that don't.
        virtual void aiPatchAboutToApply() {}
        /** Before a restore writes anything (restorePlanSnapshot), whether or not it frees a module. */
        virtual void aiRestoreAboutToStart() {}
        /** Before a restore frees `nodes`, and only those: let go of them. */
        virtual void aiNodesAboutToGo(const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) {
            juce::ignoreUnused(nodes);
            aiPatchAboutToApply();
        }
        virtual void aiPatchApplied() = 0;
    };

    void addListener(Listener* l) { listeners.add(l); }
    void removeListener(Listener* l) { listeners.remove(l); }

    void setProvider(std::unique_ptr<AIProvider> newProvider);

    /** Maximum number of retained user/assistant turn pairs, beyond the system prompt. Oldest
     *  pairs are trimmed first once this cap is exceeded. */
    static constexpr int kMaxHistoryTurns = 8;

    /** Sends a user message and gets a response. */
    AIProvider::RequestId sendMessage(const juce::String& text, AIProvider::CompletionCallback callback,
                                      bool useStructuredOutput = false);

    /** sendMessage for a question to a local model: the project goes along so it can be answered ("what key is this
     * song in?"), and no schema does, so the answer comes back in words. */
    AIProvider::RequestId sendQuestion(const juce::String& text, AIProvider::CompletionCallback callback);

    /** Abandons an in-flight request obtained from sendMessage(). The caller's callback still
     *  fires exactly once, with AIErrorKind::Cancelled, and no assistant turn is added to the
     *  history. A stale or unknown handle is a safe no-op. */
    void cancelRequest(AIProvider::RequestId requestId);

    /** Installed by the app: true (after saying why, in the status bar) while edits must wait, i.e. a project is still
     *  loading. applyPatch, applyProjectEdit and applyTimelineOps then change nothing and fail with "Still loading";
     *  the caller may apply again once it is done. Unset (a test, a plugin) never refuses. */
    void setEditGate(std::function<bool()> refusesEdit) { editGate = std::move(refusesEdit); }

    /** Installed by the app: the melody a new song plan request carries (the one selected MIDI clip), or nothing. A
     *  re-plan never carries one; the server keeps the first plan's. Unset sends none. */
    void setGivenMelodySource(std::function<std::optional<songsteps::GivenMelody>()> source) {
        givenMelodySource = std::move(source);
    }

    /** Applies a JSON patch to the graph. */
    bool applyPatch(const juce::String& jsonString, bool mergeMode = false);

    /** applyPatch() for a patch an outside agent wrote against the whole live patch (docs/ai/mcp-server.md). */
    bool applyAgentPatch(const juce::String& jsonString, bool mergeMode);

    /** Computes the before/after graph snapshots a proposed patch would produce, WITHOUT applying
     *  anything to the live graph — the basis for the chat UI's diff preview.
     *
     *  @return true if the patch applied cleanly to the scratch graph (matching what applyPatch()
     *          would report on a fresh live graph); false if it failed validation or application —
     *          `before`/`after` are still populated either way (after reflects the unapplied,
     *          pre-patch state on failure), so a caller can still show "preview unavailable" using
     *          the same values. Never touches getLastPatchError()/getLastPatchErrorCode()/
     *          didLastPatchRepairMode() — this never mutates the graph the user is looking at, so
     *          it must not clobber the error state from a previous real Apply attempt. */
    bool computePatchPreview(const juce::String& jsonString, bool mergeMode, juce::var& before, juce::var& after);

    /** How many correction round-trips applyPatchWithRetry() may make after the first rejected
     *  patch. Total attempts are kMaxPatchRetries + 1.
     *
     *  Deliberately small. Each retry is a full model round-trip the user is waiting on, and a
     *  model that has failed twice on the same stated reason is not usually one more nudge away
     *  from success — surfacing the error beats spinning. */
    static constexpr int kMaxPatchRetries = 2;

    /** Reported before each correction round-trip, so the UI can show that a retry is happening
     *  and why, instead of appearing to hang. */
    struct PatchRetryInfo {
        int failedAttempt = 0; // 1-based index of the attempt that was just rejected
        int totalAttempts = 0; // kMaxPatchRetries + 1
        juce::String error;    // validation message being sent back to the model
    };

    using PatchApplyCallback = std::function<void(bool success, const juce::String& error)>;
    using PatchRetryCallback = std::function<void(const PatchRetryInfo&)>;

    /** Applies a patch; on a validation failure, asks the model to correct it and retries, bounded
     *  by kMaxPatchRetries (each retry announced via `onRetry`). `onComplete` is invoked exactly
     *  once — synchronously when no provider is installed or the first attempt succeeds. */
    void applyPatchWithRetry(const juce::String& jsonString, bool mergeMode, PatchApplyCallback onComplete,
                             PatchRetryCallback onRetry = {});

    /** Why the most recent applyPatch() returned false, in human-readable form.
     *
     *  Empty when the last apply succeeded. Callers MUST surface this — a rejected patch that is
     *  swallowed silently looks to the user like a dead Apply/Merge button. */
    const juce::String& getLastPatchError() const { return lastPatchError; }

    /** The typed reason the most recent applyPatch() returned false.
     *
     *  PatchValidationError::None when the last apply succeeded, or when it failed inside
     *  applyJSONToGraph rather than validation. Callers that need to react by category (retry,
     *  repair, give up) should switch on this rather than parse getLastPatchError(). */
    PatchValidationError getLastPatchErrorCode() const { return lastPatchErrorCode; }

    /** Whether the most recent applyPatch() reinterpreted a mode-less patch as a merge.
     *
     *  See applyPatch(): the repair only ever turns a rejected *replace* into a *merge* (never the
     *  destructive direction), only when the model stated no "mode", and only when validation
     *  accepts the patch that way. */
    bool didLastPatchRepairMode() const { return lastPatchModeRepaired; }

    /** Extracts the JSON payload from a model response that may wrap it in prose or fences. Public
     *  and static so the offline measurement harness can reproduce exactly the extraction
     *  applyPatch() performs, rather than approximating it. */
    static juce::String extractJsonFromResponse(const juce::String& response);

    /** Returns the current graph state as a JSON string for context. */
    juce::String getPatchContext();

    /** Returns the chat history. */
    const std::vector<AIProvider::Message>& getHistory() const { return chatHistory; }

    /** Clears the chat history (except the system prompt). */
    void clearHistory();

    /** Replaces the history with `turns` (a restored conversation); keeps the system prompt. */
    void setHistory(const std::vector<AIProvider::Message>& turns);

    void setModel(const juce::String& name);
    juce::String getCurrentModel() const;
    void fetchAvailableModels(std::function<void(const juce::StringArray& models, bool success)> callback);

    /** True when the active provider sends the prompt/patch to a remote/hosted server
     *  (RemoteProvider). False for a local provider (Ollama) or when none is installed yet. */
    bool isCurrentProviderHosted() const { return provider != nullptr && provider->isHosted(); }
    bool hasProvider() const { return provider != nullptr; }

private:
    /** The project's song key as the requests carry it ("D Dorian (D E F G A B C)"); empty when it has none. */
    juce::String songKeyContext() const;

    std::shared_ptr<const planplace::Placement> placeWith(projectedit::Plan& plan, const planplace::Request* request,
                                                          const TimelineDoc& doc,
                                                          const juce::AudioProcessorGraph& graph) const;
    bool runPlanLive(const juce::var& root, projectedit::Plan& plan, TimelineDoc& doc,
                     const std::set<juce::uint32>& uidsBefore, projectedit::RunResult& run);
    bool writePlanSnapshot(const planrevert::PlanSnapshot& target, TimelineDoc& doc, bool& ok);
    void runWithRestoreMotion(bool nodesComeBack, const std::function<void()>& edit);
    juce::var songBuildBody() const;
    struct SongStream;
    void stopSongStream(const std::shared_ptr<SongStream>& stream);
    void sendSongCancel(const juce::String& buildId, SongChargeCallback onCharged);
    AIProvider::RequestId streamSong(const juce::String& route, const juce::var& body, const songsteps::SongPlan& plan,
                                     const juce::String& requestText, SongBuildCallbacks callbacks);
    SongBuildOutcome takeSong(const songsteps::StreamEvent& done, const juce::String& planKey,
                              const juce::String& title, const juce::String& requestText,
                              const SongBuildCallbacks& callbacks);
    void rememberSong(const juce::String& requestText, const juce::String& title);
    void noteTracksLeaving();
    bool ownEditRunning_ = false; // see addUndoSettledHook()

    std::unique_ptr<AIProvider> provider;
    std::vector<AIProvider::Message> chatHistory;
    juce::AudioProcessorGraph& audioGraph;
    AppUndoManager* undoManager = nullptr;
    MacroSet* routingMacros = nullptr;
    ConnectionRouter connectionRouter; // empty: a patch apply wires cables straight
    const MacroSet* scopeMacros_ = nullptr;
    std::function<std::vector<juce::AudioProcessorGraph::NodeID>()> scopeSelection_;
    mutable bool lastContextCollapsed_ = false;
    mutable bool lastRequestMergeOnly_ = false;
    juce::String currentAuthToken;
    AIProvider::AuthRefresher currentAuthRefresher;
    juce::String currentConversationId;
    int currentRequestTimeoutMs = 240000;
    std::map<std::uint64_t, std::weak_ptr<SongStream>> songStreams; // the builds that have not ended, by request id
    bool songRoutesMissing = false; // the hosted service answered a plan request with 404
    juce::String lastPatchError;
    PatchValidationError lastPatchErrorCode = PatchValidationError::None;
    bool lastPatchModeRepaired = false;
    juce::ListenerList<Listener> listeners;

    // Non-owning, installed post-construction via setTimelineContext() — see its doc comment.
    // Either or both may be null until setTimelineContext() is called, which is why
    // buildPatchAugmentedContent()'s arrangement section null-checks both before using them.
    const TimelineDoc* timelineDoc = nullptr;
    const TransportService* transportService = nullptr;

    // The host's write path, installed by MainComponent — see setTimelineOpsApplyCallback().
    TimelineOpsApplyCallback timelineOpsApply;
    std::function<bool()> editGate;                                           // see setEditGate()
    std::function<std::optional<songsteps::GivenMelody>()> givenMelodySource; // see setGivenMelodySource()
    bool editsRefused() const { return editGate && editGate(); }
    TimelineOpsHost* timelineOpsHost = nullptr; // see setTimelineOpsHost()

    // The runtime switch behind setTimelineToolsEnabled(). Off by default: the timeline prompt
    // section, schema extension and targets context only exist once the app explicitly opts in.
    bool timelineToolsEnabled = false;
    int projectPromptVersionOverride = 0;
    std::function<juce::StringArray()> knowledgeSource;
    juce::StringArray knowledgeLines() const { return knowledgeSource ? knowledgeSource() : juce::StringArray(); }
    // The Knowledge notes as a "tasteProfile" list for a request body; void (field omitted) when there are none.
    juce::var tasteProfileVar() const;
    LocalPromptStyle localPromptStyle = LocalPromptStyle::minimal;
    bool localSongRequest = false;

    // The (nodeUuid, paramId, range) inventory a `writeLane` op needs. See
    // AIIntegrationServiceRequestSending.cpp for why uuids are included here despite
    // ArrangementContext's no-uuid rule (also in docs/ai/timeline-ops.md#the-local-path).
    juce::String buildAutomationTargetsSection() const;

    // One automatable parameter on one addressable node — the shared enumeration behind BOTH
    // renderings of the same inventory: buildAutomationTargetsSection() (the local model's text
    // section) and buildArrangeRequestBody()'s paramTargets (timeline.generate's structured
    // field). One enumeration, two renderings, so the two surfaces can never disagree about which
    // parameters are automatable. min/max/defaultValue are in the parameter's OWN units (the
    // model writes raw values; TimelineOps::validate re-checks against the live range anyway).
    struct AutomationTargetInfo {
        juce::String nodeUuid;
        juce::String nodeName; // display name (AudioProcessor::getName()), same as the text section
        juce::String paramId;
        float min = 0.0f;
        float max = 0.0f;
        float defaultValue = 0.0f;
    };

    // Graph order, unbounded — each caller applies its own cap. See
    // AIIntegrationServiceRequestSending.cpp's definition for what's included/excluded.
    std::vector<AutomationTargetInfo> enumerateAutomationTargets() const;

    // A "quickControls" plan, and the request's "sounds" it answers (AIIntegrationServiceQuickControls.cpp).
    ProjectEditResult previewQuickControls(const juce::var& root, const planrevert::PlanSnapshot* asOf) const;
    ProjectEditResult applyQuickControls(const juce::var& root);
    // A plan with "macroHeader", with or without "quickControls" (AIIntegrationServiceMacroHeader.cpp).
    ProjectEditResult previewMacroHeader(const juce::var& root, const planrevert::PlanSnapshot* asOf) const;
    ProjectEditResult applyMacroHeader(const juce::var& root);
    juce::var projectSoundsVar(const juce::String& request) const;

    ProjectEditResult applyPatchOnlyPlan(const juce::var& root); // applyProjectEdit with no host installed

    // The live graph as the model sees it: graphToJSON without the trusted-only node fields, and with the tracks the
    // request leaves out collapsed (one line each in `collapsedLines`, sets lastContextCollapsed_).
    juce::var buildStrippedPatchJson(const juce::String& request, juce::StringArray& collapsedLines) const;

    // Removes the collapsed tracks' modules and cables from `graphJson`; returns one line per collapsed track.
    juce::StringArray collapseTracksForRequest(juce::var& graphJson, const juce::String& request) const;

    // The prompt section that tells the model which tracks were collapsed; empty for none.
    static juce::String collapsedTracksSection(const juce::StringArray& collapsedLines);

    // True while the timeline tool surface should be offered to the model: the switch is on AND
    // a timeline context is installed.
    bool timelineToolsActive() const { return timelineToolsEnabled && hasTimelineContext(); }

    void initSystemPrompt();

    /** The full system-message text sent as the system turn. initSystemPrompt() pushes it;
     *  refreshSystemPrompt() swaps it in place (see its own comment). */
    juce::String buildSystemPrompt() const;
    void refreshSystemPrompt();

    /** Builds the patch-augmented request content for a user message, without mutating chatHistory. `question`: the
     * same project, worded to be answered rather than edited. */
    juce::String buildPatchAugmentedContent(const juce::String& text, bool question = false);

    enum class LocalAsk { chat, edit, question };
    AIProvider::RequestId sendLocalMessage(const juce::String& text, AIProvider::CompletionCallback callback,
                                           LocalAsk ask);

    // Wraps a caller's completion callback with shared success bookkeeping (assistant-turn
    // history, conversation-id re-push). Shared by sendMessage() and sendProjectMessage().
    AIProvider::CompletionCallback wrapCompletionForHistory(AIProvider::CompletionCallback callback);

    // Keeps chatHistory bounded to kMaxHistoryTurns pairs; see its definition for the invariant it
    // preserves.
    void trimHistory();

    /** One correction round-trip of applyPatchWithRetry(), recursing until the patch applies or
     *  `failedAttempt` reaches kMaxPatchRetries + 1. */
    void requestPatchCorrection(int failedAttempt, bool mergeMode, const juce::String& originalRequest,
                                PatchApplyCallback onComplete, PatchRetryCallback onRetry);

    /** The message sent back to the model naming the specific validation failure and restating
     *  `originalRequest`. See its definition for why restating the request matters. */
    static juce::String buildCorrectionPrompt(const juce::String& originalRequest, const juce::String& error);

    /** The most recent user-authored chat turn, for restating what a correction round-trip's patch
     *  was actually for. */
    juce::String mostRecentUserRequest() const;

    /** Whether the patch states a non-empty "mode" — an intent the mode repair in applyPatch()
     *  must not override. */
    static bool hasExplicitMode(const juce::var& json);

    /** Trusted-replays the live graph's current AIStateMapper::graphToJSON() into `scratch`
     *  (clearExisting=true, trusted=true). See its definition for why that's safe here and where
     *  it's shared. */
    void replayLiveGraphTrusted(juce::AudioProcessorGraph& scratch) const;

    JUCE_DECLARE_WEAK_REFERENCEABLE(AIIntegrationService)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AIIntegrationService)
};

} // namespace synth
