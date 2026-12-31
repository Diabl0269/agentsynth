// The snapshots panel by keyboard alone, with real keyboard focus in a real window: the header's Tab stop opens it onto
// the map, every edit has a key, and no edit or undo leaves the keys on a control that went away.
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "SnapshotsCardRig.h"
#include "SnapshotsNotesCardRig.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <algorithm>

using namespace snapshot_test;
using synth::test::real_keys::deliver;
using synth::test::real_keys::takeFocus;
using synth::ui::AnimationMode;

namespace {

const juce::KeyPress kTab(juce::KeyPress::tabKey);
const juce::KeyPress kShiftTab(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
const juce::KeyPress kReturnKey(juce::KeyPress::returnKey);
const juce::KeyPress kEscapeKey(juce::KeyPress::escapeKey);
const juce::KeyPress kDelete(juce::KeyPress::deleteKey);
const juce::KeyPress kRight(juce::KeyPress::rightKey);

juce::Component* focusedNow() { return juce::Component::getCurrentlyFocusedComponent(); }

// Runs with the fades landing at once and with them running: a map that is still fading out can take the keys back.
class SnapshotsKeys
    : public NeedsDisplayTest
    , public ::testing::WithParamInterface<AnimationMode> {
protected:
    void SetUp() override {
        previous_ = synth::ui::animationMode();
        NeedsDisplayTest::SetUp();
        if (!IsSkipped())
            synth::ui::setAnimationMode(GetParam());
    }
    void TearDown() override { synth::ui::setAnimationMode(previous_); }

    static void show(CardRig& rig) {
        rig.editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        rig.editor->setVisible(true);
    }
    static void press(CardRig& rig, const juce::KeyPress& key) {
        ASSERT_NE(focusedNow(), nullptr);
        deliver(*focusedNow(), key);
        rig.tick();
    }
    static bool isStop(CardRig& rig, const juce::Component* c) {
        const auto stops = rig.panel().tabStops();
        return std::find(stops.begin(), stops.end(), c) != stops.end();
    }

private:
    AnimationMode previous_ = AnimationMode::followSystem;
};

} // namespace

#define NEEDS_FOCUS(component)                                                                                         \
    if (!takeFocus(component))                                                                                         \
    GTEST_SKIP() << "this display hands no keyboard focus"

TEST_P(SnapshotsKeys, TheButtonIsAStopOfTheCardAndReturnOpensOntoTheMapAndEscComesBack) {
    CardRig rig;
    show(rig);
    auto& button = rig.feature().button();
    const auto stops = rig.card().getKeyboardControls();
    EXPECT_NE(std::find(stops.begin(), stops.end(), &button), stops.end()) << "a Tab walk of the card misses it";
    NEEDS_FOCUS(button);
    press(rig, kReturnKey);
    ASSERT_TRUE(rig.feature().isOpen());
    EXPECT_EQ(focusedNow(), rig.panel().map().getDotStop(0));
    press(rig, kEscapeKey);
    EXPECT_FALSE(rig.feature().isOpen());
    EXPECT_EQ(focusedNow(), &button);
}

TEST_P(SnapshotsKeys, OpeningKeepsTheKnobsOnTheSnapshotThatSounds) {
    CardRig rig;
    show(rig);
    const auto second = rig.snapshots().list()[1].position;
    rig.param("snapX").setValueNotifyingHost(second[0]);
    rig.param("snapY").setValueNotifyingHost(second[1]);
    rig.tick();
    ASSERT_EQ(rig.snapshots().editTarget(), 1);
    NEEDS_FOCUS(rig.feature().button());
    press(rig, kReturnKey);
    ASSERT_TRUE(rig.feature().isOpen());
    EXPECT_EQ(focusedNow(), rig.panel().map().getDotStop(1));
    EXPECT_EQ(rig.snapshots().editTarget(), 1) << "a knob turn would now change a snapshot nobody hears";
}

TEST_P(SnapshotsKeys, TabGoesRoundThePanelBothWays) {
    CardRig rig;
    show(rig);
    rig.openPanel();
    NEEDS_FOCUS(rig.panel().addButton());
    const auto stops = rig.panel().tabStops();
    for (size_t i = 1; i <= stops.size(); ++i) {
        press(rig, kTab);
        EXPECT_EQ(focusedNow(), stops[i % stops.size()]) << "stop " << i;
    }
    for (size_t i = stops.size(); i-- > 0;) {
        press(rig, kShiftTab);
        EXPECT_EQ(focusedNow(), stops[i]) << "backwards, stop " << i;
    }
}

TEST_P(SnapshotsKeys, AFullMapsAddIsNoStopAndTabStillGoesRound) {
    CardRig rig;
    show(rig);
    rig.openPanel();
    auto& add = rig.panel().addButton();
    NEEDS_FOCUS(add);
    for (int guard = 0; add.isEnabled() && guard < 200; ++guard) {
        ASSERT_EQ(focusedNow(), &add) << "Add keeps the keys while there is room";
        press(rig, kReturnKey);
    }
    ASSERT_FALSE(add.isEnabled());
    ASSERT_NE(focusedNow(), nullptr) << "the last add dropped the keys";
    EXPECT_TRUE(isStop(rig, focusedNow()));
    const auto stops = rig.panel().tabStops();
    EXPECT_EQ(std::find(stops.begin(), stops.end(), &add), stops.end());
    ASSERT_TRUE(takeFocus(rig.panel().closeButton()));
    press(rig, kTab);
    EXPECT_EQ(focusedNow(), stops.front()) << "Tab stuck on Close";
    press(rig, kShiftTab);
    EXPECT_EQ(focusedNow(), &rig.panel().closeButton());
}

TEST_P(SnapshotsKeys, ArrowsAndDeleteOnADotAreOneUndoStepEach) {
    CardRig rig;
    show(rig);
    rig.openPanel();
    auto& map = rig.panel().map();
    NEEDS_FOCUS(*map.getDotStop(0));
    const auto before = rig.json();
    press(rig, kRight);
    EXPECT_GT(map.getDots()[0].x, 0.0f);
    EXPECT_NE(rig.json(), before);
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.json(), before);
    EXPECT_FALSE(rig.undo.canUndo());
    ASSERT_TRUE(takeFocus(*map.getDotStop(0)));
    press(rig, kDelete);
    EXPECT_EQ(rig.names().size(), 1);
    EXPECT_TRUE(isStop(rig, focusedNow()));
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.json(), before);
}

