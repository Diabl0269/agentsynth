// Cables on the snapshot ring and what the card's knobs show: where a cable ends, what a drop on the button offers, the
// dot's depth drag, and that a knob rests under modulation and never jumps after a hand lets go.
#include "MacroSnapshotsCardRig.h"
#include "SnapshotsCardRig.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Graph/PortPanel/CableCardDrop.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"

using namespace snapshot_test;

namespace {
constexpr const char* kOutUuid = "b0510000-0000-0000-0000-000000000003";

std::unique_ptr<synth::ui::ModMatrixPicker> dropOnButton(CardRig& rig) {
    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    synth::ui::test_hooks::snapTargetPickerHookForTest() = [&](auto p) { picker = std::move(p); };
    rig.dropCable(kLfoUuid, rig.buttonPoint());
    synth::ui::test_hooks::snapTargetPickerHookForTest() = nullptr;
    return picker;
}

int cablesOn(CardRig& rig, int channel) {
    int count = 0;
    for (const auto& routing : rig.engine.getModulationRoutings())
        count += routing.destNodeID == rig.node(kDelayUuid)->nodeID && routing.destChannelIndex == channel;
    return count;
}

int snapX(CardRig& rig) { return rig.snapshots().channelFor(0); }

float depthOf(CardRig& rig) {
    for (const auto& routing : rig.engine.getModulationRoutings())
        if (routing.destChannelIndex == snapX(rig))
            for (auto* n : rig.engine.getGraph().getNodes())
                if (n->nodeID == routing.attenuverterNodeID)
                    return findParameterByID(n->getProcessor(), "amount")->getValue();
    return -1.0f;
}
} // namespace

TEST(SnapshotsCables, ADropOnTheButtonIsRefusedWithAReasonUntilThereAreTwoSnapshots) {
    CardRig rig(/*bare=*/true);
    juce::StringArray said;
    rig.editor->onDropRefused = [&](const juce::String& text) { said.add(text); };
    for (int saved = 0; saved < 2; ++saved) {
        said.clear();
        EXPECT_EQ(dropOnButton(rig), nullptr) << saved;
        ASSERT_EQ(said.size(), 1) << saved;
        EXPECT_TRUE(said[0].containsIgnoreCase("two snapshots")) << said[0];
        EXPECT_EQ(rig.engine.getModulationRoutings().size(), 0u);
        rig.openPanel();
        rig.click(rig.panel().addButton());
        rig.openPanel(); // closes
    }
    ASSERT_EQ(rig.names().size(), 2);
    EXPECT_NE(dropOnButton(rig), nullptr);
}

TEST(SnapshotsCables, ADropOnTheButtonOffersTheRingsInputsAndThePickIsOneUndoStep) {
    CardRig rig;
    auto picker = dropOnButton(rig);
    ASSERT_NE(picker, nullptr);
    EXPECT_EQ(picker->getVisibleItemTextsForTest(), (std::vector<juce::String>{"Snap X", "Snap Y"}));
    const auto before = rig.json();
    picker->chooseVisibleItemForTest(0);
    rig.tick();
    EXPECT_EQ(cablesOn(rig, snapX(rig)), 1);
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.json(), before);
    EXPECT_FALSE(rig.undo.canUndo());
    ASSERT_TRUE(rig.undo.redo());
    EXPECT_EQ(cablesOn(rig, snapX(rig)), 1);

    rig.param("snap3D").setValueNotifyingHost(1.0f);
    picker = dropOnButton(rig);
    ASSERT_NE(picker, nullptr);
    EXPECT_EQ(picker->getVisibleItemTextsForTest(), (std::vector<juce::String>{"Snap X", "Snap Y", "Snap Z"}));
}

TEST(SnapshotsCables, ACableEndsOnTheButtonsCornerWhileClosedAndOnTheKnobWhileOpen) {
    CardRig rig(false, /*withLfo=*/true);
    auto cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    EXPECT_TRUE(cable->parkedEnd);
    auto& button = rig.feature().button();
    const auto corner = rig.canvas().getLocalPoint(&button, button.dotCentre());
    EXPECT_LT(cable->p2.getDistanceFrom(corner), 1.0f);

    rig.openPanel();
    cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    EXPECT_FALSE(cable->parkedEnd);
    EXPECT_TRUE(cable->landsOnKnob);
    const auto knob = rig.canvas().getLocalArea(&rig.panel(), rig.panel().knob(0).getBounds()).toFloat();
    EXPECT_TRUE(knob.expanded(4.0f).contains(cable->p2)) << cable->p2.toString() << " not on " << knob.toString();
    ASSERT_NE(rig.panel().modDotButton(0), nullptr);

    rig.openPanel(); // closes
    cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    EXPECT_TRUE(cable->parkedEnd);
}

TEST(SnapshotsCables, ACableDroppedOnAPanelKnobModulatesIt) {
    CardRig rig;
    rig.openPanel();
    auto& knob = rig.panel().knob(1);
    rig.dropCable(kLfoUuid, rig.onCanvas(knob, knob.getLocalBounds().toFloat().getCentre()));
    rig.tick(); // the canvas counts a knob's cables on its tick
    EXPECT_EQ(cablesOn(rig, rig.snapshots().channelFor(1)), 1);
}

