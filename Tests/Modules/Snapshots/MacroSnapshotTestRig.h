// Two strips side by side in one macro: Oscillator -> Filter -> left, Oscillator -> Distortion -> right. The macro's
// two snapshots are made the way the app makes them, and an LFO can sit on their ring.
#pragma once

#include "AppUndoManager.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "SnapshotTestRig.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

namespace snapshot_test {

inline juce::var macroPatch(const juce::String& extraNodes = {}, const juce::String& extraCables = {}) {
    return juce::JSON::parse(R"({"nodes": [
        {"id": 1, "type": "Audio Output", "uuid": "out"},
        {"id": 2, "type": "Oscillator", "uuid": "osc-a", "params": {"waveform": 2}},
        {"id": 3, "type": "Filter", "uuid": "filter", "params": {"cutoff": 300.0, "resonance": 0.1}},
        {"id": 4, "type": "Oscillator", "uuid": "osc-b", "params": {"waveform": 2, "octave": -1}},
        {"id": 5, "type": "Distortion", "uuid": "dist", "params": {"drive": 1.0, "mix": 0.0}},
        {"id": 6, "type": "LFO", "uuid": "lfo", "params": {"mode": false, "rateHz": 3.0}})" +
                             extraNodes + R"(],
        "connections": [{"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}, {"src": 3, "srcPort": 0, "dst": 1, "dstPort": 0},
            {"src": 4, "srcPort": 0, "dst": 5, "dstPort": 0}, {"src": 5, "srcPort": 0, "dst": 1, "dstPort": 1})" +
                             extraCables + "]}");
}

struct MacroRig : Rig {
    synth::MacroSet macros;
    synth::TimelineDoc doc;
    AppUndoManager undo;

    explicit MacroRig(const juce::var& patch = macroPatch(), std::vector<juce::String> members = {"filter", "dist"})
        : Rig(patch) {
        group("macro", std::move(members));
        engine.publishTimeline(doc);
    }

    juce::AudioProcessorGraph& graph() { return engine.getGraph(); }
    void group(const juce::String& id, std::vector<juce::String> members, const juce::String& parent = {}) {
        synth::Macro macro;
        macro.id = id;
        macro.name = id;
        macro.collapsed = true;
        macro.members = std::move(members);
        macro.parentId = parent;
        macros.add(macro);
    }

    juce::RangedAudioParameter& knob(const char* uuid, const juce::String& id) {
        return *findParameterByID(node(uuid)->getProcessor(), id);
    }
    void turn(const char* uuid, const juce::String& id, float normalised) {
        auto& param = knob(uuid, id);
        param.beginChangeGesture();
        param.setValueNotifyingHost(normalised);
        param.endChangeGesture();
    }
    juce::AudioProcessorGraph::Node* mapNode(const juce::String& macroId = "macro") {
        return synth::macroSnapshotsNode(graph(), macros, macroId);
    }
    synth::ModuleSnapshots& map(const juce::String& macroId = "macro") {
        return *synth::snapshotsOf(mapNode(macroId)->getProcessor());
    }
    juce::RangedAudioParameter& ring(const char* id = "snapX", const juce::String& macroId = "macro") {
        return *findParameterByID(mapNode(macroId)->getProcessor(), id);
    }

    /** One undo step, as every edit of the app: the engine hears of the new nodes afterwards. */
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

    /** The macro as it is now, at `x`. */
    void save(const juce::String& name, float x, const juce::String& macroId = "macro") {
        EXPECT_TRUE(edit([&] {
            auto* node = synth::addMacroSnapshotsNode(graph(), macros, macroId);
            auto& snapshots = *synth::snapshotsOf(node->getProcessor());
            auto list = snapshots.list();
            list.push_back(snapshots.capture(name));
            list.back().position = {x, 0.5f, 0.5f};
            snapshots.setList(std::move(list));
        }));
    }
    /** "Closed" on the left: a dark Filter and a clean Distortion; "Open" on the right: both far away from it. */
    void saveTwo() {
        save("Closed", 0.0f);
        turn("filter", "cutoff", 0.9f);
        turn("filter", "resonance", 0.7f);
        turn("dist", "drive", 0.8f);
        turn("dist", "mix", 1.0f);
        save("Open", 1.0f);
    }
    /** `from` through an attenuverter into the ring's Snap X. */
    void modulate(const char* from = "lfo", const juce::String& macroId = "macro") {
        EXPECT_TRUE(edit([&] {
            const auto atten = graph().addNode(synth::AIStateMapper::createModule("Attenuverter"));
            findParameterByID(atten->getProcessor(), "amount")->setValueNotifyingHost(0.8f);
            EXPECT_TRUE(graph().addConnection({{node(from)->nodeID, 0}, {atten->nodeID, 0}}));
            EXPECT_TRUE(graph().addConnection({{atten->nodeID, 0}, {mapNode(macroId)->nodeID, 0}}));
        }));
    }
    /** What is stored: the graph and the macros, without the timeline. */
    juce::String saved() { return json() + juce::JSON::toString(macros.toVar()); }
};

} // namespace snapshot_test
