// TimelinePanelSplitAtPlayheadTests.cpp -- "Split at playhead" (timelineSplitAtPlayhead, Opt+X): one key cuts every
// selected clip at the playhead, or every clip under it when nothing is selected, as one undo step; the clip menu
// carries the same verb; an audio clip's right half keeps the audio that was under the cut.

#include "../../../App/MainComponent/MainComponentTestFixture.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/ClipSplitAtPlayhead.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

using synth::ClipId;

juce::KeyPress optX() { return juce::KeyPress('x', juce::ModifierKeys::altModifier, 0); }

struct SplitPanel {
    synth::TimelineDoc doc;
    synth::TransportService transport;
    AppUndoManager undo;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId lead, bass;
    ClipId leadClip, bassClip, farClip;
    juce::StringArray toasts;

    SplitPanel() {
        transport.prepare(48000.0, 512);
        lead = doc.addTrack(synth::TrackKind::Midi, "Lead");
        bass = doc.addTrack(synth::TrackKind::Midi, "Bass");
        leadClip = doc.addClip(lead, 0.0, 8.0, "Lead A");
        bassClip = doc.addClip(bass, 2.0, 8.0, "Bass A");
        farClip = doc.addClip(lead, 16.0, 4.0, "Lead B");
        panel.setTimelineDoc(&doc);
        panel.setTransport(&transport);
        panel.setUndoManager(&undo);
        panel.setSize(1200, 600);
        panel.onShowMessage = [this](const juce::String& text) { toasts.add(text); };
    }
    void playheadAt(double beat) {
        ASSERT_TRUE(transport.locateBeat(beat));
        transport.tick(64);
    }
    size_t clipCount() const {
        size_t n = 0;
        for (const auto& t : doc.getTracks())
            n += t.clips.size();
        return n;
    }
};

} // namespace

TEST(SplitAtPlayheadTest, TheActionIsATimelineKeyWithAnUnclashingDefault) {
    ShortcutManager manager;
    EXPECT_EQ(manager.getBinding("timelineSplitAtPlayhead"), optX());
    EXPECT_EQ(ShortcutManager::getCategory("timelineSplitAtPlayhead"), ShortcutCategory::Timeline);
    EXPECT_EQ(ShortcutManager::getActionDescription("timelineSplitAtPlayhead"), "Split Clips at Playhead");
    EXPECT_TRUE(manager.getConflictingAction("timelineSplitAtPlayhead", optX()).isEmpty());
}

TEST(SplitAtPlayheadTest, TheKeyCutsEverySelectedClipAtThePlayheadKeepsTheSelectionAndUndoesInOneStep) {
    SplitPanel f;
    f.panel.getClipSelection().setSelection({f.leadClip, f.bassClip});
    f.playheadAt(4.0);
    ASSERT_EQ(f.clipCount(), 3u);

    EXPECT_TRUE(f.panel.keyPressed(optX()));

    EXPECT_EQ(f.clipCount(), 5u);
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.leadClip)->lengthBeats, 4.0);
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.bassClip)->lengthBeats, 2.0);
    EXPECT_TRUE(f.panel.getClipSelection().contains(f.leadClip));
    EXPECT_TRUE(f.panel.getClipSelection().contains(f.bassClip));
    EXPECT_EQ(f.doc.getClip(f.farClip)->lengthBeats, 4.0) << "a clip the playhead is not in stays whole";
    EXPECT_TRUE(f.toasts.isEmpty());

    EXPECT_TRUE(f.undo.undo());
    EXPECT_EQ(f.clipCount(), 3u) << "one Cmd+Z joins both cuts";
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.leadClip)->lengthBeats, 8.0);
}

TEST(SplitAtPlayheadTest, WithNothingSelectedEveryClipUnderThePlayheadIsCut) {
    SplitPanel f;
    f.playheadAt(4.0);
    EXPECT_TRUE(f.panel.keyPressed(optX()));
    EXPECT_EQ(f.clipCount(), 5u);
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.leadClip)->lengthBeats, 4.0);
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.bassClip)->lengthBeats, 2.0);
    EXPECT_EQ(f.doc.getClip(f.farClip)->lengthBeats, 4.0);
}

