// The drum machine's Tab walk: header, each drum's name, Mute and Solo, the open lanes and the lane chips.
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/DrumMachine/DrumRowLabels.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FadeVisibility.h"
#include <gtest/gtest.h>

using synth::ui::DrumMachineComponent;

namespace {

struct TabWalkFixture {
    synth::TimelineDoc doc;
    AppUndoManager undo;
    DrumMachineComponent grid;
    synth::ClipId clip;

    TabWalkFixture() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        clip = doc.addClip(doc.addTrack(synth::TrackKind::Midi, "Drums"), 0.0, 8.0, "Beat 1");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1600, 320); // wide enough for every header field
        grid.openClip(clip);
    }
    void addHit(int pitch, int step) {
        grid.setFocusCell({grid.rowOfPitch(pitch), step});
        grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    }
    const synth::Clip& c() { return *doc.getClip(clip); }
};

} // namespace

namespace {
// Tab and Shift+Tab as they reach the grid's walk: from the focused control's KeyListener chain on the grid.
struct HeaderWalk {
    TabWalkFixture& f;
    juce::Component* focused;
    juce::StringArray visited;

    explicit HeaderWalk(TabWalkFixture& fixture)
        : f(fixture)
        , focused(&fixture.grid) {
        f.grid.getTabWalk().setFocusHooksForTest({[this] { return focused; },
                                                  [this](juce::Component& to) {
                                                      focused = &to;
                                                      visited.add(to.getComponentID());
                                                  }});
    }
    int fullWalk() const { return (int)f.grid.getTabWalk().getStops().size() + 1; } // every stop, then the grid
    bool press(bool forward) {
        return f.grid.getTabWalk().keyPressed(
            juce::KeyPress(juce::KeyPress::tabKey,
                           forward ? juce::ModifierKeys::noModifiers : juce::ModifierKeys::shiftModifier, 0),
            &f.grid);
    }
    // An arrow that reached the grid's listener because the focused stop did not use it (or, with Alt, a stop that
    // does).
    bool arrow(bool right, int mods = juce::ModifierKeys::noModifiers) {
        return f.grid.getTabWalk().keyPressed(
            juce::KeyPress(right ? juce::KeyPress::rightKey : juce::KeyPress::leftKey, juce::ModifierKeys(mods), 0),
            &f.grid);
    }
};
const juce::StringArray kHeaderOrder{"drumBackChip",  "drumViewSwitch", "drumPlayClip", "drumHearNotes",
                                     "drumShowAll",   "drumGridStep",   "drumSwing",    "drumHumanise",
                                     "drumVariation", "drumIdeas"}; // Move is greyed: the clip has no hit

// The header, then each drum's name, M and S, then the lane chips and the picked drum's fields, then the grid again (no
// lane is open here).
juce::StringArray fullOrder(TabWalkFixture& f) {
    auto order = kHeaderOrder;
    for (int row = 0; row < f.grid.getLaneCount(); ++row) {
        const juce::String pitch(f.grid.getLanePitch(row));
        order.addArray({"drumRowName" + pitch, "drumRowMute" + pitch, "drumRowSolo" + pitch});
    }
    order.addArray({"drumLaneChips", "drumDensity", "drumChance", "drumMachineGrid"});
    return order;
}
} // namespace

// Regression test for FRO1047: Tab from the grid jumped to the next region, so no header control was reachable.
TEST(DrumMachineGridTest, TabFromTheGridWalksHeaderRowsAndChipsInScreenOrderThenLeaves) {
    TabWalkFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < walk.fullWalk(); ++i)
        ASSERT_TRUE(walk.press(true)) << "Tab " << i + 1 << " is claimed";
    EXPECT_EQ(walk.visited, fullOrder(f));
    EXPECT_EQ(walk.focused, &f.grid);
    EXPECT_FALSE(walk.press(true)) << "the Tab after a full walk goes on to the next region";
    EXPECT_TRUE(walk.press(true)) << "and the walk is ready again for the next visit";
}

