// TimelineTakeLanesTests.cpp: take lanes under an audio track (docs/timeline/take-comping.md) -- the Takes button and
// the lanes pushing the rows below them down, the swipe by the real mouse path and by keys, one undo step per swipe,
// the rebindable keys, the accessible names and a saved project that comes back with its takes. A real panel inside a
// MainComponent; an off-screen owner lands every fold at once, so positions are exact.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "AppUndoManager.h"
#include "MainComponent/MainComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TakeComp.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <cmath>
#include <gtest/gtest.h>
#include <optional>

using synth::TrackId;

namespace {
// The default toggle chord differs per platform (Ctrl+L on Mac, Ctrl+Alt+L elsewhere).
juce::KeyPress takeToggleKey() {
    const auto mods = ShortcutManager::hostDefaultsPlatform() == ShortcutManager::DefaultsPlatform::Mac
                          ? juce::ModifierKeys(juce::ModifierKeys::ctrlModifier)
                          : juce::ModifierKeys(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
    return juce::KeyPress('l', mods, 0);
}

struct TakeRig {
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    synth::ui::TimelinePanelComponent* panel = nullptr;
    TrackId track;
    int setId = 0;

    explicit TakeRig(bool withTakes = true) {
        mc.setSize(1400, 900);
        mc.newPatchForTest();
        mc.simulateAddAudioTrackClick();
        mc.simulateAddAudioTrackClick();
        panel = &mc.getTimelinePanel();
        panel->setSize(1400, 700);
        // The panel restores its snap division from the saved user settings, which another test on the same machine
        // may have changed; the swipe ends are whole beats only on a whole-beat grid, so pin it.
        panel->getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        panel->getViewState().snapEnabled = true;
        track = doc().getTracks()[0].id;
        if (withTakes)
            addTakes();
    }
    void addTakes() {
        std::vector<synth::Take> takes;
        for (int i = 0; i < 4; ++i)
            takes.push_back({"Audio/take-" + juce::String(i + 1) + ".wav", 0.0, 0.0, 8.0, {}});
        setId = synth::addTakeSet(doc(), track, takes, 0.5);
    }
    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    const synth::TakeSet& set() { return doc().getTrack(track)->takeSets.at(0); }
    synth::ui::TimelineTakeLanes& lanes() { return panel->takeLanes(); }
    void open() {
        lanes().setExpanded(track, true);
        lanes().landFoldForTest();
    }
    // A press, a drag and a release on lane `take` from beat `a` to beat `b` through the lane's own mouse handlers.
    void swipeByMouse(int take, double a, double b) {
        auto* body = lanes().bodyFor(track, setId, take);
        ASSERT_NE(body, nullptr);
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        // The panel's own beat-to-pixel mapping (its zoom can differ per platform), not a hard-coded 24 px a beat.
        const auto& view = panel->getViewState();
        const float xa = (float)juce::roundToInt(view.beatToX(a));
        const float xb = (float)juce::roundToInt(view.beatToX(b));
        body->mouseDown(makeTimelineMouseEvent(*body, {xa, 10.0f}, left, false, {xa, 10.0f}));
        body->mouseDrag(makeDragEvent(*body, {xb, 10.0f}, {xa, 10.0f}, left));
        body->mouseUp(makeDragEvent(*body, {xb, 10.0f}, {xa, 10.0f}, left));
    }
};

} // namespace

// Regression test for FRO2914: the take lanes used to sit under a 20 px "N takes" strip; now they start at the track's
// bottom edge and nothing is reserved while they are closed.
TEST(TimelineTakeLanesTests, TheLanesStartAtTheTrackEdgeAndPushTheRowsBelowDownAndFoldOpenAndShut) {
    TakeRig r(false);
    const int belowBefore = r.panel->getTrackHeaderAt(1)->getY();
    r.addTakes();
    using L = synth::ui::TimelineTakeLanes;
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore) << "closed lanes take no room: no summary row";
    EXPECT_EQ(r.lanes().blockHeight(r.track), 0);

    r.lanes().setExpanded(r.track, true);
    r.lanes().landFoldForTest();
    const auto* first = r.lanes().headerFor(r.track, r.setId, 0);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->getY(), r.panel->getTrackHeaderAt(0)->getBottom()) << "the first lane sits right under the row";
    EXPECT_EQ(r.lanes().bodyFor(r.track, r.setId, 0)->getY(),
              r.panel->getTrackHeaderAt(0)->getBottom() - (int)std::lround(r.panel->getViewState().trackScrollY));
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore + 4 * L::kRowHeight);
    r.lanes().setExpanded(r.track, false);
    r.lanes().landFoldForTest();
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore);
    EXPECT_FALSE(r.lanes().toggle(r.doc().getTracks()[1].id)) << "a track with no takes has nothing to show";
}

