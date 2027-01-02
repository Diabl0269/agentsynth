// Who is on a macro's map: modules that join, leave, are deleted or have snapshots of their own, macros in macros, and
// what goes when the macro does. Each change is one undo step.
#include "MacroSnapshotTestRig.h"
#include "MidiRemote/RemoteModel.h"
#include "Modules/Snapshots/RestingValue.h"

using namespace snapshot_test;

namespace {

float value(const synth::ModuleSnapshots& map, int snapshot, const juce::String& uuid, const juce::String& id) {
    const auto& members = map.list()[(size_t)snapshot].members;
    const auto held = members.find(uuid);
    const auto* found = held != members.end() ? held->second.values.find(id) : nullptr;
    return found != nullptr ? *found : -1.0f;
}

// Undo brings back the text from before `change`, redo the one after it, and both hold while it plays.
void expectOneStep(MacroRig& rig, const std::function<void()>& change) {
    const auto before = rig.saved();
    ASSERT_TRUE(rig.edit(change));
    const auto after = rig.saved();
    for (int round = 0; round < 2; ++round) {
        ASSERT_TRUE(rig.step(false));
        rig.driver->renderBlocks(20);
        EXPECT_EQ(rig.saved(), before);
        ASSERT_TRUE(rig.step(true));
        rig.driver->renderBlocks(20);
        EXPECT_EQ(rig.saved(), after);
    }
}

} // namespace

TEST(MacroSnapshotMembersTest, AModuleThatJoinsRestsWhereItIsUntilItIsEdited) {
    MacroRig rig(macroPatch(), {"filter"});
    rig.saveTwo();
    rig.turn("dist", "mix", 0.3f);
    expectOneStep(rig, [&] { rig.macros.addMember("macro", "dist"); });
    EXPECT_NEAR(value(rig.map(), 0, "dist", "mix"), 0.3f, 1e-6f);
    EXPECT_NEAR(value(rig.map(), 1, "dist", "mix"), 0.3f, 1e-6f);
    rig.ring().setValueNotifyingHost(1.0f);
    rig.turn("dist", "mix", 0.9f); // goes into "Open", the nearest
    EXPECT_NEAR(value(rig.map(), 0, "dist", "mix"), 0.3f, 1e-6f);
    EXPECT_NEAR(value(rig.map(), 1, "dist", "mix"), 0.9f, 1e-6f);
    for (const float x : {0.0f, 1.0f}) {
        rig.ring().setValueNotifyingHost(x);
        rig.driver->renderBlocks(200);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), x > 0.5f ? 0.9f : 0.3f, 1e-4f);
    }
}

TEST(MacroSnapshotMembersTest, AModuleThatLeavesKeepsTheKnobsItRestedAt) {
    MacroRig rig;
    rig.saveTwo();
    rig.ring().setValueNotifyingHost(0.5f);
    rig.driver->renderBlocks(200);
    const float rest = synth::restingValueOf(rig.knob("dist", "mix"));
    expectOneStep(rig, [&] { rig.macros.removeMemberEverywhere("dist"); });
    EXPECT_EQ(rig.map().list()[0].members.count("dist"), 0u);
    rig.ring().setValueNotifyingHost(1.0f);
    rig.driver->renderBlocks(200);
    EXPECT_NEAR(rig.knob("dist", "mix").getValue(), rest, 1e-6f);
    EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(), 0.9f, 1e-4f);
}

TEST(MacroSnapshotMembersTest, ADeletedModuleComesBackWithItsValues) {
    MacroRig rig;
    rig.saveTwo();
    const float open = value(rig.map(), 1, "dist", "drive");
    expectOneStep(rig, [&] {
        rig.graph().removeNode(rig.node("dist")->nodeID);
        rig.macros.retainOnly({"filter"});
    });
    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(value(rig.map(), 1, "dist", "drive"), open);
    rig.ring().setValueNotifyingHost(1.0f);
    rig.driver->renderBlocks(200);
    EXPECT_NEAR(rig.knob("dist", "mix").getValue(), 1.0f, 1e-4f) << "the module that came back is on the map again";
}

