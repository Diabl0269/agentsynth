// The controls of a card that are not plain knobs, under a blend: a row of segments, and the length knob with its
// S | T | D picker. Also a press on the panel's own controls, and the pick layer over it.
#include "KeepOutMenuRig.h"
#include "Modules/Envelope/EnvelopeTempoSync.h"
#include "Modules/Snapshots/RestingValue.h"
#include "SnapshotsCardRig.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/ModDot/ModDotCanvasPicker.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerChrome.h"

using namespace keep_out_test;
using namespace snapshot_test;

namespace {

constexpr int kEighth = 4, kQuarterTriplet = 13; // in synth::envelopeNoteDivisions()

// The S | T | D switch under the length knob: its own component beside the knob.
synth::ui::CardSegmentedSwitch* feelOf(const juce::Slider& knob) {
    return dynamic_cast<synth::ui::CardSegmentedSwitch*>(knob.getParentComponent()->findChildWithID("feel:timeDiv"));
}

juce::var& nodeOf(juce::var& patch, const char* uuid) {
    for (auto& n : *patch.getProperty("nodes", {}).getArray())
        if (n["uuid"].toString() == uuid)
            return n;
    jassertfalse;
    return patch;
}

// The Delay synced in both snapshots: an eighth on the left, a quarter triplet on the right, the ring nearer the left.
juce::var syncedDelay() {
    auto patch = juce::JSON::parse(patchJson(true));
    auto& delay = nodeOf(patch, kDelayUuid);
    auto* params = delay["params"].getDynamicObject();
    params->setProperty("tempoSync", true);
    params->setProperty("snapX", 0.4);
    const double count = synth::envelopeNoteDivisions().size() - 1;
    auto& items = *delay["snapshots"]["items"].getArray();
    for (int i = 0; i < 2; ++i) {
        auto* values = items[i]["values"].getDynamicObject();
        values->setProperty("tempoSync", 1.0);
        values->setProperty("timeDiv", (i == 0 ? kEighth : kQuarterTriplet) / count);
    }
    return patch;
}

synth::ui::CardSegmentedSwitch* segmentsOf(CardRig& rig, const char* paramId) {
    for (auto* child : rig.card().getChildren())
        if (auto* s = dynamic_cast<synth::ui::CardSegmentedSwitch*>(child);
            s != nullptr && rig.card().findMidiLearnableParamForTest(s) == &rig.param(paramId))
            return s;
    return nullptr;
}

} // namespace

TEST(SnapshotsKnobs, ARowOfSegmentsShowsTheNearestSnapshotsChoice) {
    const std::pair<const char*, const char*> cases[] = {{"Noise", "noiseType"}, {"Distortion", "type"}};
    for (const auto& [type, paramId] : cases) {
        CardRig rig(choicePatch(type, paramId));
        auto* segments = segmentsOf(rig, paramId);
        ASSERT_NE(segments, nullptr) << type;
        rig.playFor(40);
        EXPECT_EQ(segments->getSelectedIndex(), 0) << type;
        rig.param("snapX").setValueNotifyingHost(1.0f);
        rig.playFor(400);
        EXPECT_EQ(segments->getSelectedIndex(), segments->getNumSegments() - 1) << type;
        EXPECT_FLOAT_EQ(rig.param(paramId).getValue(), 1.0f) << type << ": the sound and the card agree";
    }
}

TEST(SnapshotsKnobs, ASyncedDelaysLengthKnobAndItsFeelFollowTheNearestSnapshot) {
    auto patch = syncedDelay();
    patch.getDynamicObject()->removeProperty("modulations");
    CardRig rig(patch);
    auto& knob = rig.knob("timeDiv");
    auto* feel = feelOf(knob);
    ASSERT_NE(feel, nullptr);
    rig.playFor(40);
    EXPECT_EQ(juce::roundToInt(knob.getValue()), kEighth);
    EXPECT_EQ(feel->getSelectedIndex(), 0);
    rig.param("snapX").setValueNotifyingHost(0.9f);
    rig.playFor(400);
    EXPECT_EQ(juce::roundToInt(knob.getValue()), kQuarterTriplet);
    EXPECT_EQ(feel->getSelectedIndex(), 1) << "the triplet segment";
}