TEST(TimelineTakeLanesTests, ASwipeWithTheMousePicksTheTakeForThatRangeInOneUndoStep) {
    TakeRig r;
    r.open();
    ASSERT_EQ(r.set().comp.size(), 1u);
    EXPECT_EQ(r.set().comp[0].take, 3) << "the latest pass plays everywhere to begin with";
    const int clipsBefore = (int)r.doc().getTrack(r.track)->clips.size();

    r.swipeByMouse(1, 2.0, 4.0);
    ASSERT_EQ(r.set().comp.size(), 3u);
    EXPECT_EQ(r.set().comp[1], (synth::CompSegment{2.0, 4.0, 1}));
    EXPECT_EQ((int)r.doc().getTrack(r.track)->clips.size(), clipsBefore + 2) << "the stretch plays from its own clip";

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.set().comp.size(), 1u) << "one undo step takes the whole swipe back";
    EXPECT_EQ((int)r.doc().getTrack(r.track)->clips.size(), clipsBefore);
    ASSERT_TRUE(r.mc.getUndoManager().redo());
    EXPECT_EQ(r.set().comp.size(), 3u);
}

TEST(TimelineTakeLanesTests, ADragThatDoesNotMoveSwipesNothing) {
    TakeRig r;
    r.open();
    auto* body = r.lanes().bodyFor(r.track, r.setId, 0);
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    body->mouseDown(makeTimelineMouseEvent(*body, {50.0f, 10.0f}, left, false, {50.0f, 10.0f}));
    body->mouseUp(makeClickEvent(*body, {50.0f, 10.0f}, left));
    EXPECT_EQ(r.set().comp.size(), 1u);
}

TEST(TimelineTakeLanesTests, TheKeysMoveABarRangeAndSwipeIt) {
    TakeRig r;
    r.open();
    auto* body = r.lanes().bodyFor(r.track, r.setId, 0);
    const auto key = [](int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); };
    EXPECT_TRUE(
        body->keyPressed(key(juce::KeyPress::rightKey))); // the bar under the playhead (beats 0 to 4), one bar on
    ASSERT_TRUE(body->pendingRange().has_value());
    EXPECT_DOUBLE_EQ(body->pendingRange()->first, 4.0);
    EXPECT_DOUBLE_EQ(body->pendingRange()->second, 8.0);
    EXPECT_TRUE(body->keyPressed(key(juce::KeyPress::leftKey)));
    EXPECT_TRUE(body->keyPressed(key(juce::KeyPress::returnKey)));
    EXPECT_EQ(synth::takeAtBeat(r.set(), 1.0), 0) << "bar one now plays take 1";
    EXPECT_EQ(synth::takeAtBeat(r.set(), 6.0), 3);
    EXPECT_TRUE(body->keyPressed(key(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(body->pendingRange().has_value());
}

TEST(TimelineTakeLanesTests, TheRebindableKeysShowTheLanesStepThroughThemAndSwipeTheBarAtThePlayhead) {
    TakeRig r;
    r.panel->focusTrackRow(r.track);
    const auto ctrlL = takeToggleKey();
    ASSERT_TRUE(r.panel->keyPressed(ctrlL));
    EXPECT_TRUE(r.lanes().isExpanded(r.track));
    EXPECT_TRUE(r.panel->keyPressed(ctrlL));
    EXPECT_FALSE(r.lanes().isExpanded(r.track));

    r.open();
    const auto commandAlt = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
    r.lanes().bodyFor(r.track, r.setId, 1)->onFocused(); // the lane that took focus is the active one
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress(juce::KeyPress::returnKey, commandAlt, 0)));
    EXPECT_EQ(synth::takeAtBeat(r.set(), 1.0), 1) << "the bar under the playhead (beat 0) comes from take 2";
    EXPECT_EQ(synth::takeAtBeat(r.set(), 5.0), 3);
}