TEST(SplitAtPlayheadTest, ASelectionThatTheCursorMissesCutsNothingEvenWhenAnotherClipIsUnderIt) {
    SplitPanel f;
    f.panel.getClipSelection().setSelection({f.farClip});
    f.playheadAt(4.0);
    EXPECT_TRUE(f.panel.keyPressed(optX())) << "the key is answered, never silently dropped";
    EXPECT_EQ(f.clipCount(), 3u);
    EXPECT_EQ(f.toasts.size(), 1);
    EXPECT_FALSE(f.undo.canUndo() && f.undo.undo() && f.clipCount() != 3u);
}

TEST(SplitAtPlayheadTest, OnAClipEdgeOrInGapsNothingIsCutAndAToastSaysSo) {
    SplitPanel f;
    f.playheadAt(8.0); // the end of Lead A, inside Bass A (2..10): only Bass A is cut
    EXPECT_TRUE(f.panel.keyPressed(optX()));
    EXPECT_EQ(f.clipCount(), 4u);
    f.toasts.clear();
    f.playheadAt(12.0); // in the gap
    EXPECT_TRUE(f.panel.keyPressed(optX()));
    EXPECT_EQ(f.clipCount(), 4u);
    EXPECT_EQ(f.toasts.size(), 1);
}

TEST(SplitAtPlayheadTest, ItCutsWhilePlayingToo) {
    SplitPanel f;
    f.playheadAt(4.0);
    f.transport.play();
    f.transport.tick(64);
    EXPECT_TRUE(f.panel.keyPressed(optX()));
    EXPECT_EQ(f.clipCount(), 5u) << "cuts at the beat the playhead is on, running or paused";
}

TEST(SplitAtPlayheadTest, AnAudioClipsRightHalfKeepsTheAudioThatWasUnderTheCut) {
    SplitPanel f;
    const auto audio = f.doc.addTrack(synth::TrackKind::Audio, "Take");
    const auto clip = f.doc.addClip(audio, 0.0, 8.0, "Take 1");
    ASSERT_TRUE(f.doc.setClipAsset(clip, "audio/take.wav", 0.0));
    f.doc.setClipFades(clip, 1.0, 1.0);
    f.panel.getClipSelection().setSelection({clip});
    f.playheadAt(4.0);

    EXPECT_TRUE(f.panel.keyPressed(optX()));

    const auto& tracks = f.doc.getTracks();
    const synth::Clip* right = nullptr;
    for (const auto& t : tracks)
        if (t.id == audio)
            for (const auto& c : t.clips)
                if (c.id != clip)
                    right = &c;
    ASSERT_NE(right, nullptr);
    EXPECT_DOUBLE_EQ(right->startBeat, 4.0);
    EXPECT_NEAR(right->sourceStartSeconds, 4.0 * f.panel.getClipLaneArea().secondsPerBeat(), 1e-9)
        << "4 beats into the audio, not back at its start";
    EXPECT_DOUBLE_EQ(f.doc.getClip(clip)->fadeOutBeats, 0.0) << "no fade at the cut";
    EXPECT_DOUBLE_EQ(right->fadeInBeats, 0.0);
}

TEST(SplitAtPlayheadTest, ALinkedClipLeavesItsGroupLikeAnyOtherSplit) {
    SplitPanel f;
    const auto copy = f.doc.duplicateClipLinked(f.leadClip);
    ASSERT_TRUE(copy.isValid());
    ASSERT_EQ(f.doc.countLinkedClips(f.leadClip), 1);
    f.panel.getClipSelection().setSelection({f.leadClip});
    f.playheadAt(4.0);
    EXPECT_TRUE(f.panel.keyPressed(optX()));
    EXPECT_EQ(f.doc.countLinkedClips(f.leadClip), 0);
}

TEST(SplitAtPlayheadTest, TheClipMenuOffersItWithItsKeyAndGreysItOutOffThePlayhead) {
    SplitPanel f;
    auto& lane = f.panel.getClipLaneArea();
    const auto itemNamed = [](const juce::PopupMenu& menu, const juce::String& text) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().text == text)
                return it.getItem();
        ADD_FAILURE() << "no menu item " << text;
        return juce::PopupMenu::Item();
    };

    f.playheadAt(12.0);
    EXPECT_FALSE(itemNamed(lane.buildClipContextMenu(f.leadClip, {10, 10}), "Split at playhead").isEnabled);

    f.playheadAt(4.0);
    auto item = itemNamed(lane.buildClipContextMenu(f.leadClip, {10, 10}), "Split at playhead");
    EXPECT_TRUE(item.isEnabled);
    EXPECT_TRUE(item.shortcutKeyDescription.isNotEmpty());
    ASSERT_TRUE(static_cast<bool>(item.action));
    item.action();
    EXPECT_EQ(f.clipCount(), 4u) << "the menu cuts the clicked clip only";
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.leadClip)->lengthBeats, 4.0);
    EXPECT_DOUBLE_EQ(f.doc.getClip(f.bassClip)->lengthBeats, 8.0);
}

