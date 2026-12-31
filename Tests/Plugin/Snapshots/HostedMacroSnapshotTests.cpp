// A hosted plugin inside a macro that has snapshots: the macro's map moves the plugin's own parameters.
#include "../../Modules/Filter/AllocationCounter.h"
#include "AppUndoManager.h"
#include "HostedSnapshotRig.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <set>

using namespace hosted_snapshot_test;

namespace {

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
    juce::String mapText() { return juce::JSON::toString(map().toVar()); }
};

} // namespace

TEST(HostedMacroSnapshotTest, TheMacrosRingMovesThePlugin) {
    MacroPluginRig rig;
    rig.saveTwo();
    EXPECT_EQ(rig.share().differing(), (std::vector<juce::String>{"cutoff", "legacy:3"}));
    EXPECT_EQ(rig.mapStored(0, "reso"), -1.0f) << "what is the same in both stays the plugin's own";
    EXPECT_EQ(rig.mapStored(0, "cutoff"), 0.125f);
    EXPECT_EQ(rig.mapStored(1, "cutoff"), 0.875f);
    rig.mapRing(0.0f);
    rig.render(200); // past the wait after the last turn, and the glide back
    EXPECT_NEAR(rig.live(kCutoff), 0.125f, kFloor);
    EXPECT_NEAR(rig.live(kDrive), 0.4f, kFloor);
    rig.mapRing(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, kFloor);
    EXPECT_NEAR(rig.live(kDrive), 0.75f, kFloor);
    EXPECT_NEAR(synth::restingValueOf(rig.param(kCutoff)), 0.875f, kFloor);
    EXPECT_EQ(rig.live(kReso), 0.5f);

    rig.map().setKeptOut({synth::MacroSnapshots::keptOutId(kPluginUuid, "cutoff")});
    rig.mapRing(0.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, kFloor) << "kept out: it stays where it rested";
    EXPECT_NEAR(rig.live(kDrive), 0.4f, kFloor);
}

TEST(HostedMacroSnapshotTest, CapturesUnderAPlayingLfoAreOneText) {
    MacroPluginRig rig;
    rig.saveTwo();
    rig.modulate();
    std::set<juce::String> texts;
    std::set<float> heard;
    for (int k = 0; k < 50; ++k) {
        rig.render();
        heard.insert(rig.live(kCutoff));
        texts.insert(rig.mapText());
    }
    EXPECT_GT(heard.size(), 25u);
    EXPECT_EQ(texts.size(), 1u);
    // An undo record that changes nothing pushes nothing, although the plugin's state never reads the same twice.
    EXPECT_FALSE(rig.edit([] {}));
    rig.render(3);
    EXPECT_FALSE(rig.edit([] {}));
}

TEST(HostedMacroSnapshotTest, EachStepUndoesAndRedoesExactly) {
    MacroPluginRig rig;
    rig.turn(kCutoff, 0.125f);
    rig.save("Dark", 0.0f);
    const auto first = rig.mapText();
    rig.turn(kCutoff, 0.875f);
    const auto one = rig.mapText(); // a lone snapshot stores what differs from the plugin, so after the edit
    rig.save("Bright", 1.0f);
    const auto two = rig.mapText();
    ASSERT_TRUE(rig.edit([&] { synth::removeMacroSnapshots(rig.graph(), rig.doc, rig.macros, "macro"); }));
    EXPECT_EQ(rig.mapNode(), nullptr);
    rig.render(4);
    const float resting = rig.live(kCutoff);

    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.mapText(), two);
    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.mapText(), one);
    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.mapNode(), nullptr);
    ASSERT_TRUE(rig.step(true));
    EXPECT_EQ(rig.mapText(), first);
    ASSERT_TRUE(rig.step(true));
    EXPECT_EQ(rig.mapText(), two);
    ASSERT_TRUE(rig.step(true));
    EXPECT_EQ(rig.mapNode(), nullptr);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), resting, 1e-6f);
}

TEST(HostedMacroSnapshotTest, AWindowEditGoesToTheMacroAndOutlivesAnotherStepsUndo) {
    MacroPluginRig rig;
    rig.saveTwo();
    rig.map().setSelected(1);
    ASSERT_TRUE(rig.edit([&] { rig.macros.find("macro")->name = "Renamed"; }));
    rig.turn(kCutoff, 0.6f);
    rig.turn(kReso, 0.9f);
    EXPECT_NEAR(rig.mapStored(1, "cutoff"), 0.6f, 1e-6f);
    EXPECT_NEAR(rig.mapStored(1, "reso"), 0.9f, 1e-6f) << "a first edit makes it differ";
    EXPECT_NEAR(rig.mapStored(0, "reso"), 0.5f, 1e-6f);
    ASSERT_TRUE(rig.step(false));
    EXPECT_NEAR(rig.mapStored(1, "cutoff"), 0.6f, 1e-6f);
    EXPECT_NEAR(rig.mapStored(1, "reso"), 0.9f, 1e-6f);
    rig.mapRing(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kReso), 0.9f, kFloor);
}

