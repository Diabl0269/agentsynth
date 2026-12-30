// Concern: the edit plan's "quickControls" key, from the "sounds" a request lists to the card the app makes
// (docs/ai/quick-controls.md).
#include "AI/PlanRevert/PlanRevert.h"
#include "AI/ProjectSounds.h"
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

} // namespace

// Void (the field is left out) for a project without a sound, or a build that keeps no macros to tell them apart by.
juce::var AIIntegrationService::projectSoundsVar(const juce::String& request) const {
    if (scopeMacros_ == nullptr)
        return {};
    const auto selected = scopeSelection_ ? scopeSelection_() : std::vector<juce::AudioProcessorGraph::NodeID>{};
    const auto sounds = listProjectSounds(audioGraph, *scopeMacros_, selected, request);
    return sounds.empty() ? juce::var() : projectSoundsToVar(sounds, audioGraph, *scopeMacros_);
}

juce::StringArray AIIntegrationService::projectSoundNames(const juce::String& request) const {
    juce::StringArray names;
    if (scopeMacros_ != nullptr)
        for (const auto& sound : listProjectSounds(audioGraph, *scopeMacros_, {}, request))
            names.add(sound.name);
    return names;
}

// Read-only on the live project: nothing is copied, because nothing but the names in the request is checked. `asOf`
// checks them against an earlier snapshot instead, so "fitted then, refused now" means an edit in between is the cause.
ProjectEditResult AIIntegrationService::previewQuickControls(const juce::var& root,
                                                             const planrevert::PlanSnapshot* asOf) const {
    if (timelineOpsHost == nullptr || !timelineOpsHost->canBuildCustomModules())
        return refused("This build cannot put controls on a card from here.");
    QuickControlsRequest request;
    if (const auto error = readQuickControls(root, request); error.isNotEmpty())
        return refused(error);

    MacroSet macros;
    if (const auto saved = asOf != nullptr ? asOf->macros : timelineOpsHost->macroSnapshot(); !saved.isVoid())
        macros.fromVar(saved);
    juce::AudioProcessorGraph earlier;
    if (asOf != nullptr)
        AIStateMapper::applyJSONToGraph(asOf->graph, earlier, /*clearExisting=*/true, /*trusted=*/true);
    ResolvedQuickControls resolved;
    if (const auto error = resolveQuickControls(request, asOf != nullptr ? earlier : audioGraph, macros, resolved);
        error.isNotEmpty())
        return refused(error);

    ProjectEditResult result;
    result.merge = true;
    result.playedPlan = root;
    result.changesNothing = resolved.rows.empty();
    result.intro = introduceQuickControls(resolved);
    result.previewText = describeQuickControls(resolved);
    result.previewLines.add(result.previewText);
    for (const auto& row : resolved.rows)
        result.changeRows.push_back(
            {row.control, row.source, {}, {}, songsteps::StepKind::settings, planplace::Effect::added});
    return result;
}

// Checked again against the project as it is now, then one recordBatch: grouping, fold and front are one undo step.
// aiRestoreAboutToStart rather than aiPatchAboutToApply: no module leaves, so every card stays the same component and
// travels into the folded one. The graph changes only by the ports a grouping puts on crossing cables.
ProjectEditResult AIIntegrationService::applyQuickControls(const juce::var& root) {
    if (timelineOpsHost == nullptr || timelineOpsHost->editableTimelineDoc() == nullptr)
        return refused("This build cannot put controls on a card from here.");
    auto result = previewQuickControls(root, nullptr);
    if (!result.ok || result.changesNothing)
        return result;
    QuickControlsRequest request;
    ResolvedQuickControls resolved;
    MacroSet macros;
    macros.fromVar(timelineOpsHost->macroSnapshot());
    readQuickControls(root, request);
    if (const auto error = resolveQuickControls(request, audioGraph, macros, resolved); error.isNotEmpty())
        return refused(error);

    const auto liveBefore = capturePlanSnapshot();
    bool ok = false, pushed = false;
    const juce::WeakReference<AIIntegrationService> weakThis(this);
    runWithRestoreMotion(/*nodesComeBack=*/false, [&] {
        listeners.call([](Listener& l) { l.aiRestoreAboutToStart(); });
        pushed = timelineOpsHost->recordBatch([&] {
            ok = timelineOpsHost->applyQuickControls(resolved.macroId, resolved.sound, resolved.memberUuids,
                                                     resolved.face);
        });
        if (auto* self = weakThis.get())
            self->listeners.call([](Listener& l) { l.aiPatchApplied(); });
    });
    juce::Logger::writeToLog(juce::String("applyQuickControls ") + (ok ? "applied" : "failed"));
    if (!ok)
        return refused("The controls could not be put on the card, so nothing was applied.");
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