TEST(SplitAtPlayheadTest, TheSplitToolAlsoKeepsAnAudioClipsAudioUnderTheCut) {
    SplitPanel f;
    const auto audio = f.doc.addTrack(synth::TrackKind::Audio, "Take");
    const auto clip = f.doc.addClip(audio, 0.0, 8.0, "Take 1");
    ASSERT_TRUE(f.doc.setClipAsset(clip, "audio/take.wav", 0.0));
    auto& lane = f.panel.getClipLaneArea();
    lane.applyClipContextChoice(clip, synth::ui::TimelineClipLaneArea::ClipContextChoice::SplitAtPointer, 4.0);
    const synth::Clip* right = nullptr;
    for (const auto& t : f.doc.getTracks())
        if (t.id == audio)
            for (const auto& c : t.clips)
                if (c.id != clip)
                    right = &c;
    ASSERT_NE(right, nullptr);
    EXPECT_NEAR(right->sourceStartSeconds, 4.0 * lane.secondsPerBeat(), 1e-9);
}

TEST(SplitAtPlayheadTest, ARebindingIsHonouredAndTheOldKeyGoesQuiet) {
    SplitPanel f;
    ShortcutManager manager;
    f.panel.setShortcutManager(&manager);
    const juce::KeyPress rebound('y', juce::ModifierKeys::altModifier, 0);
    manager.setBinding("timelineSplitAtPlayhead", rebound);
    f.playheadAt(4.0);
    EXPECT_FALSE(f.panel.keyPressed(optX()));
    EXPECT_EQ(f.clipCount(), 3u);
    EXPECT_TRUE(f.panel.keyPressed(rebound));
    EXPECT_EQ(f.clipCount(), 5u);
}

// Regression test for FRO2750: a redo of the split selected the new right half (the lane selects clips a restore
// puts back). In the whole app (undo hooks, publish, repaint) the key leaves the LEFT half selected, also after Cmd+Z
// and redo, and Delete then removes the left half.
TEST_F(MainComponentTest, SplitAtPlayheadKeepsTheLeftHalfSelectedInTheWholeApp) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Lead");
    const auto clip = doc.addClip(track, 0.0, 9.0, "Clip 1");
    auto& panel = mc.getTimelinePanel();
    panel.getClipSelection().setSelection({clip});
    auto& transport = mc.getAudioEngine().getTransport();
    ASSERT_TRUE(transport.locateBeat(4.0));
    transport.tick(64);
    mc.getUndoManager().clearUndoHistory();

    const auto expectLeftSelected = [&](const char* when) {
        const synth::Clip* left = nullptr;
        const synth::Clip* right = nullptr;
        for (const auto& c : doc.getTrack(track)->clips)
            (c.startBeat == 0.0 ? left : right) = &c;
        ASSERT_NE(left, nullptr) << when;
        ASSERT_NE(right, nullptr) << when;
        EXPECT_DOUBLE_EQ(left->lengthBeats, 4.0) << when;
        EXPECT_DOUBLE_EQ(right->startBeat, 4.0) << when;
        EXPECT_TRUE(panel.getClipSelection().contains(left->id)) << when;
        EXPECT_FALSE(panel.getClipSelection().contains(right->id)) << when;
    };

    EXPECT_TRUE(panel.keyPressed(optX()));
    expectLeftSelected("after the key");
    EXPECT_TRUE(mc.getUndoManager().undo());
    EXPECT_TRUE(mc.getUndoManager().redo());
    expectLeftSelected("after undo and redo");

    EXPECT_TRUE(panel.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) ||
                panel.getClipLaneArea().keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 1u);
    EXPECT_DOUBLE_EQ(doc.getTrack(track)->clips[0].startBeat, 4.0) << "Delete removed the left half";
}