TEST(SnapshotsCables, ADropOnThePanelNeverReachesTheCardUnderIt) {
    CardRig rig;
    rig.openPanel();
    auto* out = rig.cardOf("b0510000-0000-0000-0000-000000000003");
    ASSERT_NE(out, nullptr);
    out->setTopLeftPosition(rig.panel().getPosition());
    const auto connections = rig.engine.getGraph().getConnections().size();
    const auto body = rig.panel().getBounds().getCentre().translated(0, -40);
    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    synth::ui::test_hooks::snapTargetPickerHookForTest() = [&](auto p) { picker = std::move(p); };
    rig.dropCable(kLfoUuid, body);
    EXPECT_NE(picker, nullptr);
    EXPECT_EQ(rig.engine.getGraph().getConnections().size(), connections);
}

TEST(SnapshotsCables, ADragOnTheButtonsDotSetsTheDepthInOneUndoStepAndTheChipStillClicks) {
    CardRig rig(false, /*withLfo=*/true);
    auto& button = rig.feature().button();
    const auto dot = button.dotCentre();
    EXPECT_FALSE(button.hitTest((int)dot.x, (int)dot.y)) << "the dot is the card's to press";
    EXPECT_TRUE(button.hitTest(button.getWidth() / 2, button.getHeight() / 2));
    const float before = depthOf(rig);
    const auto text = rig.json();
    rig.drag(rig.card(), rig.card().getLocalPoint(&button, dot), {0.0f, -40.0f});
    rig.tick();
    EXPECT_GT(depthOf(rig), before);
    EXPECT_FALSE(rig.feature().isOpen());
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(rig.json(), text);
    EXPECT_FALSE(rig.undo.canUndo());
}

TEST(SnapshotsCables, AnLfoOnSnapXMovesTheRingAndTheKnobsRingsWhileTheKnobsRest) {
    CardRig rig(false, /*withLfo=*/true);
    rig.openPanel();
    rig.playFor(60);
    const double mix = rig.shown("mix"), feedback = rig.shown("feedback");
    const double resting = rig.panel().knob(0).getValue();
    float low = 1.0f, high = 0.0f, ringLow = 1.0f, ringHigh = -1.0f, cursorLow = 1.0e6f, cursorHigh = 0.0f;
    for (int i = 0; i < 60; ++i) {
        rig.playFor(12);
        EXPECT_NEAR(rig.shown("mix"), mix, 1.0e-3);
        EXPECT_NEAR(rig.shown("feedback"), feedback, 1.0e-3);
        EXPECT_NEAR(rig.panel().knob(0).getValue(), resting, 1.0e-6);
        low = juce::jmin(low, rig.param("mix").getValue());
        high = juce::jmax(high, rig.param("mix").getValue());
        for (const auto& info : rig.feature().ringInfos())
            if (const auto* knob = rig.feature().ringKnob(info.destChannelIndex); knob == &rig.knob("mix")) {
                ringLow = juce::jmin(ringLow, info.modSignalValue);
                ringHigh = juce::jmax(ringHigh, info.modSignalValue);
            }
        const float x = rig.panel().map().getCursorCentre().x;
        cursorLow = juce::jmin(cursorLow, x);
        cursorHigh = juce::jmax(cursorHigh, x);
    }
    EXPECT_GT(high - low, 0.2f) << "the LFO never moved the sound, so this proves nothing";
    EXPECT_GT(ringHigh - ringLow, 0.2f) << "the knob's ring did not follow";
    EXPECT_GT(cursorHigh - cursorLow, 10.0f) << "the map's ring did not follow";
}

// A knob turned off the blend is let go: it keeps its place for the engine's wait, then eases back, and at no tick
// moves further than a glide would.
TEST(SnapshotsKnobs, AReleasedKnobWaitsAndThenEasesAndNeverJumps) {
    CardRig rig;
    rig.playFor(60);
    rig.snapshots().setSelected(0);
    double held = 0.0;
    rig.turnKnob(rig.knob("feedback"), -60, [&] {
        rig.playFor(40);
        held = rig.shown("feedback");
    });
    const double target = *rig.snapshots().restingValue(rig.param("feedback"));
    ASSERT_GT(std::abs(held - target), 0.05);
    EXPECT_NEAR(rig.shown("feedback"), held, 1.0e-3);
    rig.playFor(80); // inside the wait
    EXPECT_NEAR(rig.shown("feedback"), held, 1.0e-3);
    EXPECT_NEAR(rig.param("feedback").getValue(), held, 0.02) << "sound and knob agree during the wait";
    rig.playFor(1500);
    EXPECT_NEAR(rig.shown("feedback"), target, 2.0e-3);
    EXPECT_NEAR(rig.param("feedback").getValue(), target, 2.0e-3);
}

