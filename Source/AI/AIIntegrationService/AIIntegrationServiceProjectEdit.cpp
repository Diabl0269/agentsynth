// The edit plan ("project edit"): one response that carries a patch AND a sibling "timelineOps"
// list, previewed on a scratch copy and applied as ONE undo step in a fixed order - track-creating
// ops, then the patch (merge, its ids widened by what those ops built), then every other op. Also
// the way to ask for one: sendProjectMessage, hosted (project.generate) or local (sendPrompt with
// the same fields). Reading and running a plan lives in AIIntegrationServiceProjectEditRun.cpp; the
// whole mechanism is documented in docs/ai/timeline-ops.md#one-edit-plan.
#include "../generated/ProjectGenerate.g.h"
#include "AI/PartNames.h"
#include "AI/PatchDiff.h"
#include "AI/PatchEval.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/ProjectGenerate/LocalProjectPrompt.h"
#include "AI/QuickControls.h"
#include "AIIntegrationService.h"
#include "AIIntegrationServiceInternal.h"
#include "AppUndoManager.h"
#include "Music/SongKey.h"

#include <algorithm>
#include <map>

namespace synth {

namespace {

std::set<juce::uint32> liveNodeUids(const juce::AudioProcessorGraph& graph) {
    std::set<juce::uint32> uids;
    for (auto* node : graph.getNodes())
        uids.insert(node->nodeID.uid);
    return uids;
}

std::set<juce::uint32> savedNodeUids(const juce::var& graph) {
    std::set<juce::uint32> uids;
    if (const auto* nodes = graph.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes)
            uids.insert((juce::uint32)(juce::int64)node.getProperty("id", 0));
    return uids;
}

// The newest user turn: the words the plan answers.
juce::String lastUserRequest(const std::vector<AIProvider::Message>& history) {
    for (auto it = history.rbegin(); it != history.rend(); ++it)
        if (it->role == "user")
            return it->content;
    return {};
}

// Every node in `graph` that `before` did not hold, in creation order (uids only grow).
std::vector<juce::AudioProcessorGraph::NodeID> nodesCreatedSince(const juce::AudioProcessorGraph& graph,
                                                                 const std::set<juce::uint32>& before) {
    std::vector<juce::AudioProcessorGraph::NodeID> created;
    for (auto* node : graph.getNodes())
        if (before.count(node->nodeID.uid) == 0)
            created.push_back(node->nodeID);
    std::sort(created.begin(), created.end(), [](auto a, auto b) { return a.uid < b.uid; });
    return created;
}

juce::String countText(int n, const juce::String& singular, const juce::String& plural) {
    return juce::String(n) + " " + (n == 1 ? singular : plural);
}

// The patch phase in one sentence, from the same before/after snapshots the patch card diffs
// (PatchDiff.h): a merge as what it changes, a replace as what the new patch contains.
juce::String describePatchPhase(const projectedit::RunResult& run) {
    if (run.patchBefore.isVoid())
        return {};
    if (!run.merge) {
        const auto summary = summarizePatch(run.patchAfter);
        return "Replaces the patch with " + countText((int)summary.nodeTypes.size(), "module", "modules") + " and " +
               countText(summary.connectionCount, "connection", "connections");
    }
    int counts[7] = {};
    for (const auto& change : computeDiff(run.patchBefore, run.patchAfter))
        ++counts[(int)change.kind];
    using Kind = PatchChange::Kind;
    juce::StringArray parts;
    auto add = [&](Kind kind, const char* verb, const char* singular, const char* plural) {
        if (const int n = counts[(int)kind]; n > 0)
            parts.add(juce::String(verb) + " " + countText(n, singular, plural));
    };
    add(Kind::NodeAdded, "adds", "module", "modules");
    add(Kind::NodeRemoved, "removes", "module", "modules");
    add(Kind::ParamChanged, "changes", "parameter", "parameters");
    add(Kind::ConnectionAdded, "adds", "connection", "connections");
    add(Kind::ConnectionRemoved, "removes", "connection", "connections");
    add(Kind::ModulationAdded, "adds", "modulation", "modulations");
    add(Kind::ModulationRemoved, "removes", "modulation", "modulations");
    // A plan that only builds tracks carries an empty merge patch; saying it "changes nothing"
    // above the track sentence read like a failure, so that sentence is left out.
    if (parts.isEmpty())
        return run.opsPreview.isNotEmpty() ? juce::String() : juce::String("Merges a patch that changes nothing");
    return "Merges a patch that " + parts.joinIntoString(", ");
}

// Judged on the whole patch as saved, not on the sentence: that one leaves out a sequencer's pattern and where a module
// sits, which are edits too.
bool leavesEverythingAsItIs(const projectedit::RunResult& run) {
    return run.opsPreview.isEmpty() && !run.module &&
           (run.patchBefore.isVoid() ||
            juce::JSON::toString(run.patchBefore, true) == juce::JSON::toString(run.patchAfter, true));
}

ProjectEditResult toResult(const projectedit::RunResult& run) {
    ProjectEditResult result;
    result.ok = run.ok;
    result.message = run.message;
    result.merge = run.merge;
    result.patchBefore = run.patchBefore;
    result.patchAfter = run.patchAfter;
    if (!run.ok)
        return result;
    for (const auto& note : run.notes) {
        result.notes.add(note.text);
        (note.kind == projectedit::PlanNote::Kind::Skipped ? result.skippedCount : result.adjustedCount)++;
    }
    result.changesNothing = leavesEverythingAsItIs(run);
    juce::StringArray sentences;
    sentences.add(describePatchPhase(run));
    if (run.module)
        sentences.add(describeModule(*run.module));
    if (run.opsPreview.isNotEmpty())
        sentences.add(run.opsPreview.substring(0, 1).toUpperCase() + run.opsPreview.substring(1));
    sentences.removeEmptyStrings();
    result.patchLineCount = describePatchPhase(run).isNotEmpty() ? 1 : 0;
    result.previewText = sentences.joinIntoString(". ") + ".";
    for (const auto& sentence : sentences)
        result.previewLines.add(sentence + ".");
    return result;
}

ProjectEditResult rejected(const juce::String& message) {
    ProjectEditResult result;
    result.ok = false;
    result.message = message;
    return result;
}

// The tracks a new track is appended after: the Automation track is kept last, so a new track lands before it.
int nonAutomationTrackCount(const TimelineDoc& doc) {
    const auto& tracks = doc.getTracks();
    return static_cast<int>(
        std::count_if(tracks.begin(), tracks.end(), [](const auto& t) { return t.kind != TrackKind::Automation; }));
}

} // namespace

// The preview mutates nothing live: the live graph is trusted-replayed into a scratch (exactly as
// computePatchPreview does), the doc is copied through its own toVar/fromVar, and the SAME
// runPlan the apply uses runs all three phases against the copies. Track builds go to a stand-in
// host (StandInHost: the doc track plus unwired nodes of the right types), because the graph side
// of an instrument track cannot be dry-run; every other check is the real one. `asOf` swaps the live project for an
// earlier snapshot of it and changes nothing else, so "fitted then, refused now" means an edit in between is the cause.
ProjectEditResult AIIntegrationService::previewProjectEdit(const juce::var& root, const planplace::Request* placement,
                                                           const planrevert::PlanSnapshot* asOf) const {
    if (QuickControlsRequest::isIn(root)) // no patch and no placement: its own read, check and apply
        return previewQuickControls(root, asOf);
    TimelineDoc scratchDoc;
    const bool docCopied =
        timelineDoc == nullptr || scratchDoc.fromVar(asOf != nullptr ? asOf->timeline : timelineDoc->toVar());
    juce::AudioProcessorGraph scratchGraph;
    prepareGraphForPatchEval(scratchGraph);
    if (asOf != nullptr) // before the plan is read: where its parts go depends on the project it is read against
        AIStateMapper::applyJSONToGraph(asOf->graph, scratchGraph, /*clearExisting=*/true, /*trusted=*/true);
    projectedit::Plan plan;
    plan.meter = tempoMap();
    const auto placed = placeWith(plan, placement, scratchDoc, asOf != nullptr ? scratchGraph : audioGraph);
    if (const auto error =
            projectedit::readPlan(root, asOf != nullptr ? savedNodeUids(asOf->graph) : liveNodeUids(audioGraph), plan,
                                  lastUserRequest(chatHistory), nonAutomationTrackCount(scratchDoc));
        error.isNotEmpty())
        return rejected(error);
    // The model saw a patch with tracks left out, so a replace would delete them: run it as a merge. So does a local
    // model's plan on a patch with modules: its replace would wipe the user's sound.
    if (lastContextCollapsed_ || lastRequestMergeOnly_)
        plan.merge = true;
    const bool carriesOps = !plan.trackOps.isVoid() || !plan.otherOps.isVoid();
    if (carriesOps && timelineDoc == nullptr)
        return rejected("This build has no timeline wired in, so timeline changes cannot be checked or applied.");
    if (plan.buildsInstrumentTracks && timelineOpsHost == nullptr)
        return rejected("This build cannot create instrument tracks from here.");
    if (plan.module && (timelineOpsHost == nullptr || !timelineOpsHost->canBuildCustomModules()))
        return rejected("This build cannot build a custom module from here.");

    if (!docCopied)
        return rejected("The timeline could not be copied for validation, so nothing was checked or applied.");
    if (asOf == nullptr)
        replayLiveGraphTrusted(scratchGraph);

    projectedit::StandInHost standIn(scratchDoc, scratchGraph, tempoMap());
    const auto copied = projectedit::describeCopies(plan.copies, scratchDoc);
    if (const auto error = projectedit::makeCopies(plan.copies, scratchDoc, standIn); error.isNotEmpty())
        return rejected(error);
    auto run = projectedit::runPlan(plan, root, scratchDoc, scratchGraph, standIn, /*checkStructure=*/true);
    if (copied.isNotEmpty())
        run.opsPreview = copied + (run.opsPreview.isNotEmpty() ? "; " + run.opsPreview : juce::String());
    auto result = toResult(run);
    result.placement = placed;
    if (run.ok) {
        result.playedPlan = plan.repairedRoot;
        result.changeRows = projectedit::buildChangeRows(run, scratchGraph);
    }
    return result;
}

// Preview first (nothing live is touched by a rejection), then all three phases inside ONE
// host->recordBatch: the graph + timeline + macro transaction every instrument-track flow uses, so
// one Cmd+Z reverts the tracks, the patch and the notes and lanes together. Still inside it, the host
// places every new node the patch left without a position (placeNewModules,
// docs/ai/timeline-ops.md#where-things-land), so where things land is part of that one step too.
//
// Listeners: aiPatchAboutToApply fires before the batch (the editor detaches its module
// components, so nothing holds a processor the patch phase frees) and aiPatchApplied after it, on
// success and on failure alike, because the backstop below rebuilds the graph too. On undo and redo
// the transaction's own snapshot actions keep the same invariant (docs/ai/engine.md): their
// pre-restore hook detaches every module component before a processor is freed and their
// post-restore hook refreshes the canvas, as for every other graph-changing track flow.
//
// Backstop: a phase failing here after the preview passed is unreachable by construction for a
// doc-only op and a patch (the preview ran the same code on identical copies). It is reachable
// only through a host build failing, whose graph side the preview could not dry-run. Then the doc
// is restored from its pre-batch toVar() and the graph from a pre-batch trusted graphToJSON() replay,
// and the failure is returned. The macro set is the host's and is not restored here (the real host
// removes what a failed build made; an EARLIER successful build in the same plan keeps its macro),
// except for a plan with a custom module: its grouping runs last (after placeNewModules, so the members
// have spots), and a host that cannot group them puts the macros back too, so nothing half-built stays.
ProjectEditResult AIIntegrationService::applyProjectEdit(const juce::var& root, const planplace::Request* placement) {
    if (editsRefused())
        return rejected("Still loading");
    if (QuickControlsRequest::isIn(root))
        return applyQuickControls(root);
    TimelineDoc* doc = timelineOpsHost != nullptr ? timelineOpsHost->editableTimelineDoc() : nullptr;
    if (doc == nullptr)
        return applyPatchOnlyPlan(root);

    const auto preview = previewProjectEdit(root, placement);
    if (!preview.ok)
        return preview;
    projectedit::Plan plan;
    plan.meter = tempoMap();
    placeWith(plan, placement, *doc, audioGraph);
    const auto uidsBefore = liveNodeUids(audioGraph);
    if (const auto error =
            projectedit::readPlan(root, uidsBefore, plan, lastUserRequest(chatHistory), nonAutomationTrackCount(*doc));
        error.isNotEmpty())
        return rejected(error);
    if (lastContextCollapsed_ || lastRequestMergeOnly_)
        plan.merge = true; // as in the preview above, so the apply runs the mode the preview proved

    projectedit::RunResult run;
    const auto liveBefore = capturePlanSnapshot();
    bool pushed = false;
    runWithRestoreMotion(/*nodesComeBack=*/false, [&] { pushed = runPlanLive(root, plan, *doc, uidsBefore, run); });

    juce::Logger::writeToLog(juce::String("applyProjectEdit ") + (run.ok ? "applied" : "rejected: " + run.message));
    if (!run.ok)
        return rejected(run.message);
    auto result = preview;
    if (pushed && liveBefore.has_value()) {
        result.liveBefore = std::make_shared<const planrevert::PlanSnapshot>(*liveBefore);
        if (const auto liveAfter = capturePlanSnapshot(); liveAfter.has_value()) {
            result.liveAfter = std::make_shared<const planrevert::PlanSnapshot>(*liveAfter);
            timelineOpsHost->noteAppliedGraph(result.liveAfter->graph);
        }
    }
    result.message = pushed ? "Applied the edit plan as one undo step."
                            : "The project already matched this edit plan, so nothing changed.";
    return result;
}

// The batch of applyProjectEdit with its listeners and backstop (above). True when it pushed a step.
bool AIIntegrationService::runPlanLive(const juce::var& root, projectedit::Plan& plan, TimelineDoc& doc,
                                       const std::set<juce::uint32>& uidsBefore, projectedit::RunResult& run) {
    juce::WeakReference<AIIntegrationService> weakThis(this);
    listeners.call([](Listener& l) { l.aiPatchAboutToApply(); });

    const juce::var docBefore = doc.toVar();
    const juce::var graphBefore = AIStateMapper::graphToJSON(audioGraph);
    const bool addsMacros = plan.module.has_value() || !plan.copies.empty(); // a copied track brings its macro
    const juce::var macrosBefore = addsMacros ? timelineOpsHost->macroSnapshot() : juce::var();
    if (const auto* ops = root.getProperty("timelineOps", {}).getArray(); ops != nullptr && !ops->isEmpty())
        noteTracksLeaving();
    const bool pushed = timelineOpsHost->recordBatch([&] {
        run.message = projectedit::makeCopies(plan.copies, doc, *timelineOpsHost);
        run.ok = run.message.isEmpty();
        if (run.ok)
            run = projectedit::runPlan(plan, root, doc, audioGraph, *timelineOpsHost, /*checkStructure=*/false,
                                       &connectionRouter);
        if (run.ok) {
            timelineOpsHost->placeNewModules(nodesCreatedSince(audioGraph, uidsBefore));
            if (!run.module ||
                timelineOpsHost->buildCustomModule(run.module->name, run.module->memberUuids, run.module->face))
                return;
            run.ok = false;
            run.message = "The custom module could not be built, so nothing was applied.";
        }
        doc.fromVar(docBefore);
        AIStateMapper::applyJSONToGraph(graphBefore, audioGraph, /*clearExisting=*/true, /*trusted=*/true);
        if (!macrosBefore.isVoid())
            timelineOpsHost->restoreMacros(macrosBefore);
    });

    if (auto* self = weakThis.get())
        self->listeners.call([](Listener& l) { l.aiPatchApplied(); });
    return pushed;
}

// No host means no timeline to write and no batch to record into (a plugin build, or a test without
// a timeline). A plan with no timeline ops is then just a patch: preview it the same way, then hand
// it to applyPatch() in the mode the preview settled on, which is one undo step on the service's own
// undo manager. A plan that does carry ops is refused, as before.
ProjectEditResult AIIntegrationService::applyPatchOnlyPlan(const juce::var& root) {
    if (auto* ops = root.getProperty("timelineOps", {}).getArray(); ops != nullptr && !ops->isEmpty())
        return rejected("Edit plans cannot be applied from here.");
    auto preview = previewProjectEdit(root);
    if (!preview.ok)
        return preview;
    if (!applyPatch(juce::JSON::toString(root), preview.merge))
        return rejected(lastPatchError.isNotEmpty() ? lastPatchError : juce::String("The patch could not be applied."));
    preview.message = "Applied the patch as one undo step.";
    return preview;
}

// -- asking for one -----------------------------------------------------------------------------

// The timeline.generate body (buildArrangeRequestBody: userPrompt, arrangementContext, paramTargets,
// availableTracks) plus "currentPatch": the same stripped graph JSON the patch path sends the model,
// as an object, omitted when the graph has no nodes (project.generate then says "Current patch is
// empty."). productName is the provider's to add, as for every capability.
// setProjectPromptVersion() overrides it for the eval harness, which measures a newer server prompt before any
// app build asks for it: an app may only pin a version once the deployed service serves it.
// Prompt versions: 2 envelope and instrumentParams, 3 whole-track rules, 4 song layout, 5 tempo and
// section markers, 6 drums on one Drum Kit track instead of one Oscillator track per drum, 7 a sequencer's
// pattern as the node's "state" (steps, velocity, chance) instead of eight step parameters, 8 the song key (a
// songKey context line and the setSongKey op), 9 new and edited Sequencers stay on Follow Song Key, 10 a part is played
// by clip notes OR a sequencer wired to the track's instrument, never both, and accents get a real velocity spread, 11
// the same with the sequencer cable on the MIDI sentinel and Run on, 12 an Oscillator or Wavetable track already
// carries a bypassed Filter after its envelope, 13 the reply may carry up to three follow-up suggestions, 14 the plan
// may carry a "module" request, 15 a question gets a root "answer" in words and changes nothing, 16 the request lists
// the project's "sounds" and the plan may carry "quickControls" for one of them.
static constexpr int kProjectGeneratePromptVersion = 16;
// The vendored header carries the pinned version (and the song schema the local grammar uses); it can never lag it.
static_assert(generated::kProjectGeneratePromptVersion == kProjectGeneratePromptVersion,
              "re-vendor Source/AI/generated/ProjectGenerate.g.h from synth-platform (codegen:project-prompt) when the "
              "pinned hosted version changes");

juce::String AIIntegrationService::songKeyContext() const {
    if (transportService == nullptr)
        return {};
    const auto key = transportService->getDocumentState().songKey;
    return key.has_value() ? keyDisplayName(*key) + " (" + keyNoteNames(*key) + ")" : juce::String();
}

juce::var AIIntegrationService::buildProjectRequestBody(const juce::String& text) const {
    juce::var body = buildArrangeRequestBody(text);
    juce::StringArray collapsedLines;
    const juce::var patch = buildStrippedPatchJson(text, collapsedLines);
    // currentPatch is a typed patch the server parses, so the collapsed tracks ride in the request text.
    if (const auto collapsed = collapsedTracksSection(collapsedLines); collapsed.isNotEmpty())
        body.getDynamicObject()->setProperty("userPrompt", text + "\n\n" + collapsed);
    const auto* nodes = patch.getProperty("nodes", {}).getArray();
    const bool hasPatch = nodes != nullptr && !nodes->isEmpty();
    if (hasPatch)
        body.getDynamicObject()->setProperty("currentPatch", patch);
    if (const auto sounds = projectSoundsVar(text); !sounds.isVoid())
        body.getDynamicObject()->setProperty("sounds", sounds);
    // The same "is there a patch" decision gates merge-only: a local model's plan on a patch with modules runs as a
    // merge (hosted is unchanged). Hosted song planning builds this body too, hence the provider test.
    lastRequestMergeOnly_ = hasPatch && provider != nullptr && !provider->isHosted();
    // The project's song key, when it has one: "D Dorian (D E F G A B C)". Absent without a key.
    if (const auto key = songKeyContext(); key.isNotEmpty())
        body.getDynamicObject()->setProperty("songKey", key);
    // The user's Knowledge notes (docs/ai/knowledge.md): up to 8 lines, omitted when there are none.
    if (const auto taste = tasteProfileVar(); !taste.isVoid())
        body.getDynamicObject()->setProperty("tasteProfile", taste);
    // Pins the server prompt this build understands: version 2 teaches addInstrumentTrack's "envelope" and
    // "instrumentParams", 3 adds the whole-track rules, 4 the song layout the server expands into ordinary
    // clips, 5 the tempo and markers (setTempo and addMarker ops), 6 the Drum Kit track, 7 a sequencer's
    // pattern state, 8 the song key ("songKey" below, and the setSongKey op), 9 Sequencers staying on Follow Song
    // Key, 10 one player per part (clip notes or a sequencer) and 11 that part's cable on the MIDI sentinel with Run
    // on. A build that does not understand those fields sends no version and keeps getting version 1, so a server
    // deploy can never hand an older app a field it would reject.
    body.getDynamicObject()->setProperty("promptVersion", projectPromptVersionOverride > 0
                                                              ? projectPromptVersionOverride
                                                              : kProjectGeneratePromptVersion);
    // This build has the MIDI CC module and the 3D morph map (morph3d, morphZ on Filter and LFO): the server
    // offers them only to a request that says so, because an older app would reject a plan naming them.
    body.getDynamicObject()->setProperty("midiCcMorph3d", true);
    return body;
}

// The local transport's user message: byte-identical to what project.generate's buildProjectUserMessage builds from
// the same body (synth-platform project-generate/capability.ts): sections joined by exactly one blank line, no
// trailing newline - the patch (or "Current patch is empty."), the sounds when there are any, the arrangement when
// non-empty, the song key when set, the tracks, the targets, the prompt. The system prompt
// (buildLocalProjectSystemPrompt) carries the output rules.
juce::String AIIntegrationService::buildProjectAugmentedContent(const juce::String& text) const {
    const juce::var body = buildProjectRequestBody(text);
    juce::StringArray sections;
    if (body.hasProperty("currentPatch"))
        sections.add("Current patch state:\n```json\n" + juce::JSON::toString(body["currentPatch"], true) + "\n```");
    else
        sections.add("Current patch is empty.");
    if (body.hasProperty("sounds"))
        sections.add("Sounds in this project:\n```json\n" + juce::JSON::toString(body["sounds"], true) + "\n```");
    const juce::String arrangement = body["arrangementContext"].toString();
    if (arrangement.trim().isNotEmpty())
        sections.add("Arrangement context:\n" + arrangement);
    if (body.hasProperty("songKey"))
        sections.add("Song key: " + body["songKey"].toString());
    sections.add("Project tracks:\n```json\n" + juce::JSON::toString(body["availableTracks"], true) + "\n```");
    sections.add("Automation targets:\n```json\n" + juce::JSON::toString(body["paramTargets"], true) + "\n```");
    sections.add(body["userPrompt"].toString());
    return sections.joinIntoString("\n\n");
}

juce::var AIIntegrationService::tasteProfileVar() const {
    const auto lines = knowledgeLines();
    if (lines.isEmpty())
        return {};
    juce::Array<juce::var> list;
    for (const auto& line : lines)
        list.add(line);
    return juce::var(list);
}

// ONE intent, two transports: hosted -> the project.generate capability
// with buildProjectRequestBody; local -> sendPrompt with the same fields composed into the user message, the
// production project.generate prompt (+ module table) as the system message, and getProjectEditSchema()
// (the widened edit plan plus the optional "song" layout) as the contract. Both answer with a root that
// previewProjectEdit/applyProjectEdit consume; a local "song" is expanded in readPlan. Same history contract as
// sendMessage: the raw text is the user turn; the composed context exists only on the wire.
AIProvider::RequestId AIIntegrationService::sendProjectMessage(const juce::String& text,
                                                               AIProvider::CompletionCallback callback,
                                                               bool refusedRetry) {
    chatHistory.push_back({"user", text});
    trimHistory();

    if (!provider) {
        if (callback) {
            AIProvider::AIResponse response;
            response.success = false;
            response.error.kind = AIProvider::AIErrorKind::Schema; // no provider configured — client precondition
            response.error.message = "Error: No AI provider selected.";
            callback(response);
        }
        return {};
    }

    if (provider->isHosted()) {
        lastRequestMergeOnly_ = false;
        juce::var body = buildProjectRequestBody(text);
        // The retry of a refused plan: the server does not count it as a use (up to its daily allowance).
        if (refusedRetry)
            body.getDynamicObject()->setProperty("refusedRetry", true);
        return provider->sendCapabilityRequest("project.generate", body, wrapCompletionForHistory(std::move(callback)));
    }

    std::vector<AIProvider::Message> request = chatHistory;
    if (!request.empty() && request.front().role == "system")
        request.front().content = buildLocalProjectSystemPrompt(text);
    else
        request.insert(request.begin(), {"system", buildLocalProjectSystemPrompt(text)});
    request.back().content = buildProjectAugmentedContent(text);
    return provider->sendPrompt(request, wrapCompletionForHistory(std::move(callback)),
                                localSongRequest
                                    ? AIStateMapper::getLocalSongSchema()
                                    : AIStateMapper::getProjectEditSchema(projectgenerate::asksForQuickControls(text)));
}

} // namespace synth