TEST(TimelineTakeLanesTests, KeepingTheCompositeDropsTheLanesAndLeavesTheClips) {
    TakeRig r;
    r.swipeByMouse(0, 0.0, 0.0); // no-op, lanes closed: keeps the rig honest about its first state
    r.open();
    r.swipeByMouse(1, 2.0, 4.0);
    const int clips = (int)r.doc().getTrack(r.track)->clips.size();
    ASSERT_TRUE(r.lanes().keepComposite(r.track));
    EXPECT_TRUE(r.doc().getTrack(r.track)->takeSets.empty());
    EXPECT_EQ((int)r.doc().getTrack(r.track)->clips.size(), clips);
    EXPECT_EQ(r.lanes().laneCount(r.track), 0);
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.doc().getTrack(r.track)->takeSets.size(), 1u);
}

TEST(TimelineTakeLanesTests, EveryCellHasAnAccessibleNameAndATooltip) {
    TakeRig r;
    r.open();
    auto* button =
        dynamic_cast<synth::ui::TrackTakesButton*>(r.panel->getTrackHeaderAt(0)->findChildWithID("trackTakesButton"));
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->getTitle().contains("4 takes")) << button->getTitle();
    EXPECT_TRUE(button->getTitle().startsWith("Hide takes")) << "open: the next press hides them";
    EXPECT_TRUE(button->getTooltip().isNotEmpty());
    for (int i = 0; i < 4; ++i) {
        auto* body = r.lanes().bodyFor(r.track, r.setId, i);
        auto* header = r.lanes().headerFor(r.track, r.setId, i);
        ASSERT_NE(body, nullptr);
        EXPECT_TRUE(body->getTitle().startsWith("Take " + juce::String(i + 1) + " of")) << body->getTitle();
        EXPECT_TRUE(body->getTooltip().isNotEmpty());
        EXPECT_NE(header->getTitle(), body->getTitle()) << "a scripted click finds the body by its own name";
        EXPECT_TRUE(body->getWantsKeyboardFocus());
    }
}

TEST(TimelineTakeLanesTests, AProjectLoadedWithTakesComesBackWithItsStripAndComp) {
    TakeRig r;
    r.swipeByMouse(0, 0.0, 0.0);
    r.open();
    r.swipeByMouse(2, 4.0, 8.0);
    const auto saved = r.doc().toVar();
    TakeRig fresh(false);
    ASSERT_TRUE(fresh.doc().fromVar(saved));
    ASSERT_EQ(fresh.doc().getTrack(r.track)->takeSets.size(), 1u);
    EXPECT_EQ(fresh.doc().getTrack(r.track)->takeSets[0].comp, r.doc().getTrack(r.track)->takeSets[0].comp);
    auto* button = fresh.panel->getTrackHeaderAt(0)->findChildWithID("trackTakesButton");
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->isVisible()) << "the Takes button shows on load";
    EXPECT_EQ(fresh.panel->getTrackHeaderAt(1)->getY(),
              fresh.panel->getTrackHeaderAt(0)->getY() + fresh.panel->getTrackHeaderAt(0)->getHeight())
        << "closed lanes reserve nothing";
}

// ---- The S on each lane: solo one take, press again for the composite. ----

namespace {
synth::ui::TakeSoloButton& soloOf(TakeRig& r, int take) {
    auto* header = r.lanes().headerFor(r.track, r.setId, take);
    EXPECT_NE(header, nullptr);
    return header->soloButton();
}

// A real press and release through the button's own mouse handlers, at its centre.
void clickByMouse(juce::Component& c) {
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    const auto centre = c.getLocalBounds().toFloat().getCentre();
    c.mouseDown(makeClickEvent(c, centre, left));
    c.mouseUp(makeClickEvent(c, centre, juce::ModifierKeys()));
}
} // namespace

TEST(TimelineTakeLanesTests, EachLaneHasAnSAtTheRightOfItsNameWithARealHitArea) {
    TakeRig r;
    r.open();
    for (int i = 0; i < 4; ++i) {
        auto* header = r.lanes().headerFor(r.track, r.setId, i);
        auto& solo = soloOf(r, i);
        EXPECT_TRUE(solo.isShowing() || solo.isVisible()) << "take " << i + 1;
        EXPECT_GE(solo.getWidth(), 20);
        EXPECT_GE(solo.getHeight(), 14);
        EXPECT_TRUE(header->getLocalBounds().contains(solo.getBounds()));
        EXPECT_GT(solo.getX(), header->getWidth() / 2) << "at the right, beside the take name";
        EXPECT_EQ(solo.getButtonText(), "S");
        EXPECT_EQ(solo.findColour(juce::TextButton::buttonOnColourId), synth::theme::themeOf(solo).colors.trackSoloOn)
            << "lit in the solo colour the track header's S uses, not the accent";
    }
}

