// TimelineClipLaneRenderToAudioTests.cpp -- "Render to audio track" on the clip lanes: the item in the Range tool's
// menu and in a clip's menu (opened by real right-clicks), its disabled text when no track has a mixer channel, the
// spans each hands the host, and the rebindable shortcut. The render itself is MainComponentRenderToAudioTests.cpp.
#include "TimelineClipLaneTestFixture.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Timeline/EditTool.h"
#include "UI/Timeline/SectionLimitHint.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRenderDrop.h"

using synth::TrackId;
using synth::ui::ClipRenderDrop;
using synth::ui::EditTool;
using synth::ui::RenderSpan;

namespace {

// Builds the menu a right-click asks for instead of showing it (a real juce::PopupMenu needs a display).
class MenuLane : public TimelineClipLaneArea {
public:
    using TimelineClipLaneArea::TimelineClipLaneArea;
    std::vector<juce::PopupMenu::Item> rangeMenu, clipMenu;

protected:
    void showRangeContextMenu(juce::Point<int>) override { rangeMenu = items(buildRangeContextMenu()); }
    void showClipContextMenu(synth::ClipId id, juce::Point<int> pos) override {
        clipMenu = items(buildClipContextMenu(id, pos));
    }

private:
    static std::vector<juce::PopupMenu::Item> items(juce::PopupMenu menu) {
        std::vector<juce::PopupMenu::Item> out;
        juce::PopupMenu::MenuItemIterator it(menu);
        while (it.next())
            out.push_back(it.getItem());
        return out;
    }
};

struct Fixture {
    TimelineDoc doc;
    TimelineViewState state;
    ClipSelectionModel selection;
    AppUndoManager undo;
    MenuLane lane{state, selection};
    TrackId t0, t1, noChannel;
    std::vector<std::vector<RenderSpan>> requests;
    bool channelsAvailable = true;

    Fixture() {
        state.pixelsPerBeat = 40.0;
        state.snap = TimelineViewState::Snap::Quarter;
        lane.setTimelineDoc(&doc);
        lane.setUndoManager(&undo);
        lane.setSize(1200, 400);
        t0 = doc.addTrack(TrackKind::Midi, "Lead");
        t1 = doc.addTrack(TrackKind::Midi, "Bass");
        noChannel = doc.addTrack(TrackKind::Midi, "Loose");
        // Stands in for the host: every track but "Loose" reaches a channel.
        lane.renderableTracks = [this](const std::vector<TrackId>& tracks) {
            std::vector<TrackId> ok;
            for (const auto id : tracks)
                if (channelsAvailable && id != noChannel)
                    ok.push_back(id);
            return ok;
        };
        lane.onRenderToAudioRequested = [this](std::vector<RenderSpan> spans) { requests.push_back(spans); };
    }

    juce::Point<float> at(double beat, int row) const {
        return {(float)state.beatToX(beat), (float)(row * lane.getRowHeight() + lane.getRowHeight() / 2)};
    }
};

const juce::PopupMenu::Item* find(const std::vector<juce::PopupMenu::Item>& items, const juce::String& text) {
    for (const auto& item : items)
        if (item.text == text)
            return &item;
    return nullptr;
}

// The manager's default for this platform: Shift+Cmd+R on the Mac, Ctrl+Alt+Shift+R elsewhere (Ctrl+Shift+R is Repeat).
const juce::KeyPress shiftCmdR = ShortcutManager().getBinding("timelineRenderToAudioTrack");

} // namespace