// While an LFO carries the ring over to the triplet, the knob rests on the straight length and a turn stays straight.
TEST(SnapshotsKnobs, ATurnOfTheLengthKnobStaysInTheFeelItShowsWhileTheSoundPlaysAnother) {
    CardRig rig(syncedDelay());
    auto& knob = rig.knob("timeDiv");
    auto* feel = feelOf(knob);
    ASSERT_NE(feel, nullptr);
    auto& length = dynamic_cast<juce::AudioParameterChoice&>(rig.param("timeDiv"));
    for (int i = 0; i < 200 && length.getIndex() != kQuarterTriplet; ++i) {
        rig.playFor(8);
        ASSERT_EQ(juce::roundToInt(knob.getValue()), kEighth) << "the knob rests under modulation";
        ASSERT_EQ(feel->getSelectedIndex(), 0);
    }
    ASSERT_EQ(length.getIndex(), kQuarterTriplet) << "the LFO never reached the other snapshot";
    rig.turnKnob(knob, -40);
    const int edited = juce::roundToInt(length.convertFrom0to1(*rig.snapshots().restingValue(length)));
    EXPECT_GT(edited, kEighth);
    EXPECT_LT(edited, synth::kLegacyNoteDivisionCount) << "still one of the straight lengths";
}

TEST(SnapshotsPanel, APressOnItsControlsTakesTheKeysIntoIt) {
    CardRig rig;
    rig.openPanel();
    EXPECT_TRUE(rig.panel().addButton().getMouseClickGrabsKeyboardFocus());
    EXPECT_TRUE(rig.panel().depthToggle().getMouseClickGrabsKeyboardFocus());
}

TEST(SnapshotsPanel, ThePickLayerNeverPicksTheCardUnderIt) {
    CardRig rig;
    rig.openPanel();
    auto* out = rig.cardOf(kOutUuid);
    ASSERT_NE(out, nullptr);
    out->setTopLeftPosition(rig.panel().getPosition());
    const auto onBoth = rig.canvas().localPointToGlobal(out->getBounds().getCentre());
    ASSERT_TRUE(rig.panels().covers(onBoth));
    synth::ui::ModDotCanvasPicker layer(*rig.editor, [](NodeID) { return true; });
    layer.begin();
    EXPECT_EQ(layer.eligibleNodeAt(onBoth).uid, 0u);
    rig.feature().close(false);
    EXPECT_EQ(layer.eligibleNodeAt(onBoth), out->getNodeId());
}

// ---- what a card draws from a choice ----

TEST(SnapshotsKnobs, TheLfosCustomWaveShowsWhileTheRingRestsOnIt) {
    CardRig rig(choicePatch("LFO", "shape"));
    juce::Component* curve = nullptr;
    for (auto* child : rig.card().getChildren())
        if (child->getTitle() == "LFO custom wave")
            curve = child;
    ASSERT_NE(curve, nullptr);
    rig.playFor(40);
    EXPECT_FALSE(curve->isVisible());
    rig.param("snapX").setValueNotifyingHost(1.0f);
    rig.playFor(400);
    EXPECT_TRUE(curve->isVisible());
    rig.param("snapX").setValueNotifyingHost(0.0f);
    rig.playFor(600);
    EXPECT_FALSE(curve->isVisible());
}

TEST(SnapshotsKnobs, TheSamplersModeChangesItsWholeCard) {
    CardRig rig(choicePatch("Sampler", "playMode"));
    auto& chrome = dynamic_cast<synth::ui::SamplerChrome&>(*rig.card().getInstrumentChrome());
    const auto onCard = [&](const char* id) {
        for (auto* child : rig.card().getChildren())
            if (child->isVisible() && rig.card().findMidiLearnableParamForTest(child) == &rig.param(id))
                return true;
        return false;
    };
    rig.playFor(40);
    EXPECT_TRUE(onCard("grainSize"));
    EXPECT_FALSE(chrome.getKeyStrip().isVisible());
    rig.param("snapX").setValueNotifyingHost(1.0f);
    rig.playFor(100);
    chrome.poll();
    rig.playFor(400);
    EXPECT_TRUE(chrome.getKeyStrip().isVisible());
    EXPECT_TRUE(onCard("attack"));
    EXPECT_FALSE(onCard("grainSize"));
}