TEST(TimelineTakeLanesTests, ARealClickOnTheSSolosThatTakeAndAnotherClickPlaysTheCompositeAgain) {
    TakeRig r;
    r.open();
    EXPECT_EQ(r.set().soloTake, -1);
    clickByMouse(soloOf(r, 1));
    EXPECT_EQ(r.set().soloTake, 1);
    EXPECT_TRUE(soloOf(r, 1).getToggleState()) << "its S is lit";
    EXPECT_FALSE(soloOf(r, 0).getToggleState());
    EXPECT_EQ(synth::clipsAsPlayed(*r.doc().getTrack(r.track)).size(), 1u);
    EXPECT_EQ(synth::clipsAsPlayed(*r.doc().getTrack(r.track))[0].assetRef, "Audio/take-2.wav");

    clickByMouse(soloOf(r, 3)); // another take replaces it: one soloed per set
    EXPECT_EQ(r.set().soloTake, 3);
    EXPECT_FALSE(soloOf(r, 1).getToggleState());
    EXPECT_TRUE(soloOf(r, 3).getToggleState());

    clickByMouse(soloOf(r, 3));
    EXPECT_EQ(r.set().soloTake, -1);
    EXPECT_FALSE(soloOf(r, 3).getToggleState());
}

TEST(TimelineTakeLanesTests, SpaceAndEnterOnAFocusedSToggleItAtOnce) {
    TakeRig r;
    r.open();
    auto& solo = soloOf(r, 2);
    EXPECT_TRUE(solo.getWantsKeyboardFocus()) << "Tab reaches it";
    EXPECT_FALSE(solo.getMouseClickGrabsKeyboardFocus()) << "a click never pulls the keys off the row";
    EXPECT_TRUE(solo.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_EQ(r.set().soloTake, 2);
    EXPECT_TRUE(solo.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(r.set().soloTake, -1);
}

TEST(TimelineTakeLanesTests, TheSoloKeyIsRebindableDefaultsToTAndSolosTheActiveLane) {
    ShortcutManager manager;
    manager.resetToDefaults();
    EXPECT_EQ(manager.getBinding("timelineSoloTake"), juce::KeyPress('t', juce::ModifierKeys(), 0));

    TakeRig r;
    r.open();
    r.panel->focusTrackRow(r.track);
    EXPECT_FALSE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0))) << "no lane is active yet";
    r.lanes().bodyFor(r.track, r.setId, 2)->onFocused();
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0)));
    EXPECT_EQ(r.set().soloTake, 2);
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0)));
    EXPECT_EQ(r.set().soloTake, -1) << "the same key again plays the composite";

    soloOf(r, 1).onFocused(); // focus on an S makes its lane the active one
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0)));
    EXPECT_EQ(r.set().soloTake, 1);
}

TEST(TimelineTakeLanesTests, TheSHasATooltipATitleAndAToggledStateForTheScreenReader) {
    TakeRig r;
    r.open();
    const auto trackName = r.doc().getTrack(r.track)->name;
    auto& solo = soloOf(r, 1);
    EXPECT_EQ(solo.getTitle(), "Solo Take 2 of " + trackName);
    EXPECT_EQ(solo.getTooltip(), "Solo this take (T)");
    EXPECT_TRUE(solo.isToggleable()) << "the screen reader gets on and off";
    EXPECT_FALSE(solo.getToggleState());
    r.lanes().toggleSolo(r.track, r.setId, 1);
    EXPECT_TRUE(solo.getToggleState());
}

TEST(TimelineTakeLanesTests, SoloIsOneUndoStepLikeTheTrackSoloAndIsSavedWithTheProject) {
    TakeRig r;
    r.open();
    clickByMouse(soloOf(r, 1));
    ASSERT_EQ(r.set().soloTake, 1);
    const auto saved = r.doc().toVar();
    TakeRig fresh(false);
    ASSERT_TRUE(fresh.doc().fromVar(saved));
    EXPECT_EQ(fresh.doc().getTrack(r.track)->takeSets[0].soloTake, 1) << "the audition state comes back with the file";

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.set().soloTake, -1);
    EXPECT_TRUE(r.mc.getUndoManager().redo());
    EXPECT_EQ(r.set().soloTake, 1);
}