TEST(TimelineClipLaneRenderToAudioTest, RangeMenuOffersTheItemOnceARightClickOpensIt) {
    Fixture f;
    f.lane.setActiveTool(EditTool::Range);
    f.doc.addClip(f.t0, 0.0, 8.0, "c");
    f.lane.setRange(f.t0, 2.0, f.t1, 6.0);

    f.lane.mouseDown(rightClick(f.lane, f.at(3.0, 0)));
    const auto* item = find(f.lane.rangeMenu, "Render to audio track");
    ASSERT_NE(item, nullptr) << "the range menu lists Render to audio track";
    EXPECT_TRUE(item->isEnabled);
    EXPECT_TRUE(item->shortcutKeyDescription.isNotEmpty()) << "the shortcut is named beside the item";

    item->action();
    ASSERT_EQ(f.requests.size(), 1u);
    ASSERT_EQ(f.requests[0].size(), 2u) << "one span per covered track";
    EXPECT_EQ(f.requests[0][0].track, f.t0);
    EXPECT_EQ(f.requests[0][1].track, f.t1);
    EXPECT_DOUBLE_EQ(f.requests[0][1].startBeat, 2.0);
    EXPECT_DOUBLE_EQ(f.requests[0][1].endBeat, 6.0);
}

TEST(TimelineClipLaneRenderToAudioTest, ARangeOverATrackWithNoChannelGreysTheItemWithTheReason) {
    Fixture f;
    f.lane.setActiveTool(EditTool::Range);
    f.lane.setRange(f.noChannel, 2.0, f.noChannel, 6.0);
    f.lane.mouseDown(rightClick(f.lane, f.at(3.0, 2)));

    const auto* item = find(f.lane.rangeMenu, "Render to audio track (no mixer channel)");
    ASSERT_NE(item, nullptr);
    EXPECT_FALSE(item->isEnabled);
    EXPECT_EQ(find(f.lane.rangeMenu, "Render to audio track"), nullptr);
}

TEST(TimelineClipLaneRenderToAudioTest, ClipMenuOffersTheItemAndRendersTheClipsSpan) {
    Fixture f;
    const auto clip = f.doc.addClip(f.t0, 4.0, 4.0, "Verse");
    f.lane.mouseDown(rightClick(f.lane, f.at(5.0, 0)));

    const auto* item = find(f.lane.clipMenu, "Render to audio track");
    ASSERT_NE(item, nullptr) << "the clip menu lists Render to audio track";
    EXPECT_TRUE(item->isEnabled);
    item->action();
    ASSERT_EQ(f.requests.size(), 1u);
    ASSERT_EQ(f.requests[0].size(), 1u);
    EXPECT_EQ(f.requests[0][0].track, f.t0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].endBeat, 8.0);
    EXPECT_TRUE(f.doc.getClip(clip) != nullptr);
}

TEST(TimelineClipLaneRenderToAudioTest, AnAudioClipsMenuOffersMakeASoundAndHandsOverTheClip) {
    Fixture f;
    const auto track = f.doc.addTrack(TrackKind::Audio, "Vox");
    const auto clip = f.doc.addClip(track, 4.0, 4.0, "Take");
    f.doc.setClipAsset(clip, "Audio/take-1.wav", 0.0);
    const auto midiClip = f.doc.addClip(f.t0, 4.0, 4.0, "Riff");
    synth::ClipId asked;
    f.lane.onMakeSoundRequested = [&asked](synth::ClipId id, juce::Rectangle<int>) { asked = id; };

    f.lane.mouseDown(rightClick(f.lane, f.at(5.0, 3)));
    const auto* item = find(f.lane.clipMenu, "Make a sound");
    ASSERT_NE(item, nullptr) << "an audio clip's menu lists Make a sound";
    ASSERT_TRUE(static_cast<bool>(item->action));
    item->action();
    EXPECT_EQ(asked, clip);

    f.lane.mouseDown(rightClick(f.lane, f.at(5.0, 0)));
    EXPECT_EQ(find(f.lane.clipMenu, "Make a sound"), nullptr) << "a MIDI clip has no audio to make a sound from";
    EXPECT_TRUE(f.doc.getClip(midiClip) != nullptr);
}

