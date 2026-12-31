// TimelineTrackFreezeTests.cpp: freezing a track from the timeline (docs/timeline/freeze.md) -- the chip on the track
// header, the rebindable key, the row menu, the look that eases in and out, and the lock that keeps a frozen track's
// clips from every gesture and says why. Real hand-built mouse and key events on a real panel inside a MainComponent;
// the render runs behind its timer exactly as it does in the app, with no progress window.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "../SourceScan.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentRenderToAudio.h"
#include "MainComponent/ToastHost.h"
#include "ProjectBundle.h"
#include "ShortcutManager/ShortcutManager.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/FrozenTrackLook.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackFreezeButton.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <regex>

using synth::TrackId;
using synth::ui::TimelineClipLaneArea;
using synth::ui::TimelineTrackHeaderComponent;
using synth::ui::TrackFreezeUi;

namespace {

const juce::KeyPress kFreezeKey(
    'f', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);

// Delivers a key the way JUCE does: to the focused component, then up its parents until one handles it.
bool dispatchKeyFrom(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* component = &focused; component != nullptr; component = component->getParentComponent())
        if (component->keyPressed(key))
            return true;
    return false;
}

// Puts the animation preferences back whatever a test did to them.
struct MotionScope {
    synth::ui::AnimationMode saved = synth::ui::animationMode();
    ~MotionScope() {
        synth::ui::setAnimationMode(saved);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
};

class TrackFreezeUiTest : public ::testing::Test {
protected:
    void SetUp() override {
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(false);
        bundleDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("agentsynth_freeze_ui_" + juce::Uuid().toString() + ".agsproj");
        bundleDir.deleteRecursively();
        mc = std::make_unique<MainComponent>(std::make_unique<MidiRemoteMockProvider>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->getGraphEditor().newPatch();
        mc->getGraphEditor().addModuleAtCanvasPosition("Poly MIDI", {200, 200}, {});
        panel = &mc->getTimelinePanel();
        panel->setSize(1400, 700);
        EXPECT_TRUE(mc->saveProjectForTest(bundleDir)) << "a freeze writes its file into the project";
    }
    void TearDown() override {
        mc.reset();
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(true);
        bundleDir.deleteRecursively();
    }

    synth::TimelineDoc& doc() { return mc->getTimelineDoc(); }
    const synth::Track* track(TrackId id) { return doc().getTrack(id); }
    juce::String status() { return mc->getStatusBar().getTransientMessageForTest(); }
    // A refusal is a warning toast over the timeline, never a status-bar line (docs/timeline/freeze.md).
    juce::String refusal() {
        EXPECT_EQ(mc->getToastHostForTest().view().getSeverityForTest(), synth::ui::ToastComponent::Severity::warning);
        return mc->getToastHostForTest().view().getMessageForTest();
    }
    bool isFrozen(TrackId id) { return track(id)->freeze.active(); }

    // An Oscillator instrument track holding one clip over beats 0..8 with two notes, so the render has sound.
    TrackId addLead() {
        mc->simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
        const auto id = doc().getTracks().back().id;
        const auto clip = doc().addClip(id, 0.0, 8.0, "Riff");
        for (const double beat : {0.0, 4.0}) {
            synth::MidiNote note;
            note.startBeat = beat;
            note.lengthBeats = 2.0;
            note.pitch = 60;
            EXPECT_TRUE(doc().addNote(clip, note).isValid());
        }
        return id;
    }
    synth::ClipId clipOf(TrackId id) { return track(id)->clips.front().id; }
    TimelineTrackHeaderComponent* header(TrackId id) {
        for (int i = 0; i < (int)doc().getTracks().size(); ++i)
            if (doc().getTracks()[(size_t)i].id == id)
                return panel->getTrackHeaderAt(i);
        return nullptr;
    }
    void pumpUntilIdle() {
        const auto deadline = juce::Time::getMillisecondCounter() + 60000;
        while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        ASSERT_TRUE(MainComponentRenderToAudio::isIdleForTest(*mc));
    }
    // A real click on the header's chip: found by hit testing the row, then press and release on that component.
    void clickChip(TimelineTrackHeaderComponent& row) {
        auto& chip = row.getFreezeButton();
        ASSERT_TRUE(chip.isVisible());
        const auto at = chip.getBounds().getCentre();
        ASSERT_EQ(row.getComponentAt(at), &chip) << "nothing sits over the chip";
        const auto local = juce::Point<float>(chip.getWidth() * 0.5f, chip.getHeight() * 0.5f);
        juce::Component& target = chip; // the mouse handlers are public on Component, protected on Button
        target.mouseEnter(makeClickEvent(chip, local));
        target.mouseDown(makeClickEvent(chip, local));
        target.mouseUp(makeClickEvent(chip, local));
    }
    // A press, a drag and a release on the lane, in lane coordinates.
    void dragLane(juce::Point<int> from, juce::Point<int> to) {
        auto& lane = panel->getClipLaneArea();
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        const auto start = from.toFloat();
        lane.mouseDown(makeClickEvent(lane, start, left));
        lane.mouseDrag(makeDragEvent(lane, (from + (to - from) / 2).toFloat(), start, left));
        lane.mouseDrag(makeDragEvent(lane, to.toFloat(), start, left));
        lane.mouseUp(makeClickEvent(lane, to.toFloat(), left));
    }
    juce::String docState() { return juce::JSON::toString(doc().toVar()); }
    // Freezes `id` through the chip and waits for the render to finish.
    void freeze(TrackId id) {
        clickChip(*header(id));
        pumpUntilIdle();
        ASSERT_TRUE(isFrozen(id));
    }
    // Puts `id` in the frozen state the way a loaded project does, for the tests of what the frozen look locks.
    void markFrozen(TrackId id) {
        synth::TrackFreeze state;
        state.assetRef = "Audio/freeze-1.wav";
        state.stripUuid = "strip";
        state.lengthBeats = 10.0;
        state.bpm = 120.0;
        ASSERT_TRUE(doc().setTrackFreeze(id, state));
        panel->freezeUi().landForTest();
    }

    BottomDockActiveTabResetGuardMDT resetGuard;
    std::unique_ptr<MainComponent> mc;
    synth::ui::TimelinePanelComponent* panel = nullptr;
    juce::File bundleDir;
};

} // namespace

TEST_F(TrackFreezeUiTest, ClickingTheChipFreezesTheTrackAndClickingAgainUnfreezesIt) {
    const auto lead = addLead();
    auto* row = header(lead);
    ASSERT_NE(row, nullptr);
    mc->getUndoManager().clearUndoHistory();
    const auto name = track(lead)->name;
    EXPECT_EQ(row->getFreezeButton().getTitle(), "Freeze " + name);

    clickChip(*row);
    pumpUntilIdle();
    EXPECT_TRUE(isFrozen(lead)) << "the chip started the render and the track froze when it ended";
    EXPECT_EQ(status(), "Froze " + name);
    EXPECT_EQ(row->getFreezeButton().getTitle(), "Unfreeze " + name) << "the screen reader name follows the state";
    EXPECT_FLOAT_EQ(row->getFreezeButton().getLit(), 1.0f);

    clickChip(*row);
    EXPECT_FALSE(isFrozen(lead)) << "a second click unfreezes at once";
    EXPECT_EQ(status(), "Unfroze " + name);
    EXPECT_EQ(row->getFreezeButton().getTitle(), "Freeze " + name);
    EXPECT_FLOAT_EQ(row->getFreezeButton().getLit(), 0.0f);

    ASSERT_TRUE(mc->getUndoManager().undo());
    EXPECT_TRUE(isFrozen(lead)) << "unfreezing was one undo step";
}

TEST_F(TrackFreezeUiTest, TheChipSaysWhatItDoesAndNamesTheShortcutTheMacWay) {
    const auto lead = addLead();
    auto& chip = header(lead)->getFreezeButton();
    EXPECT_EQ(chip.getTitle(), "Freeze " + track(lead)->name);
    EXPECT_TRUE(chip.getTooltip().startsWith("Freeze: render this track to audio and switch its instrument and "
                                             "effects off to save CPU. Unfreeze brings it back exactly as it was."))
        << chip.getTooltip();
    EXPECT_TRUE(chip.getTooltip().contains(kFreezeKey.getTextDescriptionWithIcons())) << chip.getTooltip();
    EXPECT_TRUE(chip.getWantsKeyboardFocus()) << "a Tab stop like its siblings";
    EXPECT_EQ(chip.getComponentID(), "trackFreezeButton");

    freeze(lead);
    EXPECT_TRUE(chip.getTooltip().startsWith("Frozen:")) << chip.getTooltip();
    EXPECT_EQ(chip.getTitle(), "Unfreeze " + track(lead)->name);
}

TEST_F(TrackFreezeUiTest, ATrackThatCannotFreezeShowsWhyInAToastAndStartsNothing) {
    const auto lead = addLead();
    const auto name = track(lead)->name;
    ASSERT_TRUE(doc().setTrackMuted(lead, true));
    mc->getUndoManager().clearUndoHistory();
    clickChip(*header(lead));
    EXPECT_EQ(refusal(), "Unmute " + name + " to freeze it");
    EXPECT_TRUE(MainComponentRenderToAudio::isIdleForTest(*mc)) << "no render was started";
    EXPECT_FALSE(isFrozen(lead));
    EXPECT_FALSE(mc->getUndoManager().canUndo());
    EXPECT_TRUE(header(lead)->getFreezeButton().isEnabled()) << "the chip stays enabled: the reason is the answer";
}

TEST_F(TrackFreezeUiTest, TheKeyFreezesAndUnfreezesTheFocusedRowsTrackAndOnlyARowClaimsIt) {
    const auto lead = addLead();
    auto* row = header(lead);

    EXPECT_FALSE(dispatchKeyFrom(panel->getClipLaneArea(), kFreezeKey)) << "the clip lane does not claim the chord";
    EXPECT_FALSE(isFrozen(lead));

    ASSERT_TRUE(dispatchKeyFrom(*row, kFreezeKey));
    pumpUntilIdle();
    EXPECT_TRUE(isFrozen(lead));
    ASSERT_TRUE(dispatchKeyFrom(*row, kFreezeKey));
    EXPECT_FALSE(isFrozen(lead));

    // A rebound key moves the action and the old chord goes quiet.
    auto& shortcuts = mc->getShortcutManager();
    const juce::KeyPress rebound('j', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0);
    shortcuts.setBinding("timelineFreezeTrack", rebound);
    EXPECT_FALSE(dispatchKeyFrom(*row, kFreezeKey));
    ASSERT_TRUE(dispatchKeyFrom(*row, rebound));
    pumpUntilIdle();
    EXPECT_TRUE(isFrozen(lead));
    shortcuts.setBinding("timelineFreezeTrack", kFreezeKey);
}

TEST_F(TrackFreezeUiTest, FolderRowsAndTheAutomationTrackHaveNoChipAndTheKeyIsNotTheirs) {
    const auto lead = addLead();
    const auto folder = doc().groupTracks({lead}, "Group", 0xff3366aa);
    ASSERT_TRUE(folder.isValid());
    auto* folderRow = header(folder);
    ASSERT_NE(folderRow, nullptr);
    EXPECT_FALSE(folderRow->getFreezeButton().isVisible());
    EXPECT_FALSE(dispatchKeyFrom(*folderRow, kFreezeKey));
    const auto menu = folderRow->buildContextMenu();
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next())
        EXPECT_FALSE(it.getItem().text.contains("Freeze")) << it.getItem().text;
    EXPECT_TRUE(header(lead)->getFreezeButton().isVisible()) << "a member of a folder still freezes";
}