TEST(TimelineTakeLanesTests, ACompClipOfASoloedSetDrawsTheTakeSoloHint) {
    TakeRig r;
    r.open();
    const auto& track = *r.doc().getTrack(r.track);
    const auto& comp = track.clips[0];
    EXPECT_EQ(synth::clipLabelOf(track, comp), comp.name);
    r.lanes().toggleSolo(r.track, r.setId, 1);
    EXPECT_EQ(synth::clipLabelOf(*r.doc().getTrack(r.track), r.doc().getTrack(r.track)->clips[0]), "Take 2 (solo)");
}

// The Takes button in a track header: its icon and count on one centre line at the default and the smallest header
// height, the key that does what the button does, the tooltip that names it, no summary row under the track, and the
// lit state following the lanes.
using synth::ui::TrackTakesButton;

namespace takes_button {
struct TakesRig {
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    synth::ui::TimelinePanelComponent* panel = nullptr;
    synth::TrackId track;

    explicit TakesRig(int takes = 3) {
        mc.setSize(1400, 900);
        mc.newPatchForTest();
        mc.simulateAddAudioTrackClick();
        mc.simulateAddAudioTrackClick();
        panel = &mc.getTimelinePanel();
        panel->setSize(1400, 700);
        track = mc.getTimelineDoc().getTracks()[0].id;
        std::vector<synth::Take> list;
        for (int i = 0; i < takes; ++i)
            list.push_back({"Audio/take-" + juce::String(i + 1) + ".wav", 0.0, 0.0, 8.0, {}});
        synth::addTakeSet(mc.getTimelineDoc(), track, list, 0.5);
    }
    synth::ui::TimelineTrackHeaderComponent& header() { return *panel->getTrackHeaderAt(0); }
    TrackTakesButton& button() {
        auto* b = dynamic_cast<TrackTakesButton*>(header().findChildWithID("trackTakesButton"));
        EXPECT_NE(b, nullptr);
        return *b;
    }
    synth::ui::TimelineTakeLanes& lanes() { return panel->takeLanes(); }
};

// The rows of the button's picture that hold ink (alpha over a third) in columns [x0, x1): first and last, or nothing.
std::optional<std::pair<int, int>> inkRows(const juce::Image& image, int x0, int x1) {
    int first = -1;
    int last = -1;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = std::max(0, x0); x < std::min(image.getWidth(), x1); ++x)
            if (image.getPixelAt(x, y).getAlpha() > 85) {
                first = first < 0 ? y : first;
                last = y;
            }
    return first < 0 ? std::nullopt : std::make_optional(std::make_pair(first, last));
}

void expectIconAndCountAligned(TakesRig& r, int headerHeight) {
    auto& header = r.header();
    header.setSize(header.getWidth(), headerHeight);
    auto& button = r.button();
    ASSERT_TRUE(button.isVisible());
    juce::Image image(juce::Image::ARGB, button.getWidth(), button.getHeight(), true);
    {
        juce::Graphics g(image);
        button.paintEntireComponent(g, true);
    }
    const auto layout = button.currentLayout();
    const int split = (int)std::floor(layout.icon.getRight()) + 1;
    const auto icon = inkRows(image, 0, split);
    ASSERT_TRUE(icon.has_value()) << "the icon draws at header height " << headerHeight;
    const double iconCentre = (icon->first + icon->second + 1) * 0.5;
    EXPECT_NEAR(iconCentre, button.getHeight() * 0.5, 1.0) << "the icon is centred in the button";
    if (!layout.showsCount) {
        EXPECT_FALSE(inkRows(image, split, image.getWidth()).has_value()) << "no digits where there is no room";
        return;
    }
    const auto count = inkRows(image, split, image.getWidth());
    ASSERT_TRUE(count.has_value());
    EXPECT_NEAR((count->first + count->second + 1) * 0.5, iconCentre, 1.0)
        << "icon and count share a vertical centre at header height " << headerHeight;
    EXPECT_NEAR(layout.icon.getCentreY(), layout.count.getCentreY(), 0.01);
}

} // namespace takes_button

using namespace takes_button;

TEST(TimelineTakesButtonTests, TheIconAndTheCountShareAVerticalCentreAtTheDefaultAndTheSmallestHeader) {
    TakesRig r;
    const int defaultHeight = r.header().getHeight();
    ASSERT_GT(defaultHeight, 0);
    expectIconAndCountAligned(r, defaultHeight);
    EXPECT_TRUE(r.button().currentLayout().showsCount) << "the default header reads the number";
    expectIconAndCountAligned(r, (int)std::lround(defaultHeight * 0.5)); // the smallest: half height
}

