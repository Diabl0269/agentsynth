// The controls of a card that are not plain knobs, under a blend: a row of segments, and the length knob with its
// S | T | D picker. Also a press on the panel's own controls, and the pick layer over it.
#include "Modules/Envelope/EnvelopeTempoSync.h"
#include "SnapshotsCardRig.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/ModDot/ModDotCanvasPicker.h"

using namespace snapshot_test;

namespace {

constexpr const char* kOutUuid = "b0510000-0000-0000-0000-000000000003";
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

// One module of `type` with two snapshots that differ in the choice `paramId`, into the output.
juce::var choicePatch(const char* type, const char* paramId) {
    const auto item = [&](const char* name, const char* x, const char* value) {
        return juce::String(R"({"name": ")") + name + R"(", "position": [)" + x + R"(, 0.5, 0.5], "values": {")" +
               paramId + "\": " + value + "}}";
    };
    return juce::JSON::parse(juce::String(R"({"nodes": [{"id": 2, "type": ")") + type + R"(", "uuid": ")" + kDelayUuid +
                             R"(", "params": {"snapX": 0.0, "snapY": 0.5}, "snapshots": {"version": 1, "keptOut": [],
        "items": [)" + item("A", "0.0", "0.0") +
                             ", " + item("B", "1.0", "1.0") + R"(]}}, {"id": 3, "type": "Audio Output", "uuid": ")" +
                             kOutUuid + R"("}], "connections": [{"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}]})");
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