TEST_F(TrackFreezeUiTest, TheRowMenuOffersFreezeThenUnfreezeWithTheShortcutAndRoutesThroughTheSameRequest) {
    const auto lead = addLead();
    auto* row = header(lead);
    const auto findItem = [&](const juce::String& text) {
        const auto menu = row->buildContextMenu();
        juce::PopupMenu::MenuItemIterator it(menu, true);
        while (it.next())
            if (it.getItem().text == text)
                return it.getItem();
        return juce::PopupMenu::Item();
    };
    const auto freezeItem = findItem("Freeze Track");
    ASSERT_NE(freezeItem.itemID, 0);
    EXPECT_EQ(freezeItem.shortcutKeyDescription, kFreezeKey.getTextDescriptionWithIcons());
    EXPECT_EQ(findItem("Unfreeze Track").itemID, 0);

    row->applyContextMenuChoice(freezeItem.itemID);
    pumpUntilIdle();
    EXPECT_TRUE(isFrozen(lead));
    const auto unfreezeItem = findItem("Unfreeze Track");
    ASSERT_NE(unfreezeItem.itemID, 0);
    EXPECT_EQ(findItem("Freeze Track").itemID, 0);
    row->applyContextMenuChoice(unfreezeItem.itemID);
    EXPECT_FALSE(isFrozen(lead));
}

