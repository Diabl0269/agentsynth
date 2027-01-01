// What the notes' section stands on: where a module's voices get their pitch from, which of them are held, the Pitch
// cable that a later connection makes, the cables that go with the snapshots; a graph drag that holds its parameter as
// a hand; and the names a screen reader gets.
#include "../../Accessibility/AccessibilityAudit.h"
#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/UpstreamPitchSource.h"
#include "SnapshotsNotesCardRig.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include <bit>

using namespace snapshot_test;

namespace {

std::optional<synth::PitchSource> sourceOf(NotesRig& rig) {
    const synth::ConnectionIndex cables(rig.engine.getGraph());
    return synth::voicePitchSource(cables, rig.engine.getGraph(), rig.subject);
}

class VoicePitchSourceOf : public ::testing::TestWithParam<const char*> {};

} // namespace

// A Noise has nothing upstream; an ADSR only its Gate cable; a VCA an oscillator.
TEST_P(VoicePitchSourceOf, IsTheKeyboardThatPlaysTheVoices) {
    NotesRig rig(GetParam());
    const auto source = sourceOf(rig);
    ASSERT_TRUE(source.has_value());
    EXPECT_EQ(source->node, rig.keys);
    NotesRig alone(GetParam(), /*withKeys*/ false);
    EXPECT_FALSE(sourceOf(alone).has_value());
}

INSTANTIATE_TEST_SUITE_P(Modules, VoicePitchSourceOf, ::testing::Values("Noise", "VCA", "ADSR", "Filter"),
                         [](const auto& info) { return std::string(info.param); });

// The usual patch: the keyboard opens an envelope, and the envelope opens the VCA after the Noise.
TEST(VoicePitchSource, IsFoundThroughTheEnvelopeOfTheVoices) {
    NotesRig rig("Noise", /*withKeys*/ false);
    const auto keys = rig.add("Poly MIDI"), envelope = rig.add("ADSR");
    rig.editor.updateComponents();
    juce::AudioProcessorGraph::NodeID vca;
    for (auto* node : rig.engine.getGraph().getNodes())
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
            module != nullptr && module->getModuleType() == ModuleType::VCA)
            vca = node->nodeID;
    EXPECT_FALSE(sourceOf(rig).has_value());
    rig.editor.connectPorts(keys, 0, envelope, rig.jackOf(envelope, PortRole::Gate), false, false);
    rig.editor.connectPorts(envelope, 0, vca, rig.jackOf(vca, PortRole::ModCV), false, false);
    const auto source = sourceOf(rig);
    ASSERT_TRUE(source.has_value());
    EXPECT_EQ(source->node, keys);
}

TEST(SnapshotsNotesWiring, HeldVoicesAreTheKeysThatAreDown) {
    NotesRig rig("Noise");
    const auto held = [&] {
        const synth::ConnectionIndex cables(rig.engine.getGraph());
        return synth::heldVoicesAt(cables, rig.engine.getGraph(), rig.subject);
    };
    EXPECT_EQ(held().value_or(99u), 0u) << "no Pitch cable yet, so the voice chain's source is asked";
    NotesRig alone("Noise", /*withKeys*/ false);
    EXPECT_FALSE(
        synth::heldVoicesAt(synth::ConnectionIndex(alone.engine.getGraph()), alone.engine.getGraph(), alone.subject)
            .has_value());
    rig.open();
    rig.clickMode(Mode::ByPitch);
    EXPECT_EQ(held().value_or(99u), 0u);
    rig.play(NotesRig::on({48, 52}));
    EXPECT_EQ(std::popcount(held().value_or(0u)), 2);
    rig.play(NotesRig::off({48}));
    EXPECT_EQ(std::popcount(held().value_or(0u)), 1);
}

// The mode was picked first; the cable that then brings a pitch source brings the module's own Pitch cable too.
TEST(SnapshotsNotesWiring, ALaterConnectionMakesThePitchCableInItsOwnUndoStep) {
    NotesRig rig("VCA", /*withKeys*/ false);
    rig.open();
    rig.clickMode(Mode::ByHand);
    ASSERT_EQ(rig.pitchCables(), 0);
    ASSERT_TRUE(rig.bar().isHintShown());
    const auto keys = rig.add("Poly MIDI");
    rig.editor.updateComponents();
    juce::AudioProcessorGraph::NodeID osc;
    for (auto* node : rig.engine.getGraph().getNodes())
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
            module != nullptr && module->getModuleType() == ModuleType::Oscillator)
            osc = node->nodeID;
    synth::ui::PortConnector::connectJacks(rig.editor, keys, 0, osc, rig.jackOf(osc, PortRole::Pitch), false, true);
    rig.tick();
    EXPECT_EQ(rig.pitchCables(), 8);
    rig.setMode(Mode::ByPitch); // off screen the bar looks at the cables only when its settings change
    rig.tick();
    EXPECT_FALSE(rig.bar().isHintShown());
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.pitchCables(), 0);
}

TEST(SnapshotsNotesWiring, RemovingTheSnapshotsTakesTheirPitchCablesAndUndoBringsThemBack) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByHand);
    ASSERT_EQ(rig.pitchCables(), 8);
    synth::ui::SnapshotPanels::of(rig.editor)->removeSnapshots(rig.subject);
    rig.tick();
    EXPECT_TRUE(rig.snapshots().isEmpty());
    EXPECT_EQ(rig.pitchCables(), 0) << "no cable is left on a jack that is gone";
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.pitchCables(), 8);
    EXPECT_EQ(rig.perNote().mode, Mode::ByHand);
}

TEST(SnapshotsNotesWiring, EveryControlOfThePanelHasAName) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByHand);
    const auto gaps = synth::test::auditAccessibility(rig.panel());
    for (const auto& gap : gaps)
        ADD_FAILURE() << gap.path;
    EXPECT_EQ(rig.bar().getModeSwitch().getTitle(), "Notes move the ring");
}