// Concern: the change rows the chat card shows for the patch phase.
namespace synth::projectedit {

namespace {

// A plan that changes more than this many things keeps its sentence: a column of fifty rows is not a review.
constexpr size_t kMaxRows = 24;

const juce::AudioProcessorParameterWithID* findParam(const juce::AudioProcessorGraph& graph, const juce::String& uuid,
                                                     const juce::String& paramId) {
    for (auto* node : graph.getNodes()) {
        if (node->getProcessor() == nullptr || AIStateMapper::ensureNodeUuid(node) != uuid)
            continue;
        for (auto* param : node->getProcessor()->getParameters())
            if (auto* withId = dynamic_cast<const juce::AudioProcessorParameterWithID*>(param);
                withId != nullptr && withId->paramID == paramId)
                return withId;
    }
    return nullptr;
}

// "2.0 kHz" / "35%": the parameter's own text for the value, when the value is a number it can render.
juce::String valueText(const juce::AudioProcessorGraph& graph, const PatchChange& change, const juce::var& value,
                       const juce::String& fallback) {
    if (!(value.isDouble() || value.isInt() || value.isInt64()))
        return fallback;
    const auto* param = findParam(graph, change.nodeUuid, change.paramId);
    const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(param);
    if (ranged == nullptr)
        return fallback;
    const auto text = ranged->getText(ranged->convertTo0to1((float)(double)value), 24);
    const auto label = ranged->getLabel();
    return text.isEmpty() ? fallback : (label.isNotEmpty() && !text.endsWith(label) ? text + " " + label : text);
}

// "Filter 1" and "Filter 2" whenever the project holds two nodes of one type, numbered by their order in the new
// snapshot the way the canvas numbers its cards, so a row names the card it changes even when only one of them changed.
class PartNames {
public:
    PartNames(const std::vector<PatchChange>& changes, const juce::var& after) {
        std::set<juce::String> named;
        for (const auto& change : changes)
            if (change.nodeUuid.isNotEmpty())
                named.insert(change.nodeUuid);
        auto* nodes = after.getProperty("nodes", {}).getArray();
        if (nodes == nullptr)
            return;
        std::vector<std::pair<juce::String, juce::String>> all;
        for (const auto& node : *nodes)
            all.emplace_back(node.getProperty("uuid", {}).toString(),
                             node.getProperty("displayName", node.getProperty("type", {})).toString());
        names_ = partnames::numbered(all, named);
    }
    juce::String of(const PatchChange& change) const {
        const auto found = names_.find(change.nodeUuid);
        return found != names_.end() ? found->second : change.nodeType;
    }

private:
    std::map<juce::String, juce::String> names_;
};

PlanChangeRow rowFor(const PatchChange& change, const PartNames& names, const juce::AudioProcessorGraph& graph) {
    using Kind = PatchChange::Kind;
    PlanChangeRow row;
    switch (change.kind) {
    case Kind::NodeAdded:
    case Kind::NodeRemoved:
        row = {names.of(change),
               "New module",
               {},
               change.kind == Kind::NodeAdded ? "added" : "removed",
               songsteps::StepKind::module};
        if (change.kind == Kind::NodeRemoved)
            row.setting = "Module";
        break;
    case Kind::ParamChanged:
        row = {names.of(change), change.paramName, valueText(graph, change, change.beforeValue, change.beforeText),
               valueText(graph, change, change.afterValue, change.afterText), songsteps::StepKind::settings};
        break;
    case Kind::ConnectionAdded:
    case Kind::ConnectionRemoved:
        row = {"Cable",
               change.srcType + " -> " + change.dstType,
               {},
               change.kind == Kind::ConnectionAdded ? "added" : "removed",
               songsteps::StepKind::connect};
        break;
    case Kind::ModulationAdded:
    case Kind::ModulationRemoved:
        row = {"Modulation",
               change.srcType + " -> " + change.dstType +
                   (change.destParamName.isNotEmpty() ? " " + change.destParamName : juce::String()),
               {},
               change.kind == Kind::ModulationAdded ? "added" : "removed",
               songsteps::StepKind::modulation};
        break;
    }
    return row;
}

} // namespace

std::vector<PlanChangeRow> buildChangeRows(const RunResult& run, const juce::AudioProcessorGraph& scratch) {
    std::vector<PlanChangeRow> rows;
    if (run.patchBefore.isVoid())
        return rows;
    if (!run.merge) {
        for (const auto& type : summarizePatch(run.patchAfter).nodeTypes)
            rows.push_back({type, "New module", {}, "added", songsteps::StepKind::module});
        return rows.size() > kMaxRows ? std::vector<PlanChangeRow>{} : rows;
    }
    const auto changes = computeDiff(run.patchBefore, run.patchAfter);
    if (changes.size() > kMaxRows)
        return rows;
    const PartNames names(changes, run.patchAfter);
    for (const auto& change : changes)
        rows.push_back(rowFor(change, names, scratch));
    return rows;
}

} // namespace synth::projectedit