TEST(HostedMacroSnapshotTest, ItsOwnSnapshotsComeFirstAndTheMacroMovesTheirRing) {
    MacroPluginRig rig(snapshotsJson());
    rig.ring(0.0f);
    rig.save("Left", 0.0f);
    rig.ring(1.0f);
    rig.save("Right", 1.0f);
    EXPECT_EQ(rig.mapStored(0, "cutoff"), -1.0f) << "the plugin's own snapshots hold it";
    EXPECT_TRUE(rig.share().differing().empty());
    rig.mapRing(0.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.125f, 1e-3f);
    rig.mapRing(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, 1e-3f);

    // Its own go: the macro takes the plugin over where it rests, and a knob edit is the macro's from then on.
    ASSERT_TRUE(rig.edit([&] { rig.snapshots().setList({}); }));
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, 1e-3f);
    rig.map().setSelected(0);
    rig.turn(kCutoff, 0.2f);
    EXPECT_NEAR(rig.mapStored(0, "cutoff"), 0.2f, 1e-6f);
    rig.mapRing(0.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.2f, 1e-3f);
    ASSERT_TRUE(rig.step(false));
    rig.mapRing(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, 1e-3f) << "its own are back";
    EXPECT_EQ(rig.hosted().differing().size(), 3u);
}

// One stored setting of the card's own moves nothing, and nothing the macro does may leak into it.
TEST(HostedMacroSnapshotTest, ALoneSnapshotOfTheCardIsLeftAlone) {
    MacroPluginRig rig;
    rig.turn(kCutoff, 0.3f);
    ASSERT_TRUE(rig.edit([&] { rig.snapshots().setList({rig.snapshots().capture("Mine")}); }));
    rig.saveTwo();
    rig.modulate();
    std::set<juce::String> texts;
    for (int k = 0; k < 30; ++k) {
        rig.render();
        texts.insert(rig.snapshotText());
    }
    EXPECT_EQ(texts.size(), 1u);
    EXPECT_NEAR(rig.stored(0, "cutoff"), 0.3f, 1e-6f);
    EXPECT_NEAR(rig.stored(0, "legacy:3"), 0.4f, 1e-6f);
}

TEST(HostedMacroSnapshotTest, AReopenedProjectBindsWhenThePluginArrives) {
    juce::var saved, macros;
    juce::String text;
    {
        MacroPluginRig rig;
        rig.saveTwo();
        rig.modulate();
        rig.render(20);
        saved = rig.json();
        macros = rig.macros.toVar();
        text = rig.mapText();
    }
    MacroPluginRig rig({}, /*wait*/ false);
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(saved, rig.graph(), true, true));
    rig.macros.fromVar(macros);
    rig.engine.publishTimeline(rig.doc);
    ASSERT_NE(rig.mapNode(), nullptr);
    EXPECT_EQ(rig.mapText(), text) << "before the plugin is there";
    rig.waitForPlugin();
    EXPECT_EQ(rig.mapText(), text);
    std::set<float> heard;
    for (int k = 0; k < 40; ++k) {
        rig.render();
        heard.insert(rig.live(kCutoff));
    }
    EXPECT_GT(heard.size(), 20u);
}

TEST(HostedMacroSnapshotTest, OneSnapshotReopenedStillKnowsItsValues) {
    juce::var saved, macros;
    {
        MacroPluginRig rig;
        rig.turn(kCutoff, 0.125f);
        rig.save("Dark", 0.0f);
        rig.turn(kDrive, 0.7f);
        saved = rig.json();
        macros = rig.macros.toVar();
    }
    MacroPluginRig rig({}, /*wait*/ false);
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(saved, rig.graph(), true, true));
    rig.macros.fromVar(macros);
    rig.engine.publishTimeline(rig.doc);
    rig.waitForPlugin();
    rig.turn(kCutoff, 0.875f);
    rig.save("Bright", 1.0f);
    EXPECT_NEAR(rig.mapStored(0, "cutoff"), 0.125f, 1e-6f);
    EXPECT_NEAR(rig.mapStored(1, "cutoff"), 0.875f, 1e-6f);
    EXPECT_NEAR(rig.mapStored(0, "legacy:3"), 0.4f, 1e-6f);
    EXPECT_NEAR(rig.mapStored(1, "legacy:3"), 0.7f, 1e-6f);
}

TEST(HostedMacroSnapshotTest, UnloadingThePluginLeavesNothingBehind) {
    MacroPluginRig rig;
    rig.saveTwo();
    rig.modulate();
    rig.render(8);
    rig.module().unloadPlugin();
    rig.render(8);
    EXPECT_EQ(rig.mapStored(0, "cutoff"), -1.0f) << "another plugin must not get them";
    EXPECT_EQ(rig.map().list().size(), 2u);
}

TEST(HostedMacroSnapshotTest, TheMacrosBlendNeverAllocatesOnTheAudioThread) {
    MacroPluginRig rig;
    rig.saveTwo();
    rig.render(4);
    auto& module = rig.module();
    juce::AudioBuffer<float> buffer(juce::jmax(module.getTotalNumInputChannels(), module.getTotalNumOutputChannels()),
                                    kBlock);
    juce::MidiBuffer midi;
    buffer.clear();
    module.processBlock(buffer, midi);
    for (int k = 0; k < 8; ++k) {
        rig.map().macro()->ring().set({(float)k / 8.0f, 0.5f, 0.5f}, false);
        if (k == 6)
            rig.map().setList({}); // a table to adopt and parameters to let go of
        const synth::test::AllocationScope scope;
        module.processBlock(buffer, midi);
        EXPECT_EQ(scope.count(), 0) << k;
    }
}
