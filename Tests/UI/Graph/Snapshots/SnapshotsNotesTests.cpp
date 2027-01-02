// "Notes move the ring" in the snapshots panel, by mouse: the mode with its Pitch cable, Smoothness and the keys are
// one undo step each, the section says why it is greyed, and the panel grows and shrinks with it.
#include "SnapshotsNotesCardRig.h"
#include "UI/Graph/GraphEditor/GraphEditorTypes.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"

using namespace snapshot_test;
using synth::ui::FadeVisibility;
using synth::ui::SnapshotsPanel;

namespace {

constexpr int kLowKey = 48, kHighKey = 52;

class NotesPitchCable : public ::testing::TestWithParam<const char*> {};

} // namespace

TEST_P(NotesPitchCable, ByHandMakesItInTheSameUndoStep) {
    NotesRig rig(GetParam());
    rig.open();
    ASSERT_EQ(rig.pitchCables(), 0);
    const int serial = rig.undo.getEditSerial();
    rig.clickMode(Mode::ByHand);
    EXPECT_EQ(rig.perNote().mode, Mode::ByHand);
    EXPECT_EQ(rig.pitchCables(), 8) << "one cable for each voice";
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    EXPECT_FALSE(rig.bar().isHintShown());

    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.perNote().mode, Mode::Off);
    EXPECT_EQ(rig.pitchCables(), 0);
    EXPECT_EQ(rig.bar().getModeSwitch().getSelectedIndex(), (int)Mode::Off);
    EXPECT_FALSE(rig.bar().isKeyRowShown());

    ASSERT_TRUE(rig.undo.redo());
    rig.tick();
    EXPECT_EQ(rig.perNote().mode, Mode::ByHand);
    EXPECT_EQ(rig.pitchCables(), 8);
    EXPECT_TRUE(rig.bar().isKeyRowShown());
}

// The cable must end on a jack the card draws, inside the card.
TEST_P(NotesPitchCable, EndsOnTheCardsPitchJack) {
    NotesRig rig(GetParam());
    rig.open();
    rig.clickMode(Mode::ByPitch);
    const int jack = rig.jackOf(rig.subject, PortRole::Pitch);
    ASSERT_GE(jack, 0);
    const auto centre = rig.card().getPortCenter(jack, true);
    EXPECT_TRUE(rig.card().getLocalBounds().contains(centre)) << centre.toString();
    int found = 0;
    for (const auto& cable : rig.editor.buildVisibleCables())
        if (cable.destNodeId == rig.subject.uid &&
            rig.module().mapInputChannel(cable.destChannel).role == PortRole::Pitch) {
            ++found;
            EXPECT_LT(cable.p2.getDistanceFrom((rig.card().getPosition() + centre).toFloat()), 12.0f);
        }
    EXPECT_GT(found, 0) << "no cable is drawn into the Pitch jack";
}

INSTANTIATE_TEST_SUITE_P(Modules, NotesPitchCable, ::testing::Values("Noise", "VCA", "ADSR", "Filter"),
                         [](const auto& info) { return std::string(info.param); });

TEST(SnapshotsNotes, RandomNeedsAPitchCableOnlyWhereANoteHasNoOtherWayIn) {
    NotesRig noise("Noise"), vca("VCA");
    noise.open(), vca.open();
    noise.clickMode(Mode::Random), vca.clickMode(Mode::Random);
    EXPECT_EQ(noise.pitchCables(), 8) << "a Noise hears of a note only through its pitch";
    EXPECT_EQ(vca.pitchCables(), 0);
    EXPECT_FALSE(vca.bar().isHintShown());
}

TEST(SnapshotsNotes, WithNoPitchSourceTheHintNamesTheModule) {
    NotesRig rig("Noise", /*withKeys*/ false);
    rig.open();
    rig.clickMode(Mode::ByHand);
    EXPECT_EQ(rig.perNote().mode, Mode::ByHand) << "the choice is kept";
    ASSERT_TRUE(rig.bar().isHintShown());
    EXPECT_TRUE(rig.bar().getHint().getText().contains("Noise's Pitch input")) << rig.bar().getHint().getText();
    EXPECT_FALSE(rig.bar().getHint().getText().contains("Filter"));
}

TEST(SnapshotsNotes, SmoothnessAndEveryKeyAreOneUndoStepEach) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByHand);
    int serial = rig.undo.getEditSerial();
    auto& slider = rig.bar().getSmoothness();
    const float middle = (float)slider.getHeight() * 0.5f;
    const float before = rig.perNote().smoothness;
    rig.drag(slider, {slider.getPositionOfValue(slider.getValue()), middle}, {60.0f, 0.0f});
    const float after = rig.perNote().smoothness;
    EXPECT_GT(after, before);
    EXPECT_EQ(rig.undo.getEditSerial(), ++serial);

    rig.clickKey(kLowKey);
    EXPECT_EQ(rig.perNote().keys[kLowKey], 0);
    EXPECT_EQ(rig.undo.getEditSerial(), ++serial);
    rig.clickKey(kLowKey);
    EXPECT_EQ(rig.perNote().keys[kLowKey], 1) << "the next snapshot";
    EXPECT_EQ(rig.undo.getEditSerial(), ++serial);

    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.bar().getKeyStrip().getShapeFor(kLowKey), 0) << "undo reaches the strip";
    ASSERT_TRUE(rig.undo.undo());
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_FLOAT_EQ(rig.perNote().smoothness, before);
    EXPECT_NEAR(slider.getValue(), before, 0.006);
}