// Regression test for FRO1549: the header is a bar of controls, so Left and Right step along it like the Timeline's and
// the Mixer's top bars.
TEST(DrumMachineGridTest, RightAndLeftOnAHeaderStopStepAlongTheHeaderAndTheEndsReturnToTheGrid) {
    TabWalkFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    EXPECT_FALSE(walk.arrow(true)) << "on the grid the arrows keep moving the focus cell";
    ASSERT_TRUE(walk.press(true)); // Clips, the first stop
    const auto order = fullOrder(f);
    for (int i = 1; i < order.size() - 1; ++i) {
        const bool onName = order[i - 1].startsWith("drumRowName"); // a name keeps Alt+Right for its drum's length
        ASSERT_TRUE(walk.arrow(true, (i % 2 == 0 && order[i - 1] != "drumLaneChips") || onName
                                         ? juce::ModifierKeys::noModifiers
                                         : juce::ModifierKeys::altModifier));
        EXPECT_EQ(walk.visited.strings.getLast(), order[i]) << "Right (or Alt+Right) steps to the next stop";
    }
    ASSERT_TRUE(walk.arrow(true, juce::ModifierKeys::altModifier));
    EXPECT_EQ(walk.focused, &f.grid) << "Right past the last stop hands focus back to the grid";
    EXPECT_TRUE(walk.press(true)) << "and the next Tab enters the header again, as after a fresh visit";
    EXPECT_EQ(walk.visited.strings.getLast(), "drumBackChip");
    ASSERT_TRUE(walk.arrow(false));
    EXPECT_EQ(walk.focused, &f.grid) << "Left before the first stop hands focus back to the grid";
}

// The drum/piano roll switch is a mode, not a value: the arrows on it walk the header (they used to select
// Piano roll and open it), and Return picks the other view.
TEST(DrumMachineGridTest, RightOnTheViewSwitchStepsAlongTheHeaderAndOnlyReturnOpensThePianoRoll) {
    TabWalkFixture f;
    f.grid.setComponentID("drumMachineGrid");
    int pianoRollRequests = 0;
    f.grid.onPianoRollRequested = [&](synth::ClipId) { ++pianoRollRequests; };
    HeaderWalk walk(f);
    ASSERT_TRUE(walk.press(true)); // Clips
    ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.visited.strings.getLast(), "drumViewSwitch");
    auto& sw = f.grid.getViewSwitch();
    for (const auto code : {juce::KeyPress::rightKey, juce::KeyPress::leftKey, juce::KeyPress::downKey,
                            juce::KeyPress::upKey, juce::KeyPress::endKey}) {
        EXPECT_FALSE(sw.keyPressed(juce::KeyPress(code))) << "the switch leaves the arrows to the header";
        EXPECT_EQ(sw.getSelectedIndex(), 0);
    }
    EXPECT_EQ(pianoRollRequests, 0);
    ASSERT_TRUE(walk.arrow(true)) << "the arrow the switch left steps to the next stop";
    EXPECT_EQ(walk.visited.strings.getLast(), "drumPlayClip");
    EXPECT_TRUE(sw.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(pianoRollRequests, 1) << "Return on the switch opens the piano roll";
    EXPECT_FALSE(sw.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space stays the transport's";
}

TEST(DrumMachineGridTest, LeftFromAHeaderStopStepsBackAndShiftedArrowsAreNotTheHeadersKeys) {
    TabWalkFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(walk.press(true)); // view switch, Play clip, Show all (skipped when greyed: then Grid)
    const auto at = walk.visited.strings.getLast();
    ASSERT_TRUE(walk.arrow(false));
    EXPECT_NE(walk.visited.strings.getLast(), at);
    EXPECT_EQ(walk.visited.strings.getLast(), kHeaderOrder[kHeaderOrder.indexOf(at) - 1]);
    EXPECT_FALSE(walk.arrow(true, juce::ModifierKeys::shiftModifier)) << "Shift+arrow is another action's chord";
}

TEST(DrumMachineGridTest, ShiftTabAfterAFullWalkGoesBackIntoTheHeader) {
    TabWalkFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < walk.fullWalk(); ++i)
        ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.focused, &f.grid);
    EXPECT_TRUE(walk.press(false)) << "Shift+Tab undoes the last Tab, it does not leave";
    EXPECT_EQ(walk.visited.strings.getLast(), "drumChance");
}

