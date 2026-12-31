// PlanFakeHost.h -- a TimelineOpsHost double for edit-plan tests, shared by the service's own
// edit-plan tests and the chat's edit-plan card tests. Header-only; not registered in CMake.
#pragma once

#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "MacroFace.h"
#include "MacroSet.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineOps.h"
#include "Timeline/TimelineOpsClear.h"
#include <optional>
#include <vector>

namespace synth {

// Builds a track like the app would, minus wiring: the doc track, the instrument, its envelope and
// each insert, each with a uuid. `failOnBuild` makes that build (1-based) fail AFTER leaving a stray node behind,
// breaking the host contract on purpose so the service's backstop is what restores the graph.
class PlanFakeHost : public TimelineOpsHost {
public:
    PlanFakeHost(TimelineDoc& d, juce::AudioProcessorGraph& g)
        : doc(d)
        , graph(g) {}

    std::optional<InstrumentTrackBuildResult> addInstrumentTrack(const juce::String& name, const juce::String& type,
                                                                 bool,
                                                                 const std::vector<InstrumentTrackInsert>& inserts,
                                                                 const juce::var& envelopeParams,
                                                                 const juce::var& instrumentParams) override {
        ++builds;
        if (builds == failOnBuild) {
            graph.addNode(AIStateMapper::createModule("LFO"));
            return std::nullopt;
        }
        if (!doc.addTrack(TrackKind::Midi, name).isValid())
            return std::nullopt;
        InstrumentTrackBuildResult result;
        result.instrumentUuid = add(type, instrumentParams);
        if (!TimelineOps::instrumentOwnsItsEnvelope(type) && !withoutEnvelope)
            result.envelopeUuid = add("ADSR", envelopeParams);
        for (const auto& insert : inserts)
            result.insertUuids.push_back(add(insert.type, insert.params));
        return result;
    }
    bool recordBatch(const std::function<void()>& mutation) override {
        ++batches;
        return undo.recordGraphTimelineAndMacroChange(graph, doc, macros, mutation);
    }
    TimelineDoc* editableTimelineDoc() override { return &doc; }
    juce::var macroSnapshot() const override { return macros.toVar(); }
    bool restoreMacros(const juce::var& snapshot) override { return macros.fromVar(snapshot); }
    bool canSetTempo() const override { return true; }
    bool setTempo(double bpm) override {
        tempos.push_back(bpm);
        return true;
    }

    bool canSetSongKey() const override { return true; }
    bool setSongKey(const MusicalScale& key) override {
        songKeys.push_back(key);
        return true;
    }

    bool canBuildCustomModules() const override { return buildsModules; }
    bool buildCustomModule(const juce::String& name, const std::vector<juce::String>& memberUuids,
                           const MacroFace& face) override {
        ++moduleBuilds;
        if (failModuleBuild)
            return false;
        Macro macro;
        macro.name = name;
        macro.members = memberUuids;
        macro.collapsed = true;
        macro.face = face;
        return macros.add(macro).isNotEmpty();
    }

    bool applyQuickControls(const juce::String& macroId, const juce::String& name,
                            const std::vector<juce::String>& memberUuids, const MacroFace& face) override {
        ++quickControlApplies;
        if (failQuickControls)
            return false;
        if (macroId.isEmpty()) {
            Macro macro;
            macro.name = name;
            macro.members = memberUuids;
            macro.collapsed = true;
            macro.face = face;
            return macros.add(macro).isNotEmpty();
        }
        macros.setFace(macroId, MacroFaceRef(face));
        macros.find(macroId)->collapsed = true;
        return true;
    }

    bool applyMacroHeader(const juce::String& macroId, const std::vector<juce::String>& memberUuids,
                          const MacroFaceHeader& header) override {
        const auto* macro = macroId.isNotEmpty()  ? macros.find(macroId)
                            : memberUuids.empty() ? nullptr
                                                  : macros.findByMember(memberUuids.front());
        if (macro == nullptr || failMacroHeader)
            return false;
        const auto id = macro->id;
        auto face = macro->face ? *macro->face : MacroFace();
        face.header = header;
        macros.setFace(id, MacroFaceRef(face));
        return true;
    }

    bool canDuplicateTracks() const override { return duplicatesTracks; }
    bool duplicateTrackSound(TrackId source, const juce::String& name) override {
        ++duplicates;
        const auto copy = doc.duplicateTrack(source, name, 0xff808080, {});
        return copy.isValid() && emptyCopiedTrack(doc, copy);
    }

    std::vector<MusicalScale> songKeys; // every setSongKey the plan applied, in order
    std::vector<double> tempos;         // every setTempo the plan applied, in order
    TimelineDoc& doc;
    juce::AudioProcessorGraph& graph;
    AppUndoManager undo;
    MacroSet macros;
    int builds = 0, batches = 0, failOnBuild = 0;
    bool buildsModules = false, failModuleBuild = false; // custom modules: offered at all, and whether a build fails
    int moduleBuilds = 0;
    int quickControlApplies = 0;
    bool failQuickControls = false;
    bool failMacroHeader = false;
    bool duplicatesTracks = false; // a second track with the same sound: offered at all
    int duplicates = 0;
    bool withoutEnvelope = false; // builds report no envelope node, as a host that could not make one would

private:
    juce::String add(const juce::String& type, const juce::var& params) {
        auto processor = AIStateMapper::createModule(type);
        if (auto* p = params.getDynamicObject())
            AIStateMapper::applyUntrustedParams(processor.get(), p);
        return AIStateMapper::ensureNodeUuid(graph.addNode(std::move(processor)).get());
    }
};

} // namespace synth