// "Replace with..." has its own undo record, with the MIDI Remote document in it.
TEST(MacroSnapshotMembersTest, AReplacedModulesPlaceGoesToTheNewOne) {
    MacroRig rig;
    rig.saveTwo();
    synth::MidiRemoteProjectDoc remote;
    const auto before = rig.saved();
    ASSERT_TRUE(rig.undo.recordGraphAndMidiRemoteChange(
        rig.graph(), remote,
        [&] {
            rig.graph().removeNode(rig.node("dist")->nodeID);
            const auto added = rig.graph().addNode(synth::AIStateMapper::createModule("Filter"));
            added->properties.set("uuid", "second");
            rig.macros.removeMemberEverywhere("dist");
            rig.macros.addMember("macro", "second");
        },
        {}, &rig.macros));
    rig.engine.publishTimeline(rig.doc);
    EXPECT_EQ(rig.map().list()[1].members.count("dist"), 0u);
    EXPECT_NEAR(value(rig.map(), 1, "second", "cutoff"), rig.knob("second", "cutoff").getValue(), 1e-6f);
    const auto after = rig.saved();
    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.saved(), before);
    ASSERT_TRUE(rig.step(true));
    EXPECT_EQ(rig.saved(), after);
}

TEST(MacroSnapshotMembersTest, UngroupingTakesTheMapAndLeavesTheSound) {
    MacroRig rig;
    rig.saveTwo();
    rig.modulate();
    rig.ring().setValueNotifyingHost(0.4f);
    const float cutoff = synth::restingValueOf(rig.knob("filter", "cutoff"));
    const int nodes = rig.graph().getNumNodes();
    expectOneStep(rig, [&] { rig.macros.remove("macro"); });
    EXPECT_EQ(rig.graph().getNumNodes(), nodes - 2) << "the hidden node and the attenuverter that fed it";
    EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(), cutoff, 1e-6f);
    EXPECT_FALSE(synth::drivenRestingValueOf(rig.knob("filter", "cutoff")).has_value());
}

TEST(MacroSnapshotMembersTest, OneSnapshotMovesNothing) {
    MacroRig rig;
    rig.save("Only", 0.0f);
    rig.turn("filter", "cutoff", 0.77f);
    rig.driver->renderBlocks(50);
    EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(), 0.77f, 1e-6f);
    EXPECT_FALSE(synth::drivenRestingValueOf(rig.knob("filter", "cutoff")).has_value());
    EXPECT_FALSE(rig.edit([&] { synth::addMacroSnapshotsNode(rig.graph(), rig.macros, "nothing"); }));
}

// A member with its own snapshots keeps them: the macro's map holds only where its ring is.
TEST(MacroSnapshotMembersTest, AModuleWithItsOwnSnapshotsGivesOnlyItsRing) {
    MacroRig rig;
    auto& own = *synth::snapshotsOf(rig.node("filter")->getProcessor());
    const auto cutoffAt = [&](float at) {
        auto snapshot = own.capture(at < 0.5f ? "Low" : "High");
        snapshot.position = {at, 0.5f, 0.5f};
        for (size_t p = 0; p < own.params().size(); ++p)
            if (own.params()[p]->paramID == "cutoff")
                snapshot.values[p] = at < 0.5f ? 0.2f : 0.8f;
        return snapshot;
    };
    rig.edit([&] { own.setList({cutoffAt(0.0f), cutoffAt(1.0f)}); });
    auto& snapX = rig.knob("filter", "snapX");
    snapX.setValueNotifyingHost(0.0f);
    rig.save("A", 0.0f);
    snapX.setValueNotifyingHost(1.0f);
    rig.turn("dist", "mix", 1.0f);
    rig.save("B", 1.0f);
    ASSERT_EQ(rig.map().list()[0].members.at("filter").values.all().size(), 3u);
    EXPECT_EQ(value(rig.map(), 0, "filter", "snapX"), 0.0f);
    EXPECT_EQ(value(rig.map(), 1, "filter", "snapX"), 1.0f);
    for (const float x : {0.0f, 1.0f, 0.0f}) {
        rig.ring().setValueNotifyingHost(x);
        rig.driver->renderBlocks(300);
        EXPECT_NEAR(snapX.getValue(), x, 1e-4f);
        EXPECT_NEAR(synth::restingValueOf(rig.knob("filter", "cutoff")), x > 0.5f ? 0.8f : 0.2f, 1e-4f);
        EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(), x > 0.5f ? 0.8f : 0.2f, 1e-3f);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), x, 1e-4f);
    }

    // Its own snapshots go: the macro takes its knobs, which rest where they were.
    const float rest = synth::restingValueOf(rig.knob("filter", "cutoff"));
    expectOneStep(rig, [&] { own.setList({}); });
    EXPECT_NEAR(synth::restingValueOf(rig.knob("filter", "cutoff")), rest, 1e-6f);
    EXPECT_NEAR(value(rig.map(), 1, "filter", "cutoff"), rest, 1e-6f);
}

