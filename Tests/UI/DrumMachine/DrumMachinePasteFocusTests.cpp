// Paste in the drum machine lands where the focus moved: as many drums up or down as the keys went since the copy,
// from the focused step. Everything is driven with real key events.

#include "../../App/FocusArbitration/FocusArbitrationTestFixture.h"
#include "../../TestWait.h"
#include "../Layout/NativeWindowTestGuard.h"
#include "../Layout/ReachSweepPress.h"
#include "../PianoRoll/PianoRollTestHelpers.h"
#include "DrumDocFollower.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

using synth::ui::DrumMachineComponent;

namespace {

constexpr int kKick = 36, kSnare = 38, kClap = 39, kHat = 42;

// The bottom panel's visibility is saved, and each test toggles it open: without a reset the next test in the same
// process would toggle it shut.
struct HiddenBottomDock {
    HiddenBottomDock() { resetBottomDockVisibleKey(); }
    ~HiddenBottomDock() { resetBottomDockVisibleKey(); }
};

// One 4/4 bar at 1/16 on the default rows (Kick, Snare, Clap, Closed hat, ...).
struct PasteFixture : ::testing::Test {
    HiddenBottomDock hiddenDock; // before mc, which reads the saved visibility as it is built
    MainComponent mc{std::make_unique<FocusMockProvider>()};
    ClipId clip, other;

    void SetUp() override {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        pinSnapOff(mc);
        auto& doc = mc.getTimelineDoc();
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, 4.0, "Beat 1");
        other = doc.addClip(track, 4.0, 4.0, "Beat 2");
        open(clip);
        mc.simulateToggleBottomPanelClick();
        mc.setFocusedComponentOverrideForTest(&drum());
    }
    DrumMachineComponent& drum() { return mc.getTimelinePanel().getDrumMachine(); }
    void open(ClipId id) {
        mc.getTimelinePanel().openDrumMachine(id);
        ASSERT_TRUE(drum().isOpen());
    }
    void add(int pitch, int step) {
        mc.getTimelineDoc().addNote(clip, synth::MidiNote{{}, step * 0.25, 0.25, pitch, 100, 1});
        drum().refreshFromDoc();
    }
    void key(int code, int mods = 0) { drum().keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
    void command(char letter) {
        mc.keyPressed(juce::KeyPress(letter, juce::ModifierKeys(juce::ModifierKeys::commandModifier), 0));
        synth::test::flushMessageQueue();
    }
    void right(int times) {
        for (int i = 0; i < times; ++i)
            key(juce::KeyPress::rightKey);
    }
    void down(int times) {
        for (int i = 0; i < times; ++i)
            key(juce::KeyPress::downKey);
    }
    // Focus on the given cell by keys alone.
    void goTo(int row, int step) {
        for (int i = 0; i < 16; ++i)
            key(juce::KeyPress::upKey);
        key(juce::KeyPress::homeKey);
        down(row);
        right(step);
    }
    // Kick at step 0 and Snare at step 1, boxed downward so the focus ends on the lower drum.
    void copyKickAndSnare() {
        add(kKick, 0);
        add(kSnare, 1);
        goTo(0, 0);
        key(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier);
        key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier);
        command('c');
    }
    std::set<std::pair<int, int>> hits(ClipId id) {
        std::set<std::pair<int, int>> found;
        for (const auto& note : mc.getTimelineDoc().getClip(id)->notes)
            found.emplace(note.pitch, static_cast<int>(std::floor(note.startBeat / 0.25 + 1.0e-6)));
        return found;
    }
};

using Hits = std::set<std::pair<int, int>>;

} // namespace

// Regression test for FRO3380: the paste followed the focus sideways only, so it went back to the copied rows.
TEST_F(PasteFixture, PasteLandsAsManyDrumsDownAsTheFocusMovedAsOneUndoStep) {
    copyKickAndSnare();
    down(2);
    right(3); // from Snare step 1 to Closed hat step 4
    command('v');
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}, {kClap, 4}, {kHat, 5}}));
    command('z');
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}}));
}

TEST_F(PasteFixture, MovingOnlySidewaysKeepsTheDrumsAndRepeatedPasteDoesNotDrift) {
    copyKickAndSnare();
    right(3);
    command('v');
    right(4);
    command('v');
    command('v');
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}, {kKick, 4}, {kSnare, 5}, {kKick, 8}, {kSnare, 9}}));
}