TEST_P(SnapshotsKeys, F2RenamesADotAndReturnKeepsTheKeysOnIt) {
    CardRig rig;
    show(rig);
    rig.openPanel();
    auto& map = rig.panel().map();
    NEEDS_FOCUS(*map.getDotStop(0));
    press(rig, juce::KeyPress(juce::KeyPress::F2Key));
    auto* box = dynamic_cast<juce::TextEditor*>(focusedNow());
    ASSERT_NE(box, nullptr) << "F2 opens the name box";
    box->setText("Quiet", true);
    press(rig, kReturnKey);
    EXPECT_EQ(rig.names()[0], "Quiet");
    EXPECT_EQ(focusedNow(), map.getDotStop(0));
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_EQ(rig.names()[0], "Dry");
}

TEST_P(SnapshotsKeys, DeletingEveryDotEndsOnAdd) {
    CardRig rig;
    show(rig);
    rig.openPanel();
    auto& map = rig.panel().map();
    NEEDS_FOCUS(*map.getDotStop(0));
    press(rig, kDelete);
    ASSERT_EQ(rig.names().size(), 1);
    ASSERT_TRUE(takeFocus(*map.getDotStop(0)));
    press(rig, kDelete);
    ASSERT_EQ(rig.names().size(), 0);
    EXPECT_EQ(focusedNow(), &rig.panel().addButton());
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(map.isVisible());
    EXPECT_EQ(focusedNow(), &rig.panel().addButton()) << "also once the map has faded";
    press(rig, kReturnKey);
    EXPECT_EQ(rig.names().size(), 1) << "Return adds again";
}