TEST_F(TrackFreezeUiTest, AFrozenTracksClipsRefuseADragAResizeAndTheirKeysAndSayWhy) {
    const auto lead = addLead();
    markFrozen(lead);
    const auto name = track(lead)->name;
    auto& lane = panel->getClipLaneArea();
    const auto rect = lane.getClipRect(clipOf(lead));
    ASSERT_FALSE(rect.isEmpty());
    ASSERT_TRUE(rect.getWidth() > 80);
    const auto before = docState();

    panel->freezeUi().forgetRefusalForTest();
    mc->getStatusBar().showMessage("");
    dragLane(rect.getCentre(), rect.getCentre() + juce::Point<int>(60, 0));
    EXPECT_EQ(docState(), before) << "a drag of a frozen clip moves nothing";
    EXPECT_EQ(refusal(), "Unfreeze " + name + " to edit it");

    panel->freezeUi().forgetRefusalForTest();
    mc->getStatusBar().showMessage("");
    dragLane({rect.getRight() - 1, rect.getCentreY()}, {rect.getRight() + 40, rect.getCentreY()});
    EXPECT_EQ(docState(), before) << "and so does a drag of its edge";

    lane.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    EXPECT_EQ(docState(), before) << "the clip is selected by the click, and Delete leaves it";
    EXPECT_EQ(track(lead)->clips.size(), 1u);

    lane.applyClipContextChoice(clipOf(lead), TimelineClipLaneArea::ClipContextChoice::Duplicate, 0.0);
    lane.applyClipContextChoice(clipOf(lead), TimelineClipLaneArea::ClipContextChoice::SplitAtPointer, 2.0);
    lane.applyClipContextChoice(clipOf(lead), TimelineClipLaneArea::ClipContextChoice::ToggleMute, 0.0);
    EXPECT_EQ(docState(), before) << "the tools and the menu choices share the refusal";
}