TEST(SnapshotsKnobs, MovingTheRingByHandGlidesTheCardsKnobsToTheirNewPlaces) {
    CardRig rig;
    rig.openPanel();
    rig.playFor(40);
    const double before = rig.shown("mix");
    auto& map = rig.panel().map();
    map.onGestureStart(synth::ui::MorphMap::Gesture::Cursor);
    map.onCursorMoved(0.95f, 0.5f);
    const double first = rig.shown("mix");
    map.onGestureEnd(synth::ui::MorphMap::Gesture::Cursor);
    const double target = *rig.snapshots().restingValue(rig.param("mix"));
    ASSERT_GT(std::abs(target - before), 0.2);
    EXPECT_LT(std::abs(first - before), std::abs(target - before) * 0.6) << "the knob jumped";
    rig.playFor(400);
    EXPECT_NEAR(rig.shown("mix"), target, 2.0e-3);
}

TEST(SnapshotsCables, RemovingTheLastSnapshotDropsTheCablesInTheSameStep) {
    CardRig rig(false, /*withLfo=*/true);
    rig.openPanel();
    rig.panel().map().onDeleteDot(0);
    rig.tick();
    ASSERT_EQ(rig.names().size(), 1);
    const auto before = rig.json();
    rig.panel().map().onDeleteDot(0);
    rig.tick();
    EXPECT_TRUE(rig.names().isEmpty());
    EXPECT_FALSE(rig.snapCable().has_value());
    EXPECT_FALSE(rig.feature().button().isGlyphFilled());
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.json(), before);
    EXPECT_TRUE(rig.snapCable().has_value());
}

TEST(SnapshotsCables, TheButtonsDotKeepsAGapFromTheGlyphInEveryState) {
    CardRig rig(false, /*withLfo=*/true);
    auto& button = rig.feature().button();
    const auto at = button.dotCentre();
    rig.openPanel();
    EXPECT_EQ(button.dotCentre(), at) << "the same place at rest and lit";
    const float reach = synth::ui::SnapshotsButton::kDotRadius + synth::ui::SnapshotsButton::kDotGap;
    const auto glyph = juce::Rectangle<float>(11.0f, 11.0f).withCentre(button.getLocalBounds().toFloat().getCentre());
    EXPECT_GT(at.getDistanceFrom(glyph.getTopRight()), 1.0f);
    EXPECT_LT(reach, 6.0f);
}

TEST(SnapshotsCables, TheWholeCardLabelStaysAwayFromTheButtonAndTheOpenPanel) {
    CardRig rig;
    auto& drop = rig.editor->getPortPanel().cardDrop();
    const auto labelAt = [&](juce::Point<int> canvasPoint) {
        const auto screen = rig.canvas().localPointToGlobal(canvasPoint);
        rig.editor->beginConnectionDrag(rig.cardOf(kLfoUuid), 0, /*isInput*/ false, /*isMidi*/ false, {0, 0});
        rig.editor->dragConnection(screen);
        const auto text = drop.labelText();
        rig.editor->cancelLiveDragGestures();
        return text;
    };
    const auto title = rig.card().getPosition().translated(40, 12);
    EXPECT_TRUE(labelAt(title).isNotEmpty()) << "beside the button the whole card still takes the cable";
    EXPECT_TRUE(labelAt(rig.buttonPoint()).isEmpty()) << "the button offers the ring instead";

    rig.openPanel();
    auto* out = rig.cardOf(kOutUuid);
    out->setTopLeftPosition(rig.panel().getPosition());
    EXPECT_TRUE(labelAt(out->getBounds().getCentre()).isEmpty()) << "the card is under the panel";
}

TEST(SnapshotsCables, ADropOnAMacrosButtonIsRefusedUntilThereAreTwoSnapshotsThenOffersTheAxes) {
    macro_snapshot_test::FoldedMacro rig;
    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    const auto drop = [&] {
        synth::ui::test_hooks::snapTargetPickerHookForTest() = [&](auto p) { picker = std::move(p); };
        auto& button = rig.feature().button();
        rig.dropCable(rig.lfo(), button, button.getLocalBounds().toFloat().getCentre());
        synth::ui::test_hooks::snapTargetPickerHookForTest() = nullptr;
    };
    juce::StringArray said;
    rig.editor().onDropRefused = [&](const juce::String& text) { said.add(text); };
    drop();
    EXPECT_EQ(picker, nullptr);
    ASSERT_EQ(said.size(), 1);
    EXPECT_TRUE(said[0].containsIgnoreCase("two snapshots")) << said[0];
    EXPECT_EQ(rig.node(), nullptr) << "a refused drop makes no map";

    rig.addTwo();
    rig.click(rig.feature().button());
    drop();
    ASSERT_NE(picker, nullptr);
    EXPECT_EQ(picker->getVisibleItemTextsForTest(), (std::vector<juce::String>{"Snap X", "Snap Y"}));
    picker->chooseVisibleItemForTest(0);
    rig.tick();
    EXPECT_EQ(rig.feature().sourcesOn(0), 1);
    EXPECT_EQ(rig.feature().sourcesOn(1), 0);
}