// Concern: the live snapshots around an apply and the restore a card's Undo and Apply again run.
namespace synth {

namespace {

ProjectEditResult failure(const juce::String& message) {
    ProjectEditResult result;
    result.ok = false;
    result.message = message;
    return result;
}

} // namespace

std::optional<planrevert::PlanSnapshot> AIIntegrationService::capturePlanSnapshot() const {
    if (timelineOpsHost == nullptr)
        return std::nullopt;
    const TimelineDoc* doc = timelineOpsHost->editableTimelineDoc();
    if (doc == nullptr)
        return std::nullopt;
    planrevert::PlanSnapshot snapshot;
    snapshot.graph = AIStateMapper::graphToJSON(audioGraph);
    snapshot.timeline = doc->toVar();
    snapshot.macros = timelineOpsHost->macroSnapshot();
    if (transportService != nullptr) {
        const auto& state = transportService->getDocumentState();
        snapshot.tempo = state.bpm;
        if (state.songKey.has_value())
            snapshot.songKey = static_cast<juce::int64>(TransportService::packSongKey(state.songKey));
    }
    return snapshot;
}

std::shared_ptr<void> AIIntegrationService::addUndoSettledHook(std::function<void()> hook) {
    if (undoManager == nullptr)
        return nullptr;
    // A restore or an apply this service runs settles like an undo, but its caller is still in the middle of moving the
    // chat to match, so a card or a version that re-read the project here would act on a half-made step.
    return undoManager->addRestoreSettledHook(
        [weakThis = juce::WeakReference<AIIntegrationService>(this), hook = std::move(hook)] {
            if (auto* self = weakThis.get(); self != nullptr && !self->ownEditRunning_)
                hook();
        });
}

// Everything on screen travels to where an edit of this service leaves it, as on undo and redo.
void AIIntegrationService::runWithRestoreMotion(bool nodesComeBack, const std::function<void()>& edit) {
    if (undoManager == nullptr) {
        edit();
        return;
    }
    const juce::WeakReference<AIIntegrationService> weakThis(this);
    const bool outer = std::exchange(ownEditRunning_, true);
    undoManager->runAsRestore(nodesComeBack ? AppUndoManager::NewNodes::comeBack : AppUndoManager::NewNodes::areNew,
                              edit);
    if (auto* self = weakThis.get())
        self->ownEditRunning_ = outer;
}

// Before the timeline is written, so the rows about to leave can be pictured while they are still there.
void AIIntegrationService::noteTracksLeaving() {
    if (undoManager != nullptr)
        undoManager->fireTracksLeaving();
}

int AIIntegrationService::undoEditSerial() const { return undoManager != nullptr ? undoManager->getEditSerial() : 0; }

// One recordBatch (graph + timeline + macros + the transport steps it groups), so a single Cmd+Z undoes the restore
// and a second Shift+Cmd+Z does it again. The graph goes through the node-preserving restore (nodes the plan did not
// touch keep their processors, which keeps their UI and audio state), with the always-correct replay as the fallback.
// The editor lets go of the modules a restore frees and of nothing else (docs/ai/engine.md), so every other card stays
// the same component and its curves, knobs and shapes travel to the restored values as they do on Cmd+Z.
// If any part fails, the batch is put back as it was and nothing is pushed.
ProjectEditResult AIIntegrationService::restorePlanSnapshot(const planrevert::PlanSnapshot& target) {
    if (editsRefused())
        return failure("Still loading");
    TimelineDoc* doc = timelineOpsHost != nullptr ? timelineOpsHost->editableTimelineDoc() : nullptr;
    if (doc == nullptr)
        return failure("This build cannot change the project from here.");

    bool ok = true;
    bool pushed = false;
    runWithRestoreMotion(/*nodesComeBack=*/true, [&] { pushed = writePlanSnapshot(target, *doc, ok); });
    juce::Logger::writeToLog(juce::String("restorePlanSnapshot ") + (ok ? "restored" : "failed"));
    if (!ok)
        return failure("The project could not be put back.");
    ProjectEditResult result;
    result.message = pushed ? "Done as one undo step." : "The project already matched, so nothing changed.";
    return result;
}

// The batch of restorePlanSnapshot. True when it pushed a step; `ok` is false when it was put back instead.
bool AIIntegrationService::writePlanSnapshot(const planrevert::PlanSnapshot& target, TimelineDoc& doc, bool& ok) {
    juce::WeakReference<AIIntegrationService> weakThis(this);
    listeners.call([](Listener& l) { l.aiRestoreAboutToStart(); });
    // Replaces every node, so everything on them goes first.
    const auto replaceGraph = [this](const juce::var& graph) {
        listeners.call([](Listener& l) { l.aiPatchAboutToApply(); });
        return AIStateMapper::applyJSONToGraph(graph, audioGraph, /*clearExisting=*/true, /*trusted=*/true);
    };

    const juce::var graphBefore = AIStateMapper::graphToJSON(audioGraph);
    const juce::var docBefore = doc.toVar();
    const juce::var macrosBefore = timelineOpsHost->macroSnapshot();
    const bool pushed = timelineOpsHost->recordBatch([&] {
        if (timelineRestoreChangesTracks(doc, target.timeline))
            noteTracksLeaving();
        ok = AIStateMapper::applySnapshotPreservingNodes(
                 target.graph, audioGraph,
                 [this](const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) {
                     listeners.call([&nodes](Listener& l) { l.aiNodesAboutToGo(nodes); });
                 }) ||
             replaceGraph(target.graph);
        ok = ok && doc.fromVar(target.timeline);
        if (ok && !target.macros.isVoid())
            ok = timelineOpsHost->restoreMacros(target.macros);
        if (ok && transportService != nullptr) {
            const auto& state = transportService->getDocumentState();
            if (std::abs(state.bpm - target.tempo) > 1e-9)
                timelineOpsHost->setTempo(target.tempo);
            const auto key =
                target.songKey.isVoid()
                    ? std::optional<MusicalScale>()
                    : TransportService::unpackSongKey(static_cast<std::uint32_t>((juce::int64)target.songKey));
            if (key != state.songKey)
                timelineOpsHost->restoreSongKey(key);
        }
        if (!ok) {
            replaceGraph(graphBefore);
            doc.fromVar(docBefore);
            if (!macrosBefore.isVoid())
                timelineOpsHost->restoreMacros(macrosBefore);
        }
    });

    if (auto* self = weakThis.get())
        self->listeners.call([](Listener& l) { l.aiPatchApplied(); });
    return pushed;
}

} // namespace synth
