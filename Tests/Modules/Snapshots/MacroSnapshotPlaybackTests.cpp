// What moves a macro's ring and what may overrule it: lanes, the third axis, a hand on a member's knob; and what the
// map is in a project file, for a model and in a patch from outside.
#include "../../UniqueTempDir.h"
#include "MacroSnapshotTestRig.h"
#include "MainComponent/LaneHomeModel.h"
#include "Modules/Snapshots/RestingValue.h"
#include "ProjectBundle.h"
#include <set>

using namespace snapshot_test;

namespace {

synth::LaneId flatLane(MacroRig& rig, const juce::String& uuid, const juce::String& id, float at) {
    const auto track = rig.doc.addTrack(synth::TrackKind::Midi, "Track");
    synth::AutomationLane::RangeSnapshot range;
    range.minValue = 0.0f;
    range.maxValue = 1.0f;
    const auto lane = rig.doc.addLane(track, uuid, id, range);
    rig.doc.addBreakpoint(lane, 0.0, at, 0.0f, (int)synth::BreakpointCurve::Hold);
    return lane;
}

juce::String uuidOfMap(MacroRig& rig) { return rig.mapNode()->properties["uuid"].toString(); }

} // namespace

TEST(MacroSnapshotPlaybackTest, ALaneMovesTheRingAndALaneOnAMemberWins) {
    MacroRig rig;
    rig.saveTwo();
    rig.ring().setValueNotifyingHost(0.0f);
    rig.edit([&] {
        flatLane(rig, uuidOfMap(rig), "snapX", 1.0f);
        flatLane(rig, "dist", "mix", 0.42f);
    });
    ASSERT_TRUE(rig.driver->getTransport().play());
    rig.driver->renderBlocks(200);
    for (int k = 0; k < 20; ++k) {
        rig.driver->renderBlocks(1);
        EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(), 0.9f, 1e-4f) << "the ring follows its lane";
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), 0.42f, 1e-5f) << "the lane on the knob has the last word";
        EXPECT_NEAR(rig.knob("dist", "drive").getValue(), 0.8f, 1e-4f);
    }
}

TEST(MacroSnapshotPlaybackTest, AHandHoldsAKnobAndTheEditGoesIntoTheSnapshot) {
    MacroRig rig;
    rig.saveTwo();
    rig.ring().setValueNotifyingHost(1.0f);
    rig.driver->renderBlocks(200);
    auto& mix = rig.knob("dist", "mix");
    mix.beginChangeGesture();
    mix.setValueNotifyingHost(0.6f);
    for (int k = 0; k < 20; ++k) {
        rig.driver->renderBlocks(1);
        ASSERT_NEAR(mix.getValue(), 0.6f, 1e-6f);
        ASSERT_NEAR(synth::shownValueOf(mix), 0.6f, 1e-6f);
    }
    mix.endChangeGesture();
    rig.driver->renderBlocks(200);
    EXPECT_NEAR(mix.getValue(), 0.6f, 1e-4f);
    EXPECT_NEAR(rig.map().list()[1].members.at("dist").values.find("mix")[0], 0.6f, 1e-6f);
    EXPECT_NEAR(rig.map().list()[0].members.at("dist").values.find("mix")[0], 0.0f, 1e-6f);

    rig.map().setSelected(0); // an edit goes to the selected one wherever the ring is
    rig.turn("dist", "mix", 0.1f);
    EXPECT_NEAR(rig.map().list()[0].members.at("dist").values.find("mix")[0], 0.1f, 1e-6f);
}