// ---- "Keep out of snapshots" in the knobs' menus ----

TEST(KeepOutMenu, AKnobKeptOutStandsStillWhileTheRingMovesTheOthers) {
    snapshot_test::CardRig rig;
    auto& ring = rig.param("snapX");
    ring.setValueNotifyingHost(0.0f);
    rig.playFor(60);
    EXPECT_FALSE(pick(menuOf(rig.card(), rig.knob("mix"))));
    EXPECT_EQ(rig.snapshots().keptOut(), juce::StringArray{"mix"});
    ring.setValueNotifyingHost(1.0f);
    rig.playFor(60);
    EXPECT_NEAR(rig.param("mix").getValue(), 0.0f, 1e-3f);
    EXPECT_NEAR(rig.param("feedback").getValue(), 0.8f, 1e-3f);

    EXPECT_TRUE(pick(menuOf(rig.card(), rig.knob("mix")))) << "ticked while it is out";
    rig.playFor(60);
    EXPECT_TRUE(rig.snapshots().keptOut().isEmpty());
    EXPECT_NEAR(rig.param("mix").getValue(), 1.0f, 1e-3f) << "back in, it goes where the ring is";
}

// The ring rests between the dots, where no snapshot holds the value the knob shows.
TEST(KeepOutMenu, APickBetweenTwoDotsLeavesTheKnobWhereItIs) {
    snapshot_test::CardRig rig;
    rig.param("snapX").setValueNotifyingHost(0.4f);
    rig.playFor(400); // past the knob's own glide to the ring
    auto& mix = rig.param("mix");
    const float shown = mix.getValue();
    const double onCard = rig.shown("mix");
    ASSERT_NEAR(onCard, shown, 1e-3);
    ASSERT_GT(shown, 0.05f);
    ASSERT_LT(shown, 0.95f);
    EXPECT_FALSE(pick(menuOf(rig.card(), rig.knob("mix"))));
    EXPECT_NEAR(mix.getValue(), shown, 1e-4f) << "at the pick";
    rig.playFor(60);
    EXPECT_NEAR(mix.getValue(), shown, 1e-4f) << "after it";
    EXPECT_NEAR(rig.shown("mix"), onCard, 1e-3);
    EXPECT_TRUE(pick(menuOf(rig.card(), rig.knob("mix"))));
    rig.playFor(60);
    EXPECT_NEAR(mix.getValue(), shown, 1e-4f) << "given back with the ring where it was";
}

TEST(KeepOutMenu, APickIsOneUndoStepAndIsSaved) {
    snapshot_test::CardRig rig;
    const auto before = rig.json();
    pick(menuOf(rig.card(), rig.knob("mix")));
    const auto after = rig.json();
    EXPECT_NE(after, before);
    EXPECT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.json(), before);
    EXPECT_FALSE(rig.undo.canUndo());
    EXPECT_TRUE(rig.undo.redo());
    EXPECT_EQ(rig.json(), after);
    snapshot_test::Rig reopened(juce::JSON::parse(after));
    EXPECT_EQ(reopened.snapshots().keptOut(), juce::StringArray{"mix"});
}

TEST(KeepOutMenu, IsOfferedOnlyForAKnobASavedSnapshotHolds) {
    snapshot_test::CardRig rig;
    EXPECT_FALSE(keepOutItem(sharedItems(*rig.editor, rig.node(snapshot_test::kDelayUuid)->nodeID, "snapX")));
    EXPECT_FALSE(keepOutItem(sharedItems(*rig.editor, rig.node(snapshot_test::kDelayUuid)->nodeID, "bypassed")));
    rig.snapshots().setList({rig.snapshots().capture("Only")});
    EXPECT_TRUE(keepOutItem(menuOf(rig.card(), rig.knob("mix")))) << "before the second one is saved";
    const auto open = menuOf(rig.card(), rig.knob("mix"));
    rig.snapshots().setList({});
    EXPECT_FALSE(keepOutItem(menuOf(rig.card(), rig.knob("mix"))));
    pick(open); // the last snapshot went while the menu was open
    EXPECT_TRUE(rig.snapshots().keptOut().isEmpty());
}