TEST_F(TrackFreezeUiTest, AFrozenTracksClipsDoNotOpenTheirEditorsOrTakeDrawnClipsOrPastes) {
    const auto lead = addLead();
    markFrozen(lead);
    auto& lane = panel->getClipLaneArea();
    const auto rect = lane.getClipRect(clipOf(lead));
    const auto before = docState();

    lane.mouseDoubleClick(makeClickEvent(lane, rect.getCentre().toFloat()));
    EXPECT_FALSE(panel->clipEditorOpen()) << "a double-click does not open the piano roll on a frozen clip";
    panel->openClipEditor(clipOf(lead));
    EXPECT_FALSE(panel->clipEditorOpen());
    lane.mouseDoubleClick(
        makeClickEvent(lane, juce::Point<float>((float)rect.getRight() + 40.0f, (float)rect.getCentreY())));
    EXPECT_EQ(docState(), before) << "an empty spot of a frozen row takes no new clip";

    lane.setActiveTool(synth::ui::EditTool::Draw);
    const auto empty = juce::Point<float>((float)rect.getRight() + 60.0f, (float)rect.getCentreY());
    lane.mouseDown(makeClickEvent(lane, empty));
    lane.mouseUp(makeClickEvent(lane, empty));
    lane.setActiveTool(synth::ui::EditTool::Select);
    EXPECT_EQ(docState(), before) << "the Draw tool makes no clip on a frozen track";

    panel->selectAllClips();
    ASSERT_TRUE(panel->copySelectedClips()) << "copying a frozen clip is harmless";
    EXPECT_FALSE(panel->pasteClipsAtPlayhead(false)) << "pasting onto a frozen track is not";
    EXPECT_FALSE(panel->cutSelectedClips());
    EXPECT_FALSE(panel->duplicateSelectedClips());
    EXPECT_EQ(docState(), before);
}

TEST_F(TrackFreezeUiTest, TheClipMenuOfAFrozenClipOffersUnfreezeAndGreysTheEdits) {
    const auto lead = addLead();
    markFrozen(lead);
    const auto name = track(lead)->name;
    auto& lane = panel->getClipLaneArea();
    const auto menu = lane.buildClipContextMenu(clipOf(lead), lane.getClipRect(clipOf(lead)).getCentre());

    juce::StringArray texts;
    juce::PopupMenu::Item unfreeze, rename;
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next()) {
        const auto item = it.getItem();
        if (item.text.isEmpty())
            continue;
        texts.add(item.text);
        if (item.text == "Unfreeze " + name)
            unfreeze = item;
        if (item.text == "Rename...")
            rename = item;
    }
    ASSERT_NE(unfreeze.action, nullptr) << texts.joinIntoString(" | ");
    EXPECT_EQ(texts[0], "Unfreeze " + name) << "Unfreeze comes first";
    EXPECT_FALSE(rename.isEnabled) << "a rename is an edit";
    for (const auto* edit : {"Delete", "Duplicate", "Split at pointer", "Glue with next", "Render to audio track"})
        EXPECT_FALSE(texts.contains(edit)) << edit << " is not offered on a frozen clip";

    unfreeze.action();
    EXPECT_FALSE(isFrozen(lead));
    const auto liveMenu = lane.buildClipContextMenu(clipOf(lead), lane.getClipRect(clipOf(lead)).getCentre());
    juce::PopupMenu::MenuItemIterator live(liveMenu, true);
    bool hasDelete = false;
    while (live.next())
        hasDelete = hasDelete || live.getItem().text == "Delete";
    EXPECT_TRUE(hasDelete) << "unfrozen, the full menu is back";
}