TEST(MacroSnapshotPlaybackTest, TheThirdAxisCountsOnlyWhen3DIsOn) {
    MacroRig rig;
    rig.saveTwo();
    rig.edit([&] {
        auto list = rig.map().list();
        list[0].position = {0.5f, 0.5f, 0.0f};
        list[1].position = {0.5f, 0.5f, 1.0f};
        rig.map().setList(list);
        rig.ring("snap3D").setValueNotifyingHost(1.0f);
    });
    for (const float z : {0.0f, 1.0f}) {
        rig.ring("snapZ").setValueNotifyingHost(z);
        rig.driver->renderBlocks(200);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), z, 1e-4f);
    }
    rig.ring("snap3D").setValueNotifyingHost(0.0f);
    rig.driver->renderBlocks(200);
    const float flat = rig.knob("dist", "mix").getValue();
    rig.ring("snapZ").setValueNotifyingHost(0.0f);
    rig.driver->renderBlocks(200);
    EXPECT_EQ(rig.knob("dist", "mix").getValue(), flat);
}

TEST(MacroSnapshotPlaybackTest, AKeptOutKnobStaysOnItsOwn) {
    MacroRig rig;
    rig.saveTwo();
    rig.edit([&] { rig.map().setKeptOut({synth::MacroSnapshots::keptOutId("dist", "mix"), "nobody/mix"}); });
    EXPECT_EQ(rig.map().keptOut(), juce::StringArray({"dist/mix"}));
    rig.turn("dist", "mix", 0.33f);
    for (const float x : {0.0f, 1.0f}) {
        rig.ring().setValueNotifyingHost(x);
        rig.driver->renderBlocks(200);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), 0.33f, 1e-6f);
        EXPECT_EQ(rig.knob("filter", "cutoff").getValue() > 0.85f, x > 0.5f);
    }
}

TEST(MacroSnapshotPlaybackTest, RemovingTheSnapshotsTakesTheirCablesAndLanes) {
    MacroRig rig;
    const int nodes = rig.graph().getNumNodes();
    rig.saveTwo();
    rig.modulate();
    rig.ring().setValueNotifyingHost(1.0f);
    rig.edit([&] {
        flatLane(rig, uuidOfMap(rig), "snapX", 1.0f);
        flatLane(rig, "dist", "mix", 0.42f);
    });
    const auto map = uuidOfMap(rig);
    const auto before = rig.saved();
    ASSERT_TRUE(rig.edit([&] { synth::removeMacroSnapshots(rig.graph(), rig.doc, rig.macros, "macro"); }));
    EXPECT_EQ(rig.graph().getNumNodes(), nodes);
    EXPECT_EQ(rig.doc.getLaneForParam(map, "snapX"), nullptr);
    EXPECT_NE(rig.doc.getLaneForParam("dist", "mix"), nullptr);
    EXPECT_TRUE(rig.macros.find("macro")->snapshotNode.isEmpty());
    EXPECT_NEAR(rig.knob("dist", "drive").getValue(), 0.8f, 1e-4f);
    ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.saved(), before);
    EXPECT_NE(rig.doc.getLaneForParam(map, "snapX"), nullptr);
}

// The list of lanes puts the ring's under the track that plays the macro, also while an LFO moves the ring.
TEST(MacroSnapshotPlaybackTest, TheRingsLanesSitWithTheMacrosModules) {
    MacroRig rig(macroPatch(), {"filter"});
    const auto track = rig.doc.addTrack(synth::TrackKind::Midi, "Lead");
    ASSERT_TRUE(rig.doc.setTrackBinding(track, "osc-a"));
    rig.saveTwo();
    const synth::LaneHomeModel homes(rig.engine, rig.doc, rig.macros);
    for (const bool modulated : {false, true}) {
        if (modulated)
            rig.modulate();
        const auto found = homes.trackHomes();
        ASSERT_EQ(found.count("filter"), 1u);
        ASSERT_EQ(found.count(uuidOfMap(rig)), 1u) << modulated;
        EXPECT_EQ(found.at(uuidOfMap(rig)), track);
        EXPECT_EQ(found.count("lfo"), modulated ? 1u : 0u);
    }
}