TEST(SnapshotsNotes, DeletingASnapshotKeepsTheOtherKeysAndUndoBringsItsOwnBack) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByHand);
    rig.clickKey(kLowKey);
    rig.clickKey(kHighKey);
    rig.clickKey(kHighKey);
    ASSERT_EQ(rig.perNote().keys[kHighKey], 1);
    auto third = rig.snapshots().list();
    third.push_back(rig.snapshots().capture("Third")); // two are left after the delete, so the section stays
    rig.snapshots().setList(third);
    rig.tick();

    rig.panel().map().onDeleteDot(0);
    rig.tick();
    ASSERT_EQ(rig.snapshots().list().size(), 2u);
    EXPECT_EQ(rig.perNote().keys[kLowKey], synth::MorphPerNote::kUnassigned);
    EXPECT_EQ(rig.perNote().keys[kHighKey], 0) << "Right, which is the first now";
    EXPECT_EQ(rig.bar().getKeyStrip().getShapeFor(kHighKey), 0);
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.perNote().keys[kLowKey], 0);
    EXPECT_EQ(rig.bar().getKeyStrip().getShapeFor(kHighKey), 1);
}

// ---- greyed ----

TEST(SnapshotsNotes, PolyOffGreysThemWithTheReasonAndTheKeysStayWhereTheyAre) {
    NotesRig rig("Noise");
    rig.open();
    rig.clickMode(Mode::ByHand);
    const auto keysAt = rig.bar().getKeyStrip().getScreenBounds().getHeight();
    rig.editor.getPolyChain().polyPillClicked(rig.subject, false);
    rig.tick();
    auto& bar = rig.bar();
    EXPECT_TRUE(bar.isBlocked());
    EXPECT_EQ(bar.getHint().getText(), "Turn Poly on so each note can have its own snapshot.");
    EXPECT_TRUE(bar.isKeyRowShown()) << "By hand is still what is stored";
    EXPECT_EQ(bar.getKeyStrip().getScreenBounds().getHeight(), keysAt);
    EXPECT_FALSE(bar.getModeSwitch().isEnabled());
    rig.clickMode(Mode::Off);
    EXPECT_EQ(rig.perNote().mode, Mode::ByHand) << "a greyed switch takes no click";
    EXPECT_TRUE(bar.getTabStops().empty());

    ASSERT_TRUE(rig.undo.undo()); // Poly on again by hand would not bring back the cables that left with it
    rig.tick();
    EXPECT_EQ(rig.pitchCables(), 8);
    EXPECT_FALSE(bar.isBlocked());
    EXPECT_FALSE(bar.isHintShown());
    rig.clickMode(Mode::Off);
    EXPECT_EQ(rig.perNote().mode, Mode::Off);
}

TEST(SnapshotsNotes, AModuleWithoutVoicesSaysSo) {
    NotesRig rig("Delay");
    rig.open();
    EXPECT_TRUE(rig.bar().isVisible());
    EXPECT_TRUE(rig.bar().isBlocked());
    EXPECT_EQ(rig.bar().getHint().getText(), "This module plays all notes together.");
}

TEST(SnapshotsNotes, TheFiltersCustomTypeSaysItHasItsOwn) {
    NotesRig rig("Filter");
    rig.open();
    EXPECT_FALSE(rig.bar().isBlocked());
    *dynamic_cast<juce::AudioParameterChoice*>(&rig.param("filterType")) = FilterModule::kCustomTypeIndex;
    rig.tick();
    EXPECT_TRUE(rig.bar().isBlocked());
    EXPECT_TRUE(rig.bar().getHint().getText().startsWith("The Custom type has its own per-note settings"));
    NotesRig delay("Delay");
    delay.open();
    EXPECT_EQ(rig.bodyHeight(), delay.bodyHeight() + 16) << "a reason takes one line, or two where it needs them";
}

// ---- the panel's height ----

namespace {
class SnapshotsNotesMotion : public ::testing::Test {
protected:
    void SetUp() override {
        previous_ = synth::ui::animationMode();
        synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
        FadeVisibility::setAnimateOffScreenForTest(true);
    }
    void TearDown() override {
        FadeVisibility::setAnimateOffScreenForTest(false);
        synth::ui::setAnimationMode(previous_);
    }

private:
    synth::ui::AnimationMode previous_ = synth::ui::AnimationMode::followSystem;
};
} // namespace

