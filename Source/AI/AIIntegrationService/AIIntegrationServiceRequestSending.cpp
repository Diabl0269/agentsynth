// Request building & sending: sendMessage/sendProjectMessage and the content/body builders they share (including
// the per-request collapsing of tracks, docs/ai/request-context.md), plus chat-history bookkeeping (trim/clear) that
// every send path feeds into.
#include "AI/ProjectSounds.h"
#include "AI/RequestTracks.h"
#include "AIIntegrationService.h"
#include "MacroSet.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/MacroInletModule.h"
#include "Modules/MacroOutletModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Timeline/ArrangementContext.h"
#include <algorithm>
#include <set>

namespace synth {

AIProvider::RequestId AIIntegrationService::sendMessage(const juce::String& text,
                                                        AIProvider::CompletionCallback callback,
                                                        bool useStructuredOutput) {
    return sendLocalMessage(text, std::move(callback), useStructuredOutput ? LocalAsk::edit : LocalAsk::chat);
}

AIProvider::RequestId AIIntegrationService::sendQuestion(const juce::String& text,
                                                         AIProvider::CompletionCallback callback) {
    return sendLocalMessage(text, std::move(callback), LocalAsk::question);
}

AIProvider::RequestId AIIntegrationService::sendLocalMessage(const juce::String& text,
                                                             AIProvider::CompletionCallback callback, LocalAsk ask) {
    const bool useStructuredOutput = ask == LocalAsk::edit;
    // The stored history always keeps the user's original text. Patch context is ephemeral:
    // it is spliced into the outgoing request only, never retained in chatHistory.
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

    std::vector<AIProvider::Message> request = chatHistory;
    lastRequestMergeOnly_ = false; // buildPatchAugmentedContent sets it when a local model is shown a non-empty patch
    if (ask != LocalAsk::chat && !request.empty())
        request.back().content = buildPatchAugmentedContent(text, ask == LocalAsk::question);

    // With the timeline tools on, the output contract grows an OPTIONAL `timelineOps` array —
    // patch-only responses stay exactly as valid, so nothing changes for pure patch asks.
    auto schema = useStructuredOutput ? (timelineToolsActive() ? AIStateMapper::getPatchSchemaWithTimelineOps()
                                                               : AIStateMapper::getPatchSchema())
                                      : juce::var();

    // Set before every send, empty included: the provider uses it for this one request and forgets it.
    provider->setTasteProfile(knowledgeLines());
    return provider->sendPrompt(request, wrapCompletionForHistory(std::move(callback)), schema);
}

// Every outgoing request needs the same success bookkeeping: append the assistant turn to
// chatHistory (never for a cancelled request — see the comment inside) and capture/re-push a
// Pro-plan conversation id. Shared by sendMessage() and sendProjectMessage() so the two paths
// cannot drift on history or conversation-id behaviour.
AIProvider::CompletionCallback AIIntegrationService::wrapCompletionForHistory(AIProvider::CompletionCallback callback) {
    auto weakThis = juce::WeakReference<AIIntegrationService>(this);
    return [weakThis, callback](const AIProvider::AIResponse& response) {
        if (weakThis.get() == nullptr)
            return; // Service was destroyed

        auto* self = weakThis.get();

        // A cancelled request produced no assistant turn. Recording one would put words in the
        // model's mouth that the user never saw and — because chatHistory is replayed as
        // context — feed that invention back on every later message. The user's own turn
        // stays: they did say it, and it is still on screen.
        if (response.error.kind != AIProvider::AIErrorKind::Cancelled && response.success) {
            self->chatHistory.push_back({"assistant", response.content});
            self->trimHistory();

            // Capture a persisted-conversation id from a Pro-plan hosted backend and re-push
            // it so the NEXT call in this session continues the same server-side thread. A
            // free-plan response carries no id (see AIProvider::AIResponse::conversationId's
            // doc comment) — this is a no-op for that case, not a special branch.
            //
            // Same thread-context as the chatHistory mutation just above (this callback can
            // run on a provider worker thread in test/forceSynchronous mode, or via
            // MessageManager::callAsync in production): safe because no caller starts request
            // N+1 while N's callback is still landing — AIChatComponent disables Send for the
            // whole in-flight window (isWaitingForResponse), so there is never a concurrent
            // processRequest() reading currentConversationId while this write happens.
            if (response.conversationId.isNotEmpty())
                self->setConversationId(response.conversationId);
        }

        if (callback) {
            callback(response);
        }
    };
}

void AIIntegrationService::cancelRequest(AIProvider::RequestId requestId) {
    if (provider)
        provider->cancel(requestId);
}

// graphToJSON builds a fresh DynamicObject tree on every call (not shared with the live graph or
// any other caller), so stripping "state" from these nodes in place cannot mutate anything else.
// "state" is trusted-path-only (a Hosted Plugin's opaque blob, a Sampler's disk path) — the model
// can never author it, so it is pure leakage and token waste over the wire. The one exception is a sequencer's
// pattern, which the model can read and write. Shared by the patch
// path's "Current patch state" section and project.generate's "currentPatch".
juce::var AIIntegrationService::buildStrippedPatchJson(const juce::String& request,
                                                       juce::StringArray& collapsedLines) const {
    juce::var graphJson = AIStateMapper::graphToJSON(audioGraph, /*forModel=*/true);
    if (auto* nodeArr = graphJson.getProperty("nodes", {}).getArray()) {
        for (auto& nodeVar : *nodeArr) {
            if (auto* nodeObj = nodeVar.getDynamicObject()) {
                // A sequencer's pattern is pure data the model can author and edit, and its steps used to be
                // visible as parameters, so it stays.
                const auto type = nodeObj->getProperty("type").toString();
                if (type != "Sequencer" && type != "Poly Sequencer")
                    nodeObj->removeProperty("state");
                nodeObj->removeProperty("cardView");   // which card panels are open: nothing a model can act on
                nodeObj->removeProperty("cardLayout"); // trusted-only presentation, never advertised to a model
                nodeObj->removeProperty("controlStyle");
                nodeObj->removeProperty(kSnapshotsNodeKey); // the user's own; "params" holds what they rest at
            }
        }
    }
    collapsedLines = collapseTracksForRequest(graphJson, request);
    return graphJson;
}

juce::String AIIntegrationService::buildPatchAugmentedContent(const juce::String& text, bool question) {
    juce::StringArray collapsedLines;
    juce::var graphJson = buildStrippedPatchJson(text, collapsedLines);
    juce::String patchSection;
    if (auto* nodeArr = graphJson.getProperty("nodes", {}).getArray(); nodeArr != nullptr && !nodeArr->isEmpty()) {
        lastRequestMergeOnly_ = provider != nullptr && !provider->isHosted(); // a local replace would wipe it
        patchSection = "Current patch state:\n```json\n" + juce::JSON::toString(graphJson) + "\n```";
    }
    if (const auto collapsed = collapsedTracksSection(collapsedLines); collapsed.isNotEmpty())
        patchSection << "\n\n" << collapsed;

    // The timeline sibling of the patch section above, added only when there is an arrangement to
    // report. See ArrangementContext::summarize() (Source/Timeline/ArrangementContext.h) for the
    // security model (read-path only; name-only file references; no plugin identifiers).
    juce::String arrangementSection;
    if (timelineDoc != nullptr && transportService != nullptr && !timelineDoc->isEmpty()) {
        const juce::String summary = ArrangementContext::summarize(
            *timelineDoc, audioGraph, transportService->getPositionSnapshot(), 2000, &transportService->getTempoMap());
        if (summary.isNotEmpty())
            arrangementSection = "## Arrangement\n" + summary;
    }

    juce::String content;
    if (patchSection.isNotEmpty())
        content << patchSection << "\n\n";
    else
        // Structured output was requested but the live graph has no nodes. Silently falling back
        // to bare `text` gave the model no signal either way about whether a patch already exists,
        // so a fresh-session "create a bass patch" request would come back asking the user to
        // paste their (nonexistent) current patch. Say explicitly that the canvas is empty.
        content << "Current patch is empty.\n\n";
    if (arrangementSection.isNotEmpty())
        content << arrangementSection << "\n\n";
    if (question) {
        if (const auto key = songKeyContext(); key.isNotEmpty())
            content << "Song key: " << key << "\n\n";
        content << "The user asks a question about the project above. Answer it in plain words, with no JSON.\n\n";
        content << "User question: " << text;
        return content;
    }
    if (timelineToolsActive()) {
        const juce::String targets = buildAutomationTargetsSection();
        if (targets.isNotEmpty())
            content << targets << "\n\n";
    }
    content << "User request: " << text;
    return content;
}

std::vector<AIIntegrationService::AutomationTargetInfo> AIIntegrationService::enumerateAutomationTargets() const {
    // Uuid-bearing nodes only (a node without one is not addressable by writeLane), float
    // parameters only (that is what an automation lane drives), real ranges from the parameter's
    // own NormalisableRange. See the AutomationTargetInfo doc comment in the header: this ONE
    // enumeration feeds both the local model's text section and the remote timeline.generate body,
    // so the criteria live here and nowhere else.
    std::vector<AutomationTargetInfo> targets;
    for (auto* node : audioGraph.getNodes()) {
        if (node == nullptr || node->getProcessor() == nullptr)
            continue;
        const juce::String uuid = node->properties["uuid"].toString();
        if (uuid.isEmpty())
            continue;

        for (auto* p : node->getProcessor()->getParameters()) {
            auto* f = dynamic_cast<juce::AudioParameterFloat*>(p);
            // A Drum Kit's per-pad parameters stay out: the model drives its group ids, which write the pads. So do its
            // clip knobs and a
            // parameter a module keeps off every surface (ModuleBase::isParameterExposed).
            const auto* module = dynamic_cast<const ModuleBase*>(node->getProcessor());
            if (f == nullptr || isSnapParamId(f->paramID) ||
                (dynamic_cast<DrumKitModule*>(node->getProcessor()) != nullptr &&
                 DrumKitModule::isHiddenFromModel(f->paramID)) ||
                (module != nullptr && !module->isParameterExposed(f->paramID)))
                continue;
            const auto& range = f->getNormalisableRange();
            // getDefaultValue() is normalised (AudioProcessorParameter contract) and only public
            // on the BASE class — AudioParameterFloat re-privatises it — hence the call through
            // `p`. The model needs the default in the parameter's own units, same as min/max.
            targets.push_back({uuid, node->getProcessor()->getName(), f->paramID, range.start, range.end,
                               f->convertFrom0to1(p->getDefaultValue())});
        }
    }
    return targets;
}

// The (nodeUuid, paramId, range) inventory a `writeLane` op needs — the model cannot name a node
// it was never told about. Uuids appear here ON PURPOSE, despite ArrangementContext's no-uuid
// rule: that rule keeps identifiers out of the human-readable SUMMARY (where a display name serves
// better and a leak buys nothing); this section is the ADDRESSING channel without which the
// writeLane grammar is unusable. A node uuid is random per-node identity — never a file path,
// plugin identifier or factory key — and validate() only accepts pairs that resolve against the
// live graph anyway. (Also documented in docs/ai/timeline-ops.md#the-local-path.)
juce::String AIIntegrationService::buildAutomationTargetsSection() const {
    // One line per addressable node: `- "<uuid>" <Display Name>: <paramId> [min..max], ...`.
    // Bounded like the arrangement summary: whole LINES are dropped from the tail past the cap,
    // with a marker, so a huge patch can't flood the request.
    constexpr int kMaxChars = 2000;

    const auto targets = enumerateAutomationTargets();

    juce::StringArray lines;
    int dropped = 0;
    int usedChars = 0;
    // Group consecutive targets by node: enumerateAutomationTargets() emits in graph order, and
    // a uuid is per-node identity, so one node's parameters are always one contiguous run.
    for (size_t i = 0; i < targets.size();) {
        const juce::String uuid = targets[i].nodeUuid;
        const juce::String nodeName = targets[i].nodeName;
        juce::StringArray params;
        for (; i < targets.size() && targets[i].nodeUuid == uuid; ++i)
            params.add(targets[i].paramId + " [" + juce::String(targets[i].min, 3) + ".." +
                       juce::String(targets[i].max, 3) + "]");

        const juce::String line = "- \"" + uuid + "\" " + nodeName + ": " + params.joinIntoString(", ");
        if (usedChars + line.length() > kMaxChars) {
            ++dropped;
            continue;
        }
        usedChars += line.length();
        lines.add(line);
    }

    if (lines.isEmpty())
        return {};
    juce::String section =
        "## Automation targets (for writeLane: nodeUuid + paramId + raw value range)\n" + lines.joinIntoString("\n");
    if (dropped > 0)
        section << "\n... [+" << dropped << " more nodes]";
    return section;
}

// Builds the `timeline.generate` request body for `text` — everything the input schema wants
// except productName, which the provider adds (it owns branding). Fields (see
// TimelineGenerateInputSchema, synth-platform timeline-generate/capability.ts):
//  - `userPrompt`: the RAW user text, deliberately NOT pre-wrapped with patch/arrangement context
//    the way buildPatchAugmentedContent() does — timeline.generate composes its context sections
//    server-side from the structured fields below, unconditionally, so pre-wrapping would
//    duplicate every section in the model input.
//  - `arrangementContext`: ArrangementContext::summarize() of the live doc; "" when the doc is
//    empty or no timeline context is installed (the schema requires the key but allows empty — "a
//    caller with nothing to say should say so explicitly").
//  - `paramTargets`: the SAME (uuid-bearing node, float param, real range) enumeration
//    buildAutomationTargetsSection() renders as text, as structured objects {nodeUuid, nodeName,
//    paramId, min, max, default}, capped at kMaxRemoteParamTargets.
//  - `availableTracks`: one {name, kind, index} per live TimelineDoc track, in doc order.
// The timeline.generate prompt this build understands. Version 2 teaches the drum-hit note fields (chance, repeat,
// flam, nudge, condition); a request that sends no version keeps getting version 1, so a server deploy never hands an
// older app a note field it would reject.
static constexpr int kTimelineGeneratePromptVersion = 2;

juce::var AIIntegrationService::buildArrangeRequestBody(const juce::String& text) const {
    juce::DynamicObject::Ptr body = new juce::DynamicObject();

    // The RAW user text (see the comment above).
    body->setProperty("userPrompt", text);
    body->setProperty("promptVersion", kTimelineGeneratePromptVersion);

    // Required key, allowed empty (the schema's own words: "a caller with nothing to say should
    // say so explicitly rather than have the field quietly go missing").
    juce::String arrangement;
    if (timelineDoc != nullptr && transportService != nullptr && !timelineDoc->isEmpty())
        arrangement = ArrangementContext::summarize(*timelineDoc, audioGraph, transportService->getPositionSnapshot(),
                                                    2000, &transportService->getTempoMap());
    body->setProperty("arrangementContext", arrangement);

    juce::Array<juce::var> paramTargets;
    for (const auto& t : enumerateAutomationTargets()) {
        if (paramTargets.size() >= kMaxRemoteParamTargets)
            break; // server cap — see kMaxRemoteParamTargets' doc comment
        juce::DynamicObject::Ptr target = new juce::DynamicObject();
        target->setProperty("nodeUuid", t.nodeUuid);
        target->setProperty("nodeName", t.nodeName);
        target->setProperty("paramId", t.paramId);
        target->setProperty("min", t.min);
        target->setProperty("max", t.max);
        target->setProperty("default", t.defaultValue);
        paramTargets.add(juce::var(target.get()));
    }
    body->setProperty("paramTargets", paramTargets);

    // One {name, kind, index} per live track, in doc order — index is the track's position in
    // that order, which is exactly how a placeClips/writeLane op addresses it. TimelineDoc's
    // kMaxTracks equals the server's TIMELINE_OPS_MAX_TRACKS (256), so no cap is needed here:
    // a doc that exists cannot describe more tracks than the schema accepts.
    juce::Array<juce::var> availableTracks;
    if (timelineDoc != nullptr) {
        int index = 0;
        for (const auto& track : timelineDoc->getTracks()) {
            if (track.kind == TrackKind::Folder) { // not an authorable kind (the server's contract has no folder);
                ++index;                           // its index stays taken, so every other track keeps its address
                continue;
            }
            juce::DynamicObject::Ptr trackObj = new juce::DynamicObject();
            trackObj->setProperty("name", track.name);
            trackObj->setProperty("kind", track.kind == TrackKind::Midi    ? "midi"
                                          : track.kind == TrackKind::Audio ? "audio"
                                                                           : "automation");
            trackObj->setProperty("index", index++);
            availableTracks.add(juce::var(trackObj.get()));
        }
    }
    body->setProperty("availableTracks", availableTracks);

    return juce::var(body.get());
}

// Trims chatHistory to the system prompt plus the most recent kMaxHistoryTurns pairs, removing
// oldest whole user+assistant pairs so history never starts on an assistant turn.
void AIIntegrationService::trimHistory() {
    if (chatHistory.empty())
        return;

    size_t start = (chatHistory.front().role == "system") ? 1 : 0;
    size_t conversationSize = chatHistory.size() - start;
    size_t maxConversation = static_cast<size_t>(kMaxHistoryTurns) * 2;

    if (conversationSize <= maxConversation)
        return;

    size_t excess = conversationSize - maxConversation;
    size_t pairsToRemove = (excess + 1) / 2; // round up to whole pairs
    size_t messagesToRemove = std::min(pairsToRemove * 2, conversationSize);

    chatHistory.erase(chatHistory.begin() + static_cast<long>(start),
                      chatHistory.begin() + static_cast<long>(start + messagesToRemove));
}

void AIIntegrationService::clearHistory() {
    chatHistory.clear();
    initSystemPrompt();
}

// Same cap as live turns: only the most recent kMaxHistoryTurns pairs survive, so a long restored
// conversation does not blow the request size.
void AIIntegrationService::setHistory(const std::vector<AIProvider::Message>& turns) {
    clearHistory();
    for (const auto& turn : turns)
        if (turn.role != "system")
            chatHistory.push_back(turn);
    trimHistory();
}

// ---- Scoping what a request shows the model --------------------------------------------------------------------
namespace {

void addWithRelatives(const MacroSet& macros, const juce::String& id, std::set<juce::String>& out) {
    for (const auto& ancestor : macros.ancestorChain(id))
        out.insert(ancestor);
    std::vector<juce::String> pending{id};
    while (!pending.empty()) {
        const auto current = pending.back();
        pending.pop_back();
        if (!out.insert(current).second && current != id)
            continue;
        for (const auto& child : macros.childrenOf(current))
            pending.push_back(child);
    }
}

juce::String portShapeText(const MacroPort& port,
                           const std::map<juce::String, juce::AudioProcessorGraph::Node*>& byUuid) {
    if (port.kind == MacroPortKind::Midi)
        return "midi";
    const auto it = byUuid.find(port.nodeUuid);
    auto* processor = it != byUuid.end() ? it->second->getProcessor() : nullptr;
    if (auto* inlet = dynamic_cast<MacroInletModule*>(processor))
        return macroPortShapeToString(inlet->getPortShape());
    if (auto* outlet = dynamic_cast<MacroOutletModule*>(processor))
        return macroPortShapeToString(outlet->getPortShape());
    return "audio";
}

juce::String describeTrack(const Macro& macro, const MacroSet& macros,
                           const std::map<juce::String, juce::AudioProcessorGraph::Node*>& byUuid) {
    int moduleCount = macro.moduleMemberCount();
    for (const auto& uuid : macros.descendantMembers(macro.id))
        moduleCount += macro.hasMember(uuid) ? 0 : 1;
    juce::StringArray ports;
    for (const auto& port : macro.ports)
        ports.add(juce::String(port.isInput ? "in" : "out") + " \"" + port.name + "\" (" + portShapeText(port, byUuid) +
                  ")");
    return "- \"" + macro.name + "\": " + juce::String(moduleCount) + " modules" +
           (ports.isEmpty() ? juce::String() : ", ports: " + ports.joinIntoString(", "));
}

bool touchesHidden(const juce::var& entry, const char* a, const char* b, const std::set<int>& hiddenIds) {
    return hiddenIds.count((int)entry.getProperty(a, -1)) != 0 || hiddenIds.count((int)entry.getProperty(b, -1)) != 0;
}

// "16-91, 95": the ids as ranges, so a project with many hidden modules stays one short line.
juce::String describeIdRanges(const std::set<int>& ids) {
    juce::StringArray parts;
    for (auto it = ids.begin(); it != ids.end();) {
        const int first = *it;
        int last = first;
        for (++it; it != ids.end() && *it == last + 1; ++it)
            last = *it;
        parts.add(last == first ? juce::String(first) : juce::String(first) + "-" + juce::String(last));
    }
    return parts.joinIntoString(", ");
}

// The module kinds the request says in words ("the osc's I added"), whole words only: "oscillate" is not one, and
// "osc's" matches "osc" at the apostrophe. EQ, compressor, gate and "fx" stay out: every channel holds those, so they
// would expand everything.
std::set<ModuleType> moduleKindsNamed(const juce::String& request) {
    static const std::pair<const char*, ModuleType> words[] = {{"osc", ModuleType::Oscillator},
                                                               {"oscs", ModuleType::Oscillator},
                                                               {"oscillator", ModuleType::Oscillator},
                                                               {"oscillators", ModuleType::Oscillator},
                                                               {"osc", ModuleType::Wavetable},
                                                               {"oscs", ModuleType::Wavetable},
                                                               {"oscillator", ModuleType::Wavetable},
                                                               {"oscillators", ModuleType::Wavetable},
                                                               {"filter", ModuleType::Filter},
                                                               {"filters", ModuleType::Filter},
                                                               {"lfo", ModuleType::LFO},
                                                               {"lfos", ModuleType::LFO},
                                                               {"reverb", ModuleType::Reverb},
                                                               {"reverbs", ModuleType::Reverb},
                                                               {"delay", ModuleType::Delay},
                                                               {"delays", ModuleType::Delay},
                                                               {"distortion", ModuleType::Distortion},
                                                               {"distortions", ModuleType::Distortion}};
    std::set<ModuleType> kinds;
    const auto typed = requesttracks::typedWords(request); // a context block naming a module asks for nothing
    for (const auto& [word, kind] : words)
        if (requestNamesSound(typed, word))
            kinds.insert(kind);
    return kinds;
}

} // namespace

// Channel macros only: a loose node and a plain group always stay as they are. A macro is expanded when the request
// names it, when it is the only track of a role the request asks for ("the bass"), when it holds a module kind the
// request says and no track was found by name or role, when a selected node is in it, or when it is an ancestor or
// descendant of one that is.
juce::StringArray AIIntegrationService::collapseTracksForRequest(juce::var& graphJson,
                                                                 const juce::String& request) const {
    lastContextCollapsed_ = false;
    if (scopeMacros_ == nullptr)
        return {};
    const MacroSet& macros = *scopeMacros_;

    std::map<juce::String, juce::AudioProcessorGraph::Node*> byUuid;
    for (auto* node : audioGraph.getNodes())
        byUuid[node->properties["uuid"].toString()] = node;

    std::set<juce::String> expanded;
    const auto soundNames = soundNamesOfMacros(macros); // a chip names a sound as the request listed it
    for (const auto& macro : macros.getAll())
        if (requestNamesSound(request, macro.name) || requestNamesSound(request, soundNames.at(macro.id)))
            addWithRelatives(macros, macro.id, expanded);
    std::vector<requesttracks::Track> tracks;
    for (const auto& macro : macros.getAll())
        if (isChannelMacro(macro, audioGraph))
            tracks.push_back({macro.id, macro.name, macros.ancestorChain(macro.id)});
    for (const auto& id : requesttracks::tracksMeantByRole(request, tracks))
        addWithRelatives(macros, id, expanded);
    // Only with no track found by name or role: in "make the bass osc brighter" the kind points inside Bass.
    if (expanded.empty()) {
        const auto kinds = moduleKindsNamed(request);
        for (const auto& [uuid, node] : byUuid)
            if (const auto* module = dynamic_cast<const ModuleBase*>(node->getProcessor());
                module != nullptr && kinds.count(module->getModuleType()) != 0)
                if (const auto* owner = macros.findByMember(uuid))
                    addWithRelatives(macros, owner->id, expanded);
    }
    if (scopeSelection_)
        for (const auto& id : scopeSelection_())
            if (auto* node = audioGraph.getNodeForId(id))
                if (const auto* owner = macros.findByMember(node->properties["uuid"].toString()))
                    addWithRelatives(macros, owner->id, expanded);

    std::set<juce::String> collapsedIds;
    for (const auto& macro : macros.getAll())
        if (expanded.count(macro.id) == 0 && isChannelMacro(macro, audioGraph))
            collapsedIds.insert(macro.id);
    // A lone track costs little to show, and "it" in a request can only mean that track.
    if (collapsedIds.size() == 1 && std::count_if(macros.getAll().begin(), macros.getAll().end(),
                                                  [&](const auto& m) { return isChannelMacro(m, audioGraph); }) == 1)
        collapsedIds.clear();

    juce::StringArray lines;
    std::set<juce::String> hiddenUuids;
    for (const auto& macro : macros.getAll()) {
        if (collapsedIds.count(macro.id) == 0)
            continue;
        hiddenUuids.insert(macro.members.begin(), macro.members.end());
        const auto below = macros.descendantMembers(macro.id);
        hiddenUuids.insert(below.begin(), below.end());
        const auto chain = macros.ancestorChain(macro.id);
        const bool insideCollapsed =
            std::any_of(chain.begin(), chain.end(), [&](const juce::String& a) { return collapsedIds.count(a) != 0; });
        if (!insideCollapsed)
            lines.add(describeTrack(macro, macros, byUuid));
    }
    if (hiddenUuids.empty())
        return {};

    std::set<int> hiddenIds;
    if (auto* nodes = graphJson.getProperty("nodes", {}).getArray()) {
        for (const auto& node : *nodes)
            if (hiddenUuids.count(node.getProperty("uuid", {}).toString()) != 0)
                hiddenIds.insert((int)node.getProperty("id", -1));
        nodes->removeIf([&](const juce::var& node) { return hiddenIds.count((int)node.getProperty("id", -1)) != 0; });
    }
    if (auto* connections = graphJson.getProperty("connections", {}).getArray())
        connections->removeIf([&](const juce::var& c) { return touchesHidden(c, "src", "dst", hiddenIds); });
    if (auto* modulations = graphJson.getProperty("modulations", {}).getArray())
        modulations->removeIf([&](const juce::var& m) { return touchesHidden(m, "source", "dest", hiddenIds); });

    lastContextCollapsed_ = !hiddenIds.empty();
    // The hidden modules' ids are not in the patch the model reads, so it cannot tell they are taken: a new module
    // given one of them is refused ("Node id 115 already exists in this patch as a ..."). Say which ids to avoid.
    if (!hiddenIds.empty())
        lines.add("Node ids used by the collapsed tracks (a new module must not reuse one): " +
                  describeIdRanges(hiddenIds));
    return lines;
}

juce::String AIIntegrationService::collapsedTracksSection(const juce::StringArray& collapsedLines) {
    if (collapsedLines.isEmpty())
        return {};
    return "Collapsed tracks (their modules and cables are left out of the patch above and cannot be edited from "
           "here; to change one, the user must name the track in the request):\n" +
           collapsedLines.joinIntoString("\n") +
           "\nAnswer with \"mode\": \"merge\" and only what changes; never restate the collapsed tracks.";
}

} // namespace synth