TEST_F(TrackFreezeUiTest, AFrozenClipsHandlesAndRangeEditsAreRefusedToo) {
    const auto lead = addLead();
    markFrozen(lead);
    auto& lane = panel->getClipLaneArea();
    const auto before = docState();
    lane.setActiveTool(synth::ui::EditTool::Range);
    const auto rect = lane.getClipRect(clipOf(lead));
    dragLane({rect.getX() + 10, rect.getCentreY()}, {rect.getX() + 80, rect.getCentreY()});
    panel->freezeUi().forgetRefusalForTest();
    mc->getStatusBar().showMessage("");
    lane.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    EXPECT_EQ(docState(), before) << "deleting a range over a frozen track leaves its clips";
    EXPECT_EQ(refusal(), "Unfreeze " + track(lead)->name + " to edit it");
    lane.setActiveTool(synth::ui::EditTool::Select);
}

// The app's half of a refused section or time edit (the strip's gestures: TimelineSectionStripTests.cpp).
TEST_F(TrackFreezeUiTest, ARefusedSectionMoveShowsOneWarningToast) {
    auto& doc = mc->getTimelineDoc();
    const auto lead = addLead();
    doc.makeSection(0.0, 8.0, "Verse", 0xff3366aa, 0.5);
    const auto placement = doc.getPlacements().front().id;
    synth::TrackFreeze state;
    state.assetRef = "Audio/freeze-1.wav";
    state.stripUuid = "strip";
    state.lengthBeats = 8.0;
    state.bpm = 120.0;
    ASSERT_TRUE(doc.setTrackFreeze(lead, state));
    const auto shown = mc->getToastHostForTest().shownCount();

    mc->getUndoManager().recordTimelineChange(
        doc, [&] { doc.movePlacement(placement, 16.0, synth::SectionDropMode::MakeRoom, 0.5); });

    EXPECT_EQ(mc->getToastHostForTest().shownCount(), shown + 1);
    auto& toast = mc->getToastHostForTest().view();
    EXPECT_EQ(toast.getMessageForTest(), "Unfreeze " + doc.getTrack(lead)->name + " to move sections or change time");
    EXPECT_EQ(toast.getSeverityForTest(), synth::ui::ToastComponent::Severity::warning);
}

TEST(TrackFreezeUiUnitTest, ARefusalIsSaidOncePerGestureNotOnEveryRepeat) {
    juce::Component owner;
    TrackFreezeUi ui(owner);
    synth::TimelineDoc doc;
    const auto id = doc.addTrack(synth::TrackKind::Midi, "Lead");
    synth::TrackFreeze freeze;
    freeze.assetRef = "Audio/freeze-1.wav";
    freeze.stripUuid = "strip";
    freeze.lengthBeats = 8.0;
    ASSERT_TRUE(doc.setTrackFreeze(id, freeze));

    juce::StringArray said;
    ui.onMessage = [&](const juce::String& message) { said.add(message); };
    EXPECT_TRUE(TrackFreezeUi::refuseEdit(&ui, doc, id));
    EXPECT_TRUE(TrackFreezeUi::refuseEdit(&ui, doc, id)) << "still refused";
    EXPECT_TRUE(TrackFreezeUi::refuseEdit(&ui, doc, id));
    EXPECT_EQ(said, juce::StringArray{"Unfreeze Lead to edit it"}) << "but said once";
    EXPECT_TRUE(TrackFreezeUi::refuseEdit(nullptr, doc, id)) << "a lane with no panel still refuses, without a word";

    const auto live = doc.addTrack(synth::TrackKind::Midi, "Live");
    EXPECT_FALSE(TrackFreezeUi::refuseEdit(&ui, doc, live));
    EXPECT_EQ(said.size(), 1);
}