// Inner first: a module is moved by the nearest macro that has a map, and the outer one moves that map's ring.
TEST(MacroSnapshotMembersTest, AMacroInAMacroIsMovedByItsRing) {
    MacroRig rig(macroPatch(), {"dist"});
    rig.group("inner", {"filter"}, "macro");
    rig.save("In 1", 0.0f, "inner");
    rig.turn("filter", "cutoff", 0.9f);
    rig.save("In 2", 1.0f, "inner");
    const float dark = value(rig.map("inner"), 0, "filter", "cutoff");
    rig.ring("snapX", "inner").setValueNotifyingHost(0.0f);
    rig.save("Out 1", 0.0f);
    rig.ring("snapX", "inner").setValueNotifyingHost(1.0f);
    rig.turn("dist", "mix", 1.0f);
    rig.save("Out 2", 1.0f);
    const auto innerNode = rig.mapNode("inner")->properties["uuid"].toString();
    EXPECT_EQ(rig.map().list()[0].members.count("filter"), 0u) << "the inner map has the filter";
    EXPECT_EQ(value(rig.map(), 1, innerNode, "snapX"), 1.0f);
    for (const float x : {0.0f, 1.0f, 0.0f}) {
        rig.ring().setValueNotifyingHost(x);
        rig.driver->renderBlocks(300);
        EXPECT_NEAR(rig.ring("snapX", "inner").getValue(), x, 1e-4f);
        EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(), x > 0.5f ? 0.9f : dark, 1e-3f);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), x, 1e-4f);
    }
    expectOneStep(rig, [&] {
        rig.macros.remove("inner");
        rig.macros.addMember("macro", "filter");
    });
    EXPECT_EQ(rig.map().macro()->members().size(), 2u) << "the outer map takes the filter over";
    ASSERT_TRUE(rig.step(false));
    expectOneStep(rig, [&] { rig.macros.setParent("inner", {}); });
    EXPECT_EQ(rig.map().macro()->members().size(), 1u);
}

TEST(MacroSnapshotMembersTest, ModulesThatCannotTakePartAreNamedAndLeftAlone) {
    MacroRig rig(macroPatch(R"(, {"id": 7, "type": "Voice Mixer", "uuid": "mixer", "params": {"level": 0.3}})"),
                 {"filter", "dist", "mixer"});
    rig.saveTwo();
    const auto without = synth::modulesWithoutSnapshots(rig.graph(), rig.macros, "macro");
    ASSERT_EQ(without.size(), 1u);
    EXPECT_EQ(without[0], rig.node("mixer")->nodeID);
    const float level = rig.knob("mixer", "level").getValue();
    rig.ring().setValueNotifyingHost(1.0f);
    rig.driver->renderBlocks(100);
    EXPECT_EQ(rig.knob("mixer", "level").getValue(), level);
    EXPECT_EQ(rig.map().list()[0].members.size(), 2u);
}