TEST(DrumMachineGridTest, ShiftTabFromTheGridWalksTheHeaderBackwards) {
    TabWalkFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < walk.fullWalk(); ++i)
        ASSERT_TRUE(walk.press(false));
    const auto order = fullOrder(f);
    juce::StringArray backwards;
    for (int i = order.size() - 2; i >= 0; --i)
        backwards.add(order[i]);
    backwards.add("drumMachineGrid");
    EXPECT_EQ(walk.visited, backwards);
    EXPECT_FALSE(walk.press(false));
}

TEST(DrumMachineGridTest, EveryStopHasANameAndATooltip) {
    TabWalkFixture f;
    const auto stops = f.grid.getTabWalk().getStops();
    ASSERT_EQ((int)stops.size(), fullOrder(f).size() - 1) << "the grid is the walk's last entry";
    for (auto* stop : stops) {
        SCOPED_TRACE(stop->getComponentID().toStdString());
        EXPECT_TRUE(stop->getTitle().isNotEmpty());
        auto* tip = dynamic_cast<juce::TooltipClient*>(stop);
        ASSERT_NE(tip, nullptr);
        EXPECT_TRUE(tip->getTooltip().isNotEmpty());
    }
    auto* play = stops[2];
    EXPECT_TRUE(dynamic_cast<juce::TooltipClient*>(play)->getTooltip().contains("Space")) << "names its shortcut";
}

TEST(DrumMachineGridTest, ReturnAndDeleteOnAFocusedHeaderControlDoNotEditTheGrid) {
    TabWalkFixture f;
    f.grid.setFocusCell({f.grid.rowOfPitch(38), 3});
    ASSERT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_EQ(f.c().notes.size(), 1u);
    HeaderWalk walk(f);
    ASSERT_TRUE(walk.press(true)); // on the view switch
    EXPECT_FALSE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    EXPECT_EQ(f.c().notes.size(), 1u) << "the focus cell's hit is untouched";
}

TEST(DrumMachineGridTest, OpeningAClipOrLosingFocusStartsTheWalkAgain) {
    TabWalkFixture f;
    HeaderWalk walk(f);
    for (int i = 0; i < walk.fullWalk(); ++i)
        ASSERT_TRUE(walk.press(true));
    f.grid.openClip(f.clip);
    EXPECT_TRUE(walk.press(true)) << "a newly opened clip's first Tab enters the header";
    for (int i = 1; i < walk.fullWalk(); ++i)
        ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.focused, &f.grid) << "a full walk again";
    f.grid.focusLost(juce::Component::focusChangedDirectly);
    EXPECT_TRUE(walk.press(true)) << "coming back to the grid, the first Tab enters the header";
}

namespace {
const juce::KeyPress kUp(juce::KeyPress::upKey), kDown(juce::KeyPress::downKey), kRight(juce::KeyPress::rightKey);
juce::KeyPress chord(int code, int mods) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }
constexpr int kAlt = juce::ModifierKeys::altModifier;
constexpr int kAltShift = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;

// Delivers a key the way the peer does: from the focused stop up to the grid, listeners before keyPressed.
bool send(HeaderWalk& walk, const juce::KeyPress& key) {
    auto& grid = walk.f.grid;
    for (auto* target = walk.focused; target != nullptr; target = target->getParentComponent()) {
        if (target == &grid && grid.getTabWalk().keyPressed(key, target))
            return true;
        if (target->keyPressed(key))
            return true;
        if (target == &grid)
            break;
    }
    return false;
}
juce::String focusedId(const HeaderWalk& walk) { return walk.focused->getComponentID(); }
void focusStop(HeaderWalk& walk, juce::Component* stop) {
    ASSERT_NE(stop, nullptr);
    walk.f.grid.getTabWalk().focusStop(*stop);
}
} // namespace

