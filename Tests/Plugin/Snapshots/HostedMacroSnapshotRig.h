// The hosted plugin of HostedSnapshotRig.h alone in a macro, whose snapshots move it.
#pragma once

#include "AppUndoManager.h"
#include "HostedSnapshotRig.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace hosted_snapshot_test {

/** Noise -> the plugin -> Audio Output, the plugin alone in a macro, and an LFO that feeds nothing yet. */
struct MacroPluginRig : Rig {
    synth::MacroSet macros;
    synth::TimelineDoc doc;
    AppUndoManager undo;

    explicit MacroPluginRig(const juce::String& ownSnapshots = {}, bool wait = true)
        : Rig(patch(false, ownSnapshots), specs(), wait) {
        synth::Macro macro;
        macro.id = "macro";
        macro.name = "Macro";
        macro.collapsed = true;
        macro.members = {kPluginUuid};
        macros.add(macro);
        engine.publishTimeline(doc);
    }

    juce::AudioProcessorGraph& graph() { return engine.getGraph(); }
    juce::AudioProcessorGraph::Node* mapNode() { return synth::macroSnapshotsNode(graph(), macros, "macro"); }
    synth::ModuleSnapshots& map() { return *synth::snapshotsOf(mapNode()->getProcessor()); }
    HostedSnapshots& share() { return *snapshots().share()->hosted(); }
    float mapStored(int s, const juce::String& id) {
        const auto& members = map().list()[(size_t)s].members;
        const auto held = members.find(kPluginUuid);
        const auto* value = held != members.end() ? held->second.plugin.find(id) : nullptr;
        return value != nullptr ? *value : -1.0f;
    }
    void mapRing(float x) { findParameterByID(mapNode()->getProcessor(), "snapX")->setValueNotifyingHost(x); }

    bool edit(const std::function<void()>& change) {
        const bool pushed = undo.recordGraphTimelineAndMacroChange(graph(), doc, macros, change);
        engine.publishTimeline(doc);
        return pushed;
    }
    bool step(bool redo) {
        const bool moved = redo ? undo.redo() : undo.undo();
        engine.publishTimeline(doc);
        return moved;
    }
    void save(const juce::String& name, float x) {
        EXPECT_TRUE(edit([&] {
            auto& list = *synth::snapshotsOf(synth::addMacroSnapshotsNode(graph(), macros, "macro")->getProcessor());
            auto next = list.list();
            next.push_back(list.capture(name));
            next.back().position = {x, 0.5f, 0.5f};
            list.setList(std::move(next));
        }));
    }
    /** Dark on the left, Bright on the right; the resonance is the same in both. */
    void saveTwo() {
        turn(kCutoff, 0.125f);
        save("Dark", 0.0f);
        turn(kCutoff, 0.875f);
        turn(kDrive, 0.75f);
        save("Bright", 1.0f);
        mapRing(0.5f);
    }
    void modulate() {
        EXPECT_TRUE(edit([&] {
            const auto lfo = graph().addNode(synth::AIStateMapper::createModule("LFO"));
            const auto atten = graph().addNode(synth::AIStateMapper::createModule("Attenuverter"));
            auto* mode = findParameterByID(lfo->getProcessor(), "mode");
            mode->setValueNotifyingHost(0.0f);
            auto* rate = findParameterByID(lfo->getProcessor(), "rateHz");
            rate->setValueNotifyingHost(rate->convertTo0to1(3.0f));
            findParameterByID(atten->getProcessor(), "amount")->setValueNotifyingHost(0.8f);
            EXPECT_TRUE(graph().addConnection({{lfo->nodeID, 0}, {atten->nodeID, 0}}));
            EXPECT_TRUE(graph().addConnection({{atten->nodeID, 0}, {mapNode()->nodeID, 0}}));
        }));
    }
    /** A saved project of this kind, opened in here. */
    void open(const juce::var& saved, const juce::var& savedMacros) {
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(saved, graph(), true, true));
        macros.fromVar(savedMacros);
        engine.publishTimeline(doc);
        waitForPlugin();
    }
    juce::String mapText() { return juce::JSON::toString(map().toVar()); }
};

} // namespace hosted_snapshot_test