TEST(TimelineClipLaneRenderToAudioTest, SeveralSelectedClipsRenderTheirUnionOnEachTrack) {
    Fixture f;
    const auto a = f.doc.addClip(f.t0, 0.0, 2.0, "a");
    const auto b = f.doc.addClip(f.t0, 6.0, 2.0, "b");
    const auto c = f.doc.addClip(f.t1, 1.0, 3.0, "c");
    f.selection.setSelection({a, b, c});
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 0)));

    const auto* item = find(f.lane.clipMenu, "Render to audio track");
    ASSERT_NE(item, nullptr);
    item->action();
    ASSERT_EQ(f.requests.size(), 1u);
    ASSERT_EQ(f.requests[0].size(), 2u);
    EXPECT_EQ(f.requests[0][0].track, f.t0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].startBeat, 0.0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].endBeat, 8.0) << "the union of the selected clips on that track";
    EXPECT_EQ(f.requests[0][1].track, f.t1);
    EXPECT_DOUBLE_EQ(f.requests[0][1].endBeat, 4.0);
}

TEST(TimelineClipLaneRenderToAudioTest, ClipMenuGreysTheItemForATrackWithNoChannel) {
    Fixture f;
    f.doc.addClip(f.noChannel, 0.0, 4.0, "x");
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 2)));
    const auto* item = find(f.lane.clipMenu, "Render to audio track (no mixer channel)");
    ASSERT_NE(item, nullptr);
    EXPECT_FALSE(item->isEnabled);
}

TEST(TimelineClipLaneRenderToAudioTest, TheShortcutRendersTheRangeElseTheSelectedClips) {
    Fixture f;
    ShortcutManager manager;
    f.lane.setShortcutManager(&manager);
    EXPECT_TRUE(shiftCmdR.isValid());
    EXPECT_EQ(ShortcutManager::getCategory("timelineRenderToAudioTrack"), ShortcutCategory::Timeline);
    EXPECT_TRUE(ShortcutManager::getActionDescription("timelineRenderToAudioTrack").isNotEmpty());
    EXPECT_TRUE(manager.getConflictingAction("timelineRenderToAudioTrack", shiftCmdR).isEmpty())
        << "the default is free in every category";

    EXPECT_FALSE(f.lane.keyPressed(shiftCmdR)) << "no range and no selection: the key falls through";

    const auto clip = f.doc.addClip(f.t0, 2.0, 2.0, "c");
    f.selection.setSelection({clip});
    EXPECT_TRUE(f.lane.keyPressed(shiftCmdR));
    ASSERT_EQ(f.requests.size(), 1u);
    EXPECT_DOUBLE_EQ(f.requests[0][0].startBeat, 2.0);

    f.lane.setActiveTool(EditTool::Range);
    f.lane.setRange(f.t0, 1.0, f.t1, 5.0);
    EXPECT_TRUE(f.lane.keyPressed(shiftCmdR));
    ASSERT_EQ(f.requests.size(), 2u);
    EXPECT_EQ(f.requests[1].size(), 2u) << "a live range wins over the clip selection";

    const juce::KeyPress rebound('k', juce::ModifierKeys::altModifier, 0);
    manager.setBinding("timelineRenderToAudioTrack", rebound);
    EXPECT_FALSE(f.lane.keyPressed(shiftCmdR));
    EXPECT_TRUE(f.lane.keyPressed(rebound));
    EXPECT_EQ(f.requests.size(), 3u);
}

TEST(TimelineClipLaneRenderToAudioTest, WithoutAHostTheItemIsNeverOffered) {
    Fixture f;
    f.lane.onRenderToAudioRequested = nullptr;
    f.doc.addClip(f.t0, 0.0, 4.0, "c");
    f.lane.mouseDown(rightClick(f.lane, f.at(1.0, 0)));
    EXPECT_EQ(find(f.lane.clipMenu, "Render to audio track"), nullptr);
    EXPECT_FALSE(f.lane.keyPressed(shiftCmdR));
}