// Regression test for FRO3306: the row buttons and the lanes were reachable with the pointer only.
TEST(DrumMachineTabReach, AnOpenLaneIsAStopAndUpChangesItsHit) {
    TabWalkFixture f;
    f.addHit(36, 0);
    f.grid.setLaneShown(synth::ui::DrumLaneKind::Chance, true);
    HeaderWalk walk(f);
    auto& lane = f.grid.getLane(synth::ui::DrumLaneKind::Chance);
    for (int i = 0; i < walk.fullWalk() && walk.focused != &lane; ++i)
        ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.focused, &lane) << "Tab reaches the open lane";
    ASSERT_TRUE(send(walk, kDown));
    EXPECT_EQ(f.c().notes[0].chance, 95);
    send(walk, juce::KeyPress(juce::KeyPress::deleteKey));
    EXPECT_EQ(f.c().notes.size(), 1u) << "Delete on a lane never edits the grid's focus cell";
}

TEST(DrumMachineTabReach, AFoldedLaneIsNoStop) {
    TabWalkFixture f;
    for (auto* stop : f.grid.getTabWalk().getStops())
        EXPECT_FALSE(stop->getTitle().endsWith(" lane")) << stop->getTitle();
}

TEST(DrumMachineTabReach, UpAndDownStepToTheSameControlOfTheNextDrum) {
    TabWalkFixture f;
    HeaderWalk walk(f);
    auto& rows = f.grid.getRowLabels();
    const auto pitch = [&](int row) { return f.grid.getLanePitch(row); };
    focusStop(walk, rows.getMuteButton(pitch(0)));
    ASSERT_TRUE(send(walk, kDown));
    EXPECT_EQ(walk.focused, rows.getMuteButton(pitch(1)));
    ASSERT_TRUE(send(walk, kUp));
    ASSERT_TRUE(send(walk, kUp)) << "the first drum keeps the key";
    EXPECT_EQ(walk.focused, rows.getMuteButton(pitch(0)));
    ASSERT_TRUE(send(walk, kRight));
    EXPECT_EQ(walk.focused, rows.getSoloButton(pitch(0))) << "Right still walks the row";
}

TEST(DrumMachineTabReach, AltArrowsOnADrumsNameChangeThatDrumsLength) {
    TabWalkFixture f;
    HeaderWalk walk(f);
    auto* name = f.grid.getRowLabels().getNameButton(38);
    focusStop(walk, name);
    ASSERT_TRUE(send(walk, chord(juce::KeyPress::leftKey, kAlt)));
    EXPECT_EQ(walk.focused, name) << "the chord stays on the name";
    EXPECT_EQ(f.grid.getRowLength(38), f.grid.getStepCount() - 1);
    ASSERT_TRUE(send(walk, chord(juce::KeyPress::leftKey, kAltShift)));
    EXPECT_LT(f.grid.getRowLength(38), f.grid.getStepCount() - 1);
    EXPECT_EQ(f.grid.getRowLength(36), 0) << "no other drum moved";
}

TEST(DrumMachineTabReach, ARowScrolledOutOfViewComesIntoItWhenItTakesTheKeyboard) {
    TabWalkFixture f;
    f.grid.setSize(1000, 160);
    HeaderWalk walk(f);
    auto* name = f.grid.getRowLabels().getNameButton(f.grid.getLanePitch(f.grid.getLaneCount() - 1));
    focusStop(walk, name);
    EXPECT_GT(f.grid.getScrollYForTest(), 0.0);
    EXPECT_TRUE(f.grid.getRowLabels().getLocalBounds().contains(name->getBounds().reduced(0, 1)));
}

TEST(DrumMachineTabReach, HidingTheFocusedRowHandsTheKeyboardBackToTheGrid) {
    TabWalkFixture f;
    f.grid.setShowAllDrums(true);
    HeaderWalk walk(f);
    focusStop(walk, f.grid.getRowLabels().getNameButton(f.grid.getLanePitch(f.grid.getLaneCount() - 1)));
    f.grid.setShowAllDrums(false);
    EXPECT_EQ(walk.focused, &f.grid);
}