TEST_F(TrackFreezeUiTest, TheLookEasesTheChipAndTheClipsTogetherAndALoadNeverAnimates) {
    MotionScope restore;
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    const auto lead = addLead();
    auto& ui = panel->freezeUi();
    auto& chip = header(lead)->getFreezeButton();
    ASSERT_FLOAT_EQ(ui.amount(lead), 0.0f);

    synth::TrackFreeze state;
    state.assetRef = "Audio/freeze-1.wav";
    state.stripUuid = "strip";
    state.lengthBeats = 10.0;
    state.bpm = 120.0;
    ASSERT_TRUE(doc().setTrackFreeze(lead, state));
    EXPECT_TRUE(ui.isFading()) << "a freeze that finishes eases in";
    ui.stepForTest(0.5f);
    EXPECT_FLOAT_EQ(ui.amount(lead), 0.5f);
    EXPECT_FLOAT_EQ(chip.getLit(), 0.5f) << "the chip and the clips read the same tween";
    EXPECT_FLOAT_EQ(TrackFreezeUi::amountOf(&ui, *track(lead)), 0.5f);
    ui.landForTest();
    EXPECT_FLOAT_EQ(chip.getLit(), 1.0f);

    ASSERT_TRUE(doc().setTrackFreeze(lead, {}));
    ui.stepForTest(0.25f);
    EXPECT_FLOAT_EQ(ui.amount(lead), 0.75f) << "an unfreeze eases back out from where the look is";
    ui.landForTest();
    EXPECT_FLOAT_EQ(chip.getLit(), 0.0f);

    // Undo and redo are restores of the whole doc, and they ease; a project load is the same replace and does not.
    ASSERT_TRUE(doc().setTrackFreeze(lead, state));
    ui.landForTest();
    mc->getUndoManager().clearUndoHistory();
    const auto frozenJson = doc().toVar();
    ASSERT_TRUE(doc().fromVar(frozenJson));
    EXPECT_FALSE(ui.isFading()) << "a replaced doc with no undo behind it is a load: the look is at rest";
    EXPECT_FLOAT_EQ(ui.amount(lead), 1.0f);
}

TEST_F(TrackFreezeUiTest, UnderAnimationsOffTheLookLandsAtOnce) {
    MotionScope restore;
    synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    const auto lead = addLead();
    auto& ui = panel->freezeUi();
    synth::TrackFreeze state;
    state.assetRef = "Audio/freeze-1.wav";
    state.stripUuid = "strip";
    state.lengthBeats = 10.0;
    ASSERT_TRUE(doc().setTrackFreeze(lead, state));
    EXPECT_FALSE(ui.isFading());
    EXPECT_FLOAT_EQ(ui.amount(lead), 1.0f);
    EXPECT_FLOAT_EQ(header(lead)->getFreezeButton().getLit(), 1.0f);
}

TEST(FrozenTrackLookTest, TheSharedHelpersMoveFromLiveToFrozenAndBack) {
    using namespace synth::ui;
    const juce::Colour clip(0xffFFB454), tint(0xff00D1FF);
    EXPECT_EQ(frozenClipColour(clip, tint, 0.0f), clip);
    const auto frozen = frozenClipColour(clip, tint, 1.0f);
    EXPECT_NE(frozen, clip);
    EXPECT_LT(frozen.getSaturation(), clip.getSaturation()) << "a frozen clip is drained of colour";
    EXPECT_EQ(frozenClipColour(clip, tint, 0.5f).getAlpha(), clip.getAlpha());
    EXPECT_FLOAT_EQ(frozenChipFill(tint, 0.0f).getFloatAlpha(), 0.0f);
    EXPECT_FLOAT_EQ(frozenChipFill(tint, 1.0f).getFloatAlpha(), 1.0f);
    EXPECT_EQ(freezeChipTitle("Lead", false), "Freeze Lead");
    EXPECT_EQ(freezeChipTitle("Lead", true), "Unfreeze Lead");
    EXPECT_EQ(frozenEditMessage("Lead"), "Unfreeze Lead to edit it");
}

// Regression test for FRO2875: the freeze and render refusals said why in the status bar's corner, where nobody looks.
// A refusal goes through MainComponentRenderToAudio::refuse (a warning toast over the timeline); the status bar keeps
// only the success and cancel lines, so a new refusal cannot land there by a direct call.
TEST(RefusalToastGuard, OnlySuccessAndCancelLinesGoToTheStatusBarInTheRenderAndFreezeFiles) {
    const std::regex call(R"(statusBar\.showMessage\(\s*([^\n]{0,40}))");
    const std::vector<std::string> allowed{"\"Froze \"",           "\"Unfroze \"",
                                           "\"Rendered",           "target != nullptr ? \"Rendered",
                                           "\"Render cancelled\"", "message)"};
    int seen = 0;
    for (const auto& [path, text] : synth::test::source_scan::sourceTexts()) {
        if (path.find("MainComponentRenderToAudio") == std::string::npos)
            continue;
        for (std::sregex_iterator it(text.begin(), text.end(), call), end; it != end; ++it) {
            const std::string rest = (*it)[1].str();
            const bool ok = std::any_of(allowed.begin(), allowed.end(),
                                        [&](const std::string& prefix) { return rest.rfind(prefix, 0) == 0; });
            ++seen;
            EXPECT_TRUE(ok) << path
                            << ": a refusal must call MainComponentRenderToAudio::refuse, not the status bar: " << rest;
        }
    }
    EXPECT_GT(seen, 3) << "the scan found the success lines it guards";
}