TEST(MacroSnapshotPlaybackTest, AProjectFileBringsTheMapBack) {
    const auto dir = synth::test::uniqueTempPath("macro-snapshots", synth::ProjectBundle::kBundleExtension);
    juce::String saved;
    synth::PatchDocument patchDocument;
    synth::MidiRemoteProjectDoc midiRemote;
    {
        MacroRig rig;
        rig.saveTwo();
        rig.ring().setValueNotifyingHost(0.3f);
        rig.modulate();
        rig.driver->renderBlocks(50); // saved while it plays
        saved = rig.saved();
        ASSERT_TRUE(synth::ProjectBundle::save(dir, rig.graph(), rig.doc, patchDocument, rig.macros, midiRemote).ok);
    }
    MacroRig rig;
    ASSERT_TRUE(synth::ProjectBundle::load(dir, rig.graph(), rig.doc, patchDocument, rig.macros, midiRemote).ok);
    rig.engine.publishTimeline(rig.doc);
    EXPECT_EQ(rig.saved(), saved);
    std::set<float> seen;
    for (int k = 0; k < 60; ++k) {
        rig.driver->renderBlocks(1);
        seen.insert(rig.knob("dist", "mix").getValue());
    }
    EXPECT_GT(seen.size(), 20u) << "the LFO moves the ring in the opened project";
    EXPECT_EQ(rig.saved(), saved);
    dir.deleteRecursively();
}

TEST(MacroSnapshotPlaybackTest, AModelNeitherSeesNorWritesTheMap) {
    MacroRig rig;
    rig.saveTwo();
    rig.modulate();
    rig.ring().setValueNotifyingHost(1.0f);
    const auto shown = synth::AIStateMapper::graphToJSON(rig.graph(), true);
    const auto text = juce::JSON::toString(shown);
    EXPECT_FALSE(text.contains("Macro Snapshots"));
    EXPECT_FALSE(text.contains("snapshots"));
    EXPECT_FALSE(text.contains("Attenuverter")) << "the one that only feeds the hidden node";
    EXPECT_EQ(shown.getProperty("nodes", {}).size(), 6);

    const auto patch = juce::JSON::parse(rig.json());
    EXPECT_FALSE(synth::AIStateMapper::validatePatch(patch, rig.graph(), true, /*trusted=*/false).ok);
    const auto bare = juce::JSON::parse(R"({"nodes": [{"id": 1, "type": "Macro Snapshots"}], "connections": []})");
    const auto refused = synth::AIStateMapper::validatePatch(bare, rig.graph(), true, /*trusted=*/false);
    EXPECT_FALSE(refused.ok);
    EXPECT_EQ(refused.error, synth::PatchValidationError::InternalModuleNotAllowed);
}

// The model picks ids no module it was shown has, and that may be the hidden node's.
TEST(MacroSnapshotPlaybackTest, AModelsNewModuleMayTakeTheHiddenNodesId) {
    MacroRig rig;
    rig.saveTwo();
    const auto map = uuidOfMap(rig);
    const int nodes = rig.graph().getNumNodes();
    const auto id = juce::String((int)rig.mapNode()->nodeID.uid);
    const auto patch = juce::JSON::parse(R"({"nodes": [{"id": )" + id + R"(, "type": "Reverb"}], "connections": []})");
    const auto checked = synth::AIStateMapper::validatePatch(patch, rig.graph(), false, /*trusted=*/false);
    ASSERT_TRUE(checked.ok) << checked.message;
    ASSERT_TRUE(rig.edit(
        [&] { EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, rig.graph(), false, /*trusted=*/false)); }));
    EXPECT_EQ(rig.graph().getNumNodes(), nodes + 1);
    ASSERT_NE(rig.mapNode(), nullptr);
    EXPECT_EQ(uuidOfMap(rig), map);

    const auto removal = juce::JSON::parse(R"({"nodes": [], "connections": [], "remove": [)" + id + "]}");
    if (synth::AIStateMapper::validatePatch(removal, rig.graph(), false, /*trusted=*/false).ok)
        synth::AIStateMapper::applyJSONToGraph(removal, rig.graph(), false, /*trusted=*/false);
    EXPECT_NE(rig.mapNode(), nullptr) << "a model cannot remove what it is not shown";
}