TEST_F(SnapshotsNotesMotion, ThePanelGrowsForTheKeysFrameByFrameAndShrinksBack) {
    NotesRig rig("Noise");
    rig.open();
    const int without = rig.bodyHeight();
    EXPECT_GT(without, SnapshotsPanel::kBodyHeight) << "opened with the section already there";
    rig.clickMode(Mode::ByHand);
    int last = rig.bodyHeight();
    EXPECT_LE(last - without, 4) << "the click itself moves nothing";
    int largest = 0;
    for (float t = 0.05f; t < 1.0f; t += 0.05f) {
        FadeVisibility::stepAllForTest(t);
        largest = juce::jmax(largest, rig.bodyHeight() - last);
        EXPECT_GE(rig.bodyHeight(), last);
        last = rig.bodyHeight();
    }
    FadeVisibility::stepAllForTest(1.0f);
    const int with = rig.bodyHeight();
    EXPECT_GE(with - without, 40);
    EXPECT_LT(largest, (with - without) / 3) << "a step of the way in one frame is a jump";
    const auto keys = rig.panel().getLocalArea(&rig.bar().getKeyStrip(), rig.bar().getKeyStrip().getLocalBounds());
    EXPECT_LE(keys.getBottom(), rig.panel().getHeight() - SnapshotsPanel::kMargin) << "the keys fit in the panel";

    rig.clickMode(Mode::Off);
    FadeVisibility::stepAllForTest(0.5f);
    EXPECT_LT(rig.bodyHeight(), with);
    EXPECT_GT(rig.bodyHeight(), without);
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(rig.bodyHeight(), without);
}

TEST_F(SnapshotsNotesMotion, NearTheViewsBottomItGrowsUpwardsAndStaysInside) {
    NotesRig rig("Noise");
    const int viewBottom = 700;
    rig.editor.setSize(2600, viewBottom);
    auto& card = rig.card();
    card.setTopLeftPosition(card.getX(), viewBottom - card.getHeight() - 8);
    rig.open();
    const auto view = rig.editor.getVisibleCanvasRect();
    const auto bottom = [&] { return rig.panel().getBottom() - SnapshotsPanel::kMargin; };
    ASSERT_LE((float)bottom(), view.getBottom());
    ASSERT_GT((float)bottom() + 40.0f, view.getBottom()) << "no room under it, or this proves nothing";
    rig.clickMode(Mode::ByHand);
    int top = rig.panel().getY();
    for (float t = 0.1f; t < 1.05f; t += 0.1f) {
        FadeVisibility::stepAllForTest(juce::jmin(1.0f, t));
        EXPECT_LE((float)bottom(), view.getBottom());
        EXPECT_LE(rig.panel().getY(), top) << "never back down";
        EXPECT_LT(top - rig.panel().getY(), 25);
        top = rig.panel().getY();
    }
}

TEST_F(SnapshotsNotesMotion, TheSectionComesWithTheSecondSnapshot) {
    NotesRig rig("Noise");
    auto list = rig.snapshots().list();
    const auto second = list.back();
    list.pop_back();
    rig.snapshots().setList(list);
    rig.open();
    EXPECT_EQ(rig.bodyHeight(), SnapshotsPanel::kBodyHeight);
    EXPECT_FALSE(rig.bar().isVisible());
    list.push_back(second);
    rig.snapshots().setList(list);
    rig.tick();
    FadeVisibility::stepAllForTest(0.5f);
    const int half = rig.bodyHeight();
    EXPECT_GT(half, SnapshotsPanel::kBodyHeight);
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_GT(rig.bodyHeight(), half);
    EXPECT_TRUE(rig.bar().isVisible());
}

// ---- the card ----

// Every knob edit passes the same check as a stored snapshot; laying the card out for each would undo whatever moves
// its controls meanwhile. A knob set aside by hand tells: a layout puts it back.
TEST(SnapshotsNotes, AKnobEditLeavesTheCardsLayoutAloneAndTheLastSnapshotGoingLaysItOut) {
    NotesRig rig("Noise");
    juce::Slider* knob = nullptr;
    for (auto* child : rig.card().getChildren())
        if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && knob == nullptr)
            knob = slider;
    ASSERT_NE(knob, nullptr);
    const auto place = knob->getPosition();
    const auto aside = place.translated(5, 3);
    knob->setTopLeftPosition(aside);
    auto list = rig.snapshots().list();
    list[0].name = "Changed";
    rig.snapshots().setList(list);
    rig.tick();
    EXPECT_EQ(knob->getPosition(), aside) << "an edit laid the card out again";
    rig.snapshots().setList({});
    rig.tick();
    EXPECT_EQ(knob->getPosition(), place) << "the added jacks go, so the card is laid out";
}