TEST(RefusalToastGuard, TheFrozenEditMessageRoutesThroughRefuse) {
    const auto texts = synth::test::source_scan::sourceTexts();
    const auto& setup = texts.at("Source/MainComponent/MainComponentSetupTimeline.cpp");
    const auto at = setup.find("freezeUi().onMessage");
    ASSERT_NE(at, std::string::npos);
    const auto body = setup.substr(at, 200);
    EXPECT_NE(body.find("MainComponentRenderToAudio::refuse"), std::string::npos);
    EXPECT_EQ(body.find("statusBar"), std::string::npos);
}

// Regression test for FRO3426: an Option-drag onto a frozen row used to leave a copy behind beside its source.
TEST_F(TrackFreezeUiTest, AnOptionDragOntoAFrozenRowCopiesNothing) {
    const auto lead = addLead();
    const auto other = addLead();
    markFrozen(other);
    auto& lane = panel->getClipLaneArea();
    const auto from = lane.getClipRect(clipOf(lead)).getCentre();
    const auto to = juce::Point<int>(from.x + 120, lane.getClipRect(clipOf(other)).getCentreY());
    const auto before = docState();
    const juce::ModifierKeys option(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);

    panel->freezeUi().forgetRefusalForTest();
    lane.mouseDown(makeClickEvent(lane, from.toFloat(), option));
    lane.mouseDrag(makeDragEvent(lane, to.toFloat(), from.toFloat(), option));
    EXPECT_TRUE(lane.getDragGhostRectsForTest().empty()) << "no copy is offered over a frozen row";
    EXPECT_EQ(refusal(), "Unfreeze " + track(other)->name + " to edit it") << "said during the drag";
    lane.mouseUp(makeClickEvent(lane, to.toFloat(), option));

    EXPECT_EQ(track(lead)->clips.size(), 1u) << "no stray copy beside the source";
    EXPECT_EQ(docState(), before);
}

TEST_F(TrackFreezeUiTest, ADragOntoAFrozenRowHoldsStillAndCarriesOnWhenItLeaves) {
    const auto lead = addLead();
    const auto other = addLead();
    markFrozen(other);
    auto& lane = panel->getClipLaneArea();
    const auto from = lane.getClipRect(clipOf(lead)).getCentre();
    const auto frozenRow = juce::Point<int>(from.x + 120, lane.getClipRect(clipOf(other)).getCentreY());
    const auto back = juce::Point<int>(from.x + 120, from.y);
    const auto before = docState();
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);

    panel->freezeUi().forgetRefusalForTest();
    lane.mouseDown(makeClickEvent(lane, from.toFloat(), left));
    lane.mouseDrag(makeDragEvent(lane, frozenRow.toFloat(), from.toFloat(), left));
    EXPECT_EQ(lane.getEffectiveGeometryForTest(clipOf(lead)), std::make_optional(std::make_pair(0.0, 8.0)))
        << "held where it was, sideways too";
    EXPECT_EQ(refusal(), "Unfreeze " + track(other)->name + " to edit it");
    lane.mouseUp(makeClickEvent(lane, frozenRow.toFloat(), left));
    EXPECT_EQ(docState(), before) << "a release over the frozen row moves nothing";

    lane.mouseDown(makeClickEvent(lane, from.toFloat(), left));
    lane.mouseDrag(makeDragEvent(lane, frozenRow.toFloat(), from.toFloat(), left));
    lane.mouseDrag(makeDragEvent(lane, back.toFloat(), from.toFloat(), left));
    EXPECT_GT(lane.getEffectiveGeometryForTest(clipOf(lead))->first, 0.0) << "off the frozen row the drag carries on";
    lane.mouseUp(makeClickEvent(lane, back.toFloat(), left));
    EXPECT_GT(track(lead)->clips.front().startBeat, 0.0);
}