TEST(TimelineTakesButtonTests, TheNumberIsDroppedWhereItCannotBeReadAndTheTooltipSaysIt) {
    EXPECT_FALSE(TrackTakesButton::layoutFor(30, TrackTakesButton::kMinHeightForCount - 1, 3).showsCount);
    EXPECT_TRUE(TrackTakesButton::layoutFor(30, TrackTakesButton::kMinHeightForCount, 3).showsCount);
    TrackTakesButton button;
    button.setBounds(0, 0, 14, TrackTakesButton::kMinHeightForCount - 1);
    button.setTakes(3, false, "Vocal", "Ctrl+L");
    EXPECT_TRUE(button.getTooltip().contains("3 takes")) << button.getTooltip();
    button.setSize(30, 20);
    EXPECT_FALSE(button.getTooltip().contains("3 takes")) << "shown on the button, not repeated";
}

TEST(TimelineTakesButtonTests, TheToggleShortcutDefaultsToControlLAndTheTooltipNamesIt) {
    ShortcutManager manager;
    manager.setDefaultsPlatform(ShortcutManager::DefaultsPlatform::Mac);
    manager.resetToDefaults();
    const auto binding = manager.getBinding("timelineToggleTakeLanes");
    EXPECT_EQ(binding.getKeyCode(), (int)'l');
    EXPECT_EQ(binding.getModifiers().getRawFlags(), juce::ModifierKeys::ctrlModifier);

    TakesRig r;
    const auto hint = shortcutHintFor(&manager, "timelineToggleTakeLanes", {});
    ASSERT_TRUE(hint.isNotEmpty());
    TrackTakesButton button;
    button.setTakes(3, false, "Vocal", hint);
    EXPECT_TRUE(button.getTooltip().startsWith("Show takes")) << button.getTooltip();
    EXPECT_TRUE(button.getTooltip().contains(hint)) << button.getTooltip();
    EXPECT_TRUE(button.getTitle().startsWith("Show takes")) << button.getTitle();
    EXPECT_TRUE(button.getTitle().contains("3 takes")) << button.getTitle();
    button.setTakes(3, true, "Vocal", hint);
    EXPECT_TRUE(button.getTooltip().startsWith("Hide takes")) << button.getTooltip();
}

TEST(TimelineTakesButtonTests, TheButtonAndTheKeyDoTheSameAndNoSummaryRowSitsUnderTheTrack) {
    TakesRig r;
    auto& lanes = r.lanes();
    const int below = r.panel->getTrackHeaderAt(1)->getY();
    EXPECT_EQ(below, r.header().getBottom()) << "no summary row: the next track starts at the track's bottom edge";
    ASSERT_TRUE(r.button().isVisible());
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->findChildWithID("trackTakesButton"), nullptr)
        << "a track with no takes has no button";

    r.button().onClick();
    lanes.landFoldForTest();
    EXPECT_TRUE(lanes.isExpanded(r.track));
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below + 3 * synth::ui::TimelineTakeLanes::kRowHeight);
    EXPECT_EQ(lanes.headerFor(r.track, 1, 0) == nullptr ? -1 : lanes.headerFor(r.track, 1, 0)->getY(), below);
    EXPECT_FLOAT_EQ(r.button().getLit(), 1.0f) << "lit while open";
    EXPECT_TRUE(r.button().getToggleState());

    r.panel->focusTrackRow(r.track);
    ASSERT_TRUE(r.panel->keyPressed(takeToggleKey()));
    lanes.landFoldForTest();
    EXPECT_FALSE(lanes.isExpanded(r.track)) << "the key closes what the button opened";
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below);
    EXPECT_FLOAT_EQ(r.button().getLit(), 0.0f);

    ASSERT_TRUE(r.panel->keyPressed(takeToggleKey()));
    lanes.landFoldForTest();
    EXPECT_TRUE(lanes.isExpanded(r.track)) << "and opens it again, as the button does";
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below + 3 * synth::ui::TimelineTakeLanes::kRowHeight);
}

TEST(TimelineTakesButtonTests, TheButtonIsATabStopThatSpaceAndEnterPress) {
    TakesRig r;
    auto& button = r.button();
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    EXPECT_FALSE(button.getMouseClickGrabsKeyboardFocus());
    EXPECT_TRUE(button.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_TRUE(r.lanes().isExpanded(r.track));
    EXPECT_TRUE(button.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(r.lanes().isExpanded(r.track));
}
