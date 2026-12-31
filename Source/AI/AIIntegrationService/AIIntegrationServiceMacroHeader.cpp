// Concern: the edit plan's "macroHeader" key, from the plan to a custom module's card (docs/ai/card-header.md), with
// the knobs a "quickControls" key of the same plan puts on that card.
#include "AI/MacroHeaderEdit.h"
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/QuickControls.h"
#include "AIIntegrationService.h"
#include "AIIntegrationServiceInternal.h"
#include "MacroSet.h"

namespace synth {

namespace {

ProjectEditResult refused(const juce::String& message) {
    ProjectEditResult result;
    result.ok = false;
    result.message = message;
    return result;
}

constexpr const char* kCannot = "This build cannot change a card header from here.";

} // namespace

ProjectEditResult AIIntegrationService::previewMacroHeader(const juce::var& root,
                                                           const planrevert::PlanSnapshot* asOf) const {
    if (timelineOpsHost == nullptr || !timelineOpsHost->canBuildCustomModules())
        return refused(kCannot);
    MacroHeaderRequest request;
    if (const auto error = readMacroHeader(root, request); error.isNotEmpty())
        return refused(error);

    MacroSet macros;
    if (const auto saved = asOf != nullptr ? asOf->macros : timelineOpsHost->macroSnapshot(); !saved.isVoid())
        macros.fromVar(saved);
    juce::AudioProcessorGraph earlier;
    if (asOf != nullptr)
        AIStateMapper::applyJSONToGraph(asOf->graph, earlier, /*clearExisting=*/true, /*trusted=*/true);
    auto& graph = asOf != nullptr ? earlier : audioGraph;

    ProjectEditResult result;
    ResolvedQuickControls knobs;
    const bool withKnobs = QuickControlsRequest::isIn(root);
    if (withKnobs) {
        result = previewQuickControls(root, asOf);
        if (!result.ok)
            return result;
        QuickControlsRequest quick;
        readQuickControls(root, quick);
        if (const auto error = resolveQuickControls(quick, graph, macros, knobs); error.isNotEmpty())
            return refused(error);
    }
    ResolvedMacroHeader header;
    if (const auto error = resolveMacroHeader(request, graph, macros, withKnobs ? &knobs : nullptr, header);
        error.isNotEmpty())
        return refused(error);

    const bool knobsChange = withKnobs && !result.changesNothing;
    result.merge = true;
    result.playedPlan = root;
    result.changesNothing = !knobsChange && header.rows.empty();
    if (!knobsChange) {
        result.intro = header.rows.empty() ? juce::String() : "Here is the header you asked for.";
        result.previewText = describeMacroHeader(header);
        result.previewLines.clear();
        result.previewLines.add(result.previewText);
    }
    for (const auto& [what, on] : header.rows)
        result.changeRows.push_back({what, on, {}, {}, songsteps::StepKind::settings, planplace::Effect::changed});
    return result;
}

// Checked again against the project as it is now, then one recordBatch. A header alone glides as a pick in the header
// panel does; with knobs it runs inside the bracket their fold needs.
ProjectEditResult AIIntegrationService::applyMacroHeader(const juce::var& root) {
    if (timelineOpsHost == nullptr || timelineOpsHost->editableTimelineDoc() == nullptr)
        return refused(kCannot);
    auto result = previewMacroHeader(root, nullptr);
    if (!result.ok || result.changesNothing)
        return result;
    MacroHeaderRequest request;
    readMacroHeader(root, request);
    MacroSet macros;
    macros.fromVar(timelineOpsHost->macroSnapshot());
    ResolvedQuickControls knobs;
    const bool withKnobs = QuickControlsRequest::isIn(root);
    if (withKnobs) {
        QuickControlsRequest quick;
        readQuickControls(root, quick);
        if (const auto error = resolveQuickControls(quick, audioGraph, macros, knobs); error.isNotEmpty())
            return refused(error);
    }
    ResolvedMacroHeader header;
    if (const auto error = resolveMacroHeader(request, audioGraph, macros, withKnobs ? &knobs : nullptr, header);
        error.isNotEmpty())
        return refused(error);
    const bool placesKnobs = withKnobs && !knobs.rows.empty();

    const auto liveBefore = capturePlanSnapshot();
    bool ok = true, pushed = false;
    const auto batch = [&] {
        pushed = timelineOpsHost->recordBatch([&] {
            if (placesKnobs)
                ok = timelineOpsHost->applyQuickControls(knobs.macroId, knobs.sound, knobs.memberUuids, knobs.face);
            if (ok && !header.rows.empty())
                ok = timelineOpsHost->applyMacroHeader(header.macroId, header.memberUuids, header.header);
        });
    };
    if (placesKnobs) {
        const juce::WeakReference<AIIntegrationService> weakThis(this);
        runWithRestoreMotion(/*nodesComeBack=*/false, [&] {
            listeners.call([](Listener& l) { l.aiRestoreAboutToStart(); });
            batch();
            if (auto* self = weakThis.get())
                self->listeners.call([](Listener& l) { l.aiPatchApplied(); });
        });
    } else {
        batch();
    }
    juce::Logger::writeToLog(juce::String("applyMacroHeader ") + (ok ? "applied" : "failed"));
    if (!ok)
        return refused("The header could not be set, so nothing was applied.");
    if (pushed && liveBefore.has_value()) {
        result.liveBefore = std::make_shared<const planrevert::PlanSnapshot>(*liveBefore);
        if (const auto liveAfter = capturePlanSnapshot(); liveAfter.has_value()) {
            result.liveAfter = std::make_shared<const planrevert::PlanSnapshot>(*liveAfter);
            timelineOpsHost->noteAppliedGraph(result.liveAfter->graph);
        }
    }
    result.message = "Applied as one undo step.";
    return result;
}

} // namespace synth