TEST_F(TrackFreezeUiTest, OneSelectedClipLandingOnAFrozenRowHoldsTheWholeSelection) {
    const auto first = addLead();
    const auto second = addLead();
    const auto frozen = addLead();
    markFrozen(frozen);
    auto& lane = panel->getClipLaneArea();
    const auto from = lane.getClipRect(clipOf(first)).getCentre();
    const auto oneDown = juce::Point<int>(from.x + 120, lane.getClipRect(clipOf(second)).getCentreY());
    const auto before = docState();
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);

    panel->getClipSelection().setSelection({clipOf(first), clipOf(second)});
    dragLane(from, oneDown);
    EXPECT_EQ(docState(), before) << "the second clip would land on the frozen track";

    panel->getClipSelection().setSelection({clipOf(first), clipOf(frozen)});
    lane.mouseDown(makeClickEvent(lane, from.toFloat(), left));
    lane.mouseDrag(makeDragEvent(lane, juce::Point<float>(from.x + 120.0f, (float)from.y), from.toFloat(), left));
    lane.mouseUp(makeClickEvent(lane, juce::Point<float>(from.x + 120.0f, (float)from.y), left));
    EXPECT_EQ(docState(), before) << "a selected frozen clip holds a sideways move too";
}

TEST_F(TrackFreezeUiTest, ATakeLaneClipAndAFrozenTracksTakeLaneAreRefusedTheSameWay) {
    const auto lead = doc().addTrack(synth::TrackKind::Audio, "Vox"); // only audio tracks have take lanes
    const auto other = doc().addTrack(synth::TrackKind::Audio, "Gtr");
    const auto ownLane = doc().addTakeLane(lead);
    const auto otherLane = doc().addTakeLane(other);
    ASSERT_TRUE(ownLane.isValid() && otherLane.isValid());
    const auto take = doc().addClip(synth::ClipRow{lead, ownLane}, 0.0, 4.0, "Take");
    const auto otherTake = doc().addClip(synth::ClipRow{other, otherLane}, 8.0, 4.0, "Other take");
    ASSERT_TRUE(take.isValid() && otherTake.isValid());
    panel->takeLanes().setExpanded(lead, true);
    panel->takeLanes().setExpanded(other, true);
    markFrozen(other);
    auto& lane = panel->getClipLaneArea();
    ASSERT_FALSE(lane.getClipRect(take).isEmpty());
    ASSERT_FALSE(lane.getClipRect(otherTake).isEmpty());
    const auto from = lane.getClipRect(take).getCentre();
    const auto to = juce::Point<int>(from.x + 120, lane.getClipRect(otherTake).getCentreY());
    const auto before = docState();

    panel->freezeUi().forgetRefusalForTest();
    dragLane(from, to);

    EXPECT_EQ(docState(), before);
    EXPECT_EQ(refusal(), "Unfreeze Gtr to edit it");
}

TEST_F(TrackFreezeUiTest, AMidiClipDraggedOntoAFrozenAudioTrackIsRefusedNotRendered) {
    const auto lead = addLead();
    const auto audio = doc().addTrack(synth::TrackKind::Audio, "Vox");
    const auto held = doc().addClip(audio, 16.0, 4.0, "Held");
    ASSERT_TRUE(held.isValid());
    markFrozen(audio);
    auto& lane = panel->getClipLaneArea();
    const auto from = lane.getClipRect(clipOf(lead)).getCentre();
    const auto to = juce::Point<int>(from.x + 120, lane.getClipRect(held).getCentreY());
    const auto before = docState();

    panel->freezeUi().forgetRefusalForTest();
    dragLane(from, to);

    EXPECT_EQ(refusal(), "Unfreeze Vox to edit it");
    EXPECT_TRUE(MainComponentRenderToAudio::isIdleForTest(*mc)) << "no render started";
    EXPECT_EQ(docState(), before);
}

TEST_F(TrackFreezeUiTest, AFileHeldOverAFrozenRowSaysWhyBeforeTheDrop) {
    const auto lead = addLead();
    markFrozen(lead);
    auto& lane = panel->getClipLaneArea();
    const auto over = lane.getClipRect(clipOf(lead)).getCentre();
    const juce::StringArray files{bundleDir.getSiblingFile("part.mid").getFullPathName()};

    panel->freezeUi().forgetRefusalForTest();
    lane.fileDragMove(files, over.x, over.y);

    EXPECT_EQ(refusal(), "Unfreeze " + track(lead)->name + " to edit it");
    lane.fileDragExit(files);
}