namespace {

// A lane with an audio track under the three MIDI ones (row 3) and a clip on "Lead" at beats 4..8, dragged by the
// mouse.
struct DragFixture : Fixture {
    TrackId audio;
    synth::ClipId clip;
    juce::Point<float> press;

    DragFixture() {
        audio = doc.addTrack(TrackKind::Audio, "Audio 1");
        clip = doc.addClip(t0, 4.0, 4.0, "Verse");
        press = at(5.0, 0);
    }
    void start(juce::Point<float> to) {
        lane.mouseDown(leftClick(lane, press));
        drag(to);
    }
    void drag(juce::Point<float> to) { lane.mouseDrag(leftDrag(lane, to, press)); }
    void release(juce::Point<float> where) { lane.mouseUp(leftDrag(lane, where, press)); }
    double clipStart() const { return doc.getClip(clip)->startBeat; }
};

} // namespace

TEST(TimelineClipLaneRenderDropTest, DroppingAMidiClipOnAnAudioTrackAsksForARenderThereAndMovesNothing) {
    DragFixture f;
    const auto to = f.at(8.0, 3); // three beats later, on the audio row
    f.start(to);

    const auto& drop = f.lane.getRenderDropForTest();
    EXPECT_EQ(drop.state(), ClipRenderDrop::State::Render);
    EXPECT_EQ(f.lane.getEffectiveGeometryForTest(f.clip)->first, 4.0) << "the dragged clip stays where it is";
    EXPECT_EQ(f.lane.getPreviewRowDeltaForTest(), 0);
    const auto ghost = drop.ghostRect(f.lane.getRowLayout());
    EXPECT_EQ(ghost, TimelineClipLaneArea::computeClipRect(f.state, 3, 7.0, 4.0, f.lane.getRowHeight()));

    f.release(to);
    ASSERT_EQ(f.requests.size(), 1u);
    ASSERT_EQ(f.requests[0].size(), 1u);
    EXPECT_EQ(f.requests[0][0].track, f.t0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].endBeat, 8.0);
    ASSERT_TRUE(f.requests[0][0].dropTrack.has_value());
    EXPECT_EQ(*f.requests[0][0].dropTrack, f.audio);
    EXPECT_DOUBLE_EQ(f.requests[0][0].dropStartBeat, 7.0) << "where the ghost was";
    EXPECT_DOUBLE_EQ(f.clipStart(), 4.0);
    EXPECT_FALSE(f.undo.canUndo()) << "the lane edits nothing: the render is the one undo step";
}

TEST(TimelineClipLaneRenderDropTest, TheGhostHoldsItsPlaceUntilTheHostIsDoneWithTheRender) {
    DragFixture f;
    const auto to = f.at(8.0, 3);
    f.start(to);
    f.release(to);
    const auto& drop = f.lane.getRenderDropForTest();
    EXPECT_TRUE(drop.isPending()) << "no gap between letting go and the clip landing";
    f.requests.clear(); // landed, failed or cancelled: the host lets the spans go
    EXPECT_FALSE(drop.isPending());
}

TEST(TimelineClipLaneRenderDropTest, StraightDownRendersInPlace) {
    DragFixture f;
    const auto to = f.at(5.0, 3);
    f.start(to);
    f.release(to);
    ASSERT_EQ(f.requests.size(), 1u);
    EXPECT_DOUBLE_EQ(f.requests[0][0].dropStartBeat, 4.0);
}