TEST_F(PasteFixture, DuplicateStaysOnItsDrumsAndDoesNotMoveTheNextPaste) {
    copyKickAndSnare();
    command('d');
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}, {kKick, 2}, {kSnare, 3}}));
    right(6);
    command('v');
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}, {kKick, 2}, {kSnare, 3}, {kKick, 8}, {kSnare, 9}}));
}

TEST_F(PasteFixture, HitsPushedPastTheLastDrumAreLeftOutAndSaidSo) {
    copyKickAndSnare();
    const int last = drum().getLaneCount() - 1;
    goTo(last, 4);
    command('v');
    const int lastPitch = drum().getLanePitch(last);
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}, {drum().getLanePitch(last - 1), 4}, {lastPitch, 5}}))
        << "the focus was on the lower drum of the box, so both fit";
    command('z');

    goTo(0, 4); // one row above the copy's focus: the Kick's hit has no row to go to
    command('v');
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}, {kKick, 5}}));
    EXPECT_EQ(drum().getLastAnnouncement(), "Pasted 1 hit, 1 left out past the first row");
}

TEST_F(PasteFixture, NothingPastedIsSaidAndLeavesNoUndoStep) {
    add(kKick, 0);
    add(kSnare, 1);
    goTo(0, 0);
    key(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier);
    key(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier);
    command('c'); // the focus ends on the Snare
    goTo(0, 15);
    command('v'); // the Kick goes above the grid and the Snare's step is past the clip
    EXPECT_EQ(hits(clip), (Hits{{kKick, 0}, {kSnare, 1}}));
    EXPECT_TRUE(drum().getLastAnnouncement().startsWith("Nothing pasted")) << drum().getLastAnnouncement();
}

TEST_F(PasteFixture, AnotherClipOpensOnTheCopiedDrumSoNotMovingKeepsTheDrums) {
    copyKickAndSnare();
    open(other);
    EXPECT_EQ(drum().getFocusCell().row, drum().rowOfPitch(kSnare));
    right(1);
    command('v');
    EXPECT_EQ(hits(other), (Hits{{kKick, 1}, {kSnare, 2}}));
    command('z');
    down(2);
    command('v');
    EXPECT_EQ(hits(other), (Hits{{kClap, 1}, {kHat, 2}}));
}

TEST_F(PasteFixture, ACopiedDrumThatIsGonePastesOnItsOwnDrum) {
    constexpr int kRide = 51; // not a default row: it has one only while it holds a hit
    add(kRide, 2);
    drum().setFocusCell({drum().rowOfPitch(kRide), 2});
    command('c');
    open(other);
    ASSERT_LT(drum().rowOfPitch(kRide), 0);
    down(3);
    command('v');
    EXPECT_EQ(hits(other), (Hits{{kRide, 0}}));
}

TEST_F(PasteFixture, CutThenPasteMovesWithTheFocus) {
    add(kKick, 0);
    goTo(0, 0);
    command('x');
    down(1);
    right(2);
    command('v');
    EXPECT_EQ(hits(clip), (Hits{{kSnare, 2}}));
}

namespace {

using synth::test::real_keys::deliver;
using synth::test::real_keys::takeFocus;

constexpr int kCmd = juce::ModifierKeys::commandModifier;
constexpr int kShift = juce::ModifierKeys::shiftModifier;

juce::KeyPress chord(int code, int mods = kCmd) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }

// Shortcuts that edit: none of them says the keyboard is being used to move about.
const std::pair<const char*, juce::KeyPress> kEditChords[] = {{"copy", chord('c')},
                                                              {"paste", chord('v')},
                                                              {"duplicate", chord('d')},
                                                              {"undo", chord('z')},
                                                              {"redo", chord('z', kCmd | kShift)}};