TEST_P(SnapshotsKeys, AnUndoThatTakesTheFocusedControlAwayKeepsTheKeysInThePanel) {
    CardRig rig(/*bare*/ true);
    show(rig);
    rig.openPanel();
    auto& panel = rig.panel();
    NEEDS_FOCUS(panel.addButton());
    press(rig, kReturnKey);
    press(rig, kReturnKey);
    ASSERT_EQ(rig.names().size(), 2);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    const auto undoFrom = [&](juce::Component& control, const char* what) {
        ASSERT_TRUE(takeFocus(control)) << what;
        ASSERT_TRUE(rig.undo.undo()) << what;
        rig.tick();
        ASSERT_NE(focusedNow(), nullptr) << what;
        EXPECT_TRUE(isStop(rig, focusedNow())) << what << " left the keys on " << focusedNow()->getComponentID();
    };
    undoFrom(panel.knob(0), "Snap X with one snapshot left");
    undoFrom(*panel.map().getDotStop(0), "the only dot");
    EXPECT_EQ(focusedNow(), &panel.addButton());
}

// The notes' section: its stops come after the ring's knobs and before Close, every edit has a key, and the keys are
// never left on a row that went.
TEST_P(SnapshotsKeys, TheNotesAreSetByKeysAlone) {
    NotesRig rig("Noise");
    rig.editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    rig.open();
    auto& bar = rig.bar();
    const auto press = [&](const juce::KeyPress& key) {
        ASSERT_NE(focusedNow(), nullptr);
        deliver(*focusedNow(), key);
        rig.tick();
    };
    NEEDS_FOCUS(rig.panel().depthToggle());
    press(kTab);
    ASSERT_EQ(focusedNow(), &bar.getModeSwitch());
    press(kRight);
    ASSERT_EQ(rig.perNote().mode, Mode::ByHand);
    EXPECT_EQ(rig.pitchCables(), 8);
    press(kTab);
    ASSERT_EQ(focusedNow(), &bar.getSmoothness());
    const float before = rig.perNote().smoothness;
    press(kRight);
    EXPECT_GT(rig.perNote().smoothness, before);
    press(kTab);
    ASSERT_EQ(focusedNow(), &bar.getOctaveDown());
    press(kTab);
    ASSERT_EQ(focusedNow(), &bar.getKeyStrip());
    press(kRight);
    press(juce::KeyPress(juce::KeyPress::spaceKey));
    EXPECT_EQ(rig.perNote().keys[(size_t)bar.getKeyStrip().getFocusedNote()], 0);
    press(kTab);
    ASSERT_EQ(focusedNow(), &bar.getOctaveUp());
    press(kTab);
    ASSERT_EQ(focusedNow(), &rig.panel().closeButton());
    press(kShiftTab);
    press(kShiftTab);
    ASSERT_EQ(focusedNow(), &bar.getKeyStrip());

    // The key, Smoothness, then the mode with its row and cable: the keys go to the switch that brought the row.
    ASSERT_TRUE(rig.undo.undo());
    ASSERT_TRUE(rig.undo.undo());
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    ASSERT_EQ(rig.perNote().mode, Mode::Off);
    EXPECT_EQ(focusedNow(), &bar.getModeSwitch());
}

TEST_P(SnapshotsKeys, PolyGoingOffTakesTheKeysOutOfTheGreyedNotes) {
    NotesRig rig("Noise");
    rig.editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    rig.open();
    NEEDS_FOCUS(rig.bar().getSmoothness());
    synth::setProcessorPoly(&rig.module(), false);
    rig.tick();
    const auto stops = rig.panel().tabStops();
    ASSERT_NE(focusedNow(), nullptr);
    EXPECT_NE(std::find(stops.begin(), stops.end(), focusedNow()), stops.end())
        << "the keys are on " << focusedNow()->getComponentID();
}

INSTANTIATE_TEST_SUITE_P(Motion, SnapshotsKeys, ::testing::Values(AnimationMode::off, AnimationMode::full),
                         [](const auto& info) { return info.param == AnimationMode::off ? "Off" : "Full"; });