TEST(TimelineClipLaneRenderDropTest, BackOnAMidiRowItIsAnOrdinaryMoveAgain) {
    DragFixture f;
    f.start(f.at(5.0, 3));
    EXPECT_EQ(f.lane.getMouseCursor(), juce::MouseCursor(juce::MouseCursor::CopyingCursor));
    f.drag(f.at(5.0, 0));
    EXPECT_EQ(f.lane.getMouseCursor(), juce::MouseCursor(juce::MouseCursor::DraggingHandCursor))
        << "back home, the copy cursor of the render is gone";
    f.drag(f.at(7.0, 1));
    EXPECT_EQ(f.lane.getRenderDropForTest().state(), ClipRenderDrop::State::Off);
    EXPECT_EQ(f.lane.getPreviewRowDeltaForTest(), 1);
    f.release(f.at(7.0, 1));
    EXPECT_TRUE(f.requests.empty());
    EXPECT_EQ(f.doc.getTrackForClip(f.clip)->id, f.t1);
    EXPECT_DOUBLE_EQ(f.clipStart(), 6.0);
}

TEST(TimelineClipLaneRenderDropTest, EscapeAbandonsTheRender) {
    DragFixture f;
    f.start(f.at(8.0, 3));
    EXPECT_TRUE(f.lane.cancelDrag());
    EXPECT_EQ(f.lane.getRenderDropForTest().state(), ClipRenderDrop::State::Off);
    f.release(f.at(8.0, 3));
    EXPECT_TRUE(f.requests.empty());
    EXPECT_DOUBLE_EQ(f.clipStart(), 4.0);
}

TEST(TimelineClipLaneRenderDropTest, ATrackWithNoChannelSaysWhyAndTheReleaseDoesNothing) {
    DragFixture f;
    f.channelsAvailable = false;
    const auto to = f.at(8.0, 3);
    f.start(to);
    EXPECT_EQ(f.lane.getRenderDropForTest().state(), ClipRenderDrop::State::Blocked);
    EXPECT_EQ(f.lane.getLimitHint().getShownText(), "No mixer channel to render from") << "shown beside the pointer";
    EXPECT_TRUE(f.lane.getRenderDropForTest().ghostRect(f.lane.getRowLayout()).isEmpty()) << "nothing to preview";
    f.release(to);
    EXPECT_TRUE(f.requests.empty());
    EXPECT_DOUBLE_EQ(f.clipStart(), 4.0);
}

TEST(TimelineClipLaneRenderDropTest, ClipsFromTwoTracksCannotShareOneDrop) {
    DragFixture f;
    const auto other = f.doc.addClip(f.t1, 4.0, 4.0, "Low");
    f.selection.setSelection({f.clip, other});
    const auto to = f.at(8.0, 3);
    f.start(to);
    EXPECT_EQ(f.lane.getRenderDropForTest().state(), ClipRenderDrop::State::Blocked);
    f.release(to);
    EXPECT_TRUE(f.requests.empty());
    EXPECT_DOUBLE_EQ(f.clipStart(), 4.0);
}

TEST(TimelineClipLaneRenderDropTest, SeveralClipsOfOneTrackDropAsTheirUnion) {
    DragFixture f;
    const auto later = f.doc.addClip(f.t0, 10.0, 2.0, "Tail");
    f.selection.setSelection({f.clip, later});
    const auto to = f.at(6.0, 3);
    f.start(to);
    f.release(to);
    ASSERT_EQ(f.requests.size(), 1u);
    EXPECT_DOUBLE_EQ(f.requests[0][0].startBeat, 4.0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].endBeat, 12.0);
    EXPECT_DOUBLE_EQ(f.requests[0][0].dropStartBeat, 5.0);
}

TEST(TimelineClipLaneRenderDropTest, TheGhostIsPaintedOnTheAudioRow) {
    DragFixture f;
    const auto paint = [&f] {
        juce::Image image(juce::Image::ARGB, f.lane.getWidth(), f.lane.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        f.lane.paintEntireComponent(g, true);
        return image;
    };
    const auto probe = f.at(10.0, 3).toInt();
    const auto before = paint().getPixelAt(probe.x, probe.y);
    f.start(f.at(8.0, 3));
    EXPECT_NE(paint().getPixelAt(probe.x, probe.y), before);
}