// ---- Which key chords bring the focus marks back after a mouse press (UI/Layout/FocusVisible.h), in the drum grid,
// the piano roll and the timeline's clips, by real presses and keys in a MainComponent window.
struct ChordFixture : ::testing::Test {
    struct HiddenBottomDock {
        HiddenBottomDock() { resetBottomDockVisibleKey(); }
        ~HiddenBottomDock() { resetBottomDockVisibleKey(); }
    } hiddenDock;
    const synth::test::reach::IgnoreWindowOrder ignoreWindowOrder;
    std::optional<MainComponent> mc;
    ClipId clip;

    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        mc.emplace(std::make_unique<FocusMockProvider>());
        pinSnapOff(*mc);
        auto& doc = mc->getTimelineDoc();
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, 4.0, "Beat 1");
        doc.addNote(clip, synth::MidiNote{{}, 0.0, 0.25, 36, 100, 1});
        mc->setSize(1400, 900);
        mc->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        mc->setVisible(true);
        mc->simulateToggleBottomPanelClick();
        synth::test::flushMessageQueue();
    }
    void TearDown() override {
        synth::ui::resetFocusVisibleForTest();
        mc.reset();
    }
    synth::ui::TimelinePanelComponent& panel() { return mc->getTimelinePanel(); }

    // Focus on `editor` and a left press on it, which hides the marks. False when this machine gives no focus.
    bool press(juce::Component& editor, juce::Point<int> at) {
        if (!takeFocus(editor))
            return false;
        juce::String error;
        EXPECT_TRUE(synth::testmode::click(editor, at, synth::testmode::Button::left, 1, juce::ModifierKeys(), error))
            << error;
        synth::test::flushMessageQueue();
        EXPECT_FALSE(synth::ui::focusMarksShown());
        return true;
    }
    static void send(juce::Component& editor, const juce::KeyPress& key) {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        deliver(focused != nullptr ? *focused : editor, key);
    }

    // Every edit chord keeps a hidden ring hidden, an arrow brings it back, and the chords then leave it showing.
    void expectEditChordsLeaveTheMarks(juce::Component& editor, juce::Point<int> at) {
        if (!press(editor, at))
            GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
        for (const auto& [name, key] : kEditChords) {
            send(editor, key);
            EXPECT_FALSE(synth::ui::focusMarksShown()) << name << " after a mouse press";
        }
        send(editor, juce::KeyPress(juce::KeyPress::rightKey));
        EXPECT_TRUE(synth::ui::focusMarksShown()) << "an arrow";
        for (const auto& [name, key] : kEditChords) {
            send(editor, key);
            EXPECT_TRUE(synth::ui::focusMarksShown()) << name << " with the ring showing";
        }
    }
    synth::ui::DrumMachineComponent& openDrumMachine() {
        panel().openDrumMachine(clip);
        synth::test::flushMessageQueue();
        return panel().getDrumMachine();
    }
};

} // namespace

// Regression test for FRO3372: undoing a mouse edit put a focus ring on the hit. Regression test for FRO3518: so did
// copying and duplicating, which showed as an outlined empty cell by the copy.
TEST_F(ChordFixture, EditShortcutsOnTheDrumGridLeaveTheMarksAsTheyAre) {
    auto& drum = openDrumMachine();
    expectEditChordsLeaveTheMarks(drum, drum.getLocalBounds().getCentre());
}

TEST_F(ChordFixture, EditShortcutsOnThePianoRollLeaveTheMarksAsTheyAre) {
    panel().openPianoRoll(clip);
    synth::test::flushMessageQueue();
    auto& roll = panel().getPianoRoll();
    expectEditChordsLeaveTheMarks(roll, roll.getLocalBounds().getCentre());
}

TEST_F(ChordFixture, EditShortcutsOnTimelineClipsLeaveTheMarksAsTheyAre) {
    expectEditChordsLeaveTheMarks(panel().getClipLaneArea(), {20, 12});
}

// A Cmd chord that moves about is keyboard navigation: arrows inside an editor, and the jumps to a region or a tab.
TEST_F(ChordFixture, NavigationChordsAndRegionJumpsBringTheMarksBack) {
    const std::pair<const char*, juce::KeyPress> moves[] = {
        {"Cmd+Right in the drum grid", chord(juce::KeyPress::rightKey)},
        {"Cmd+Up in the drum grid", chord(juce::KeyPress::upKey)},
        {"Alt+Right", chord(juce::KeyPress::rightKey, juce::ModifierKeys::altModifier)},
        {"Focus Timeline", chord('t', kCmd | kShift)},
        {"Focus Library", chord('l', kCmd | kShift)},
        {"Focus Main View", chord('0')},
        {"Show Tab 1", chord('1')}};
    for (const auto& [name, key] : moves) {
        auto& drum = openDrumMachine();
        if (!press(drum, drum.getLocalBounds().getCentre()))
            GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
        send(drum, key);
        EXPECT_TRUE(synth::ui::focusMarksShown()) << name;
    }
}
