// AskSynthyTimelineTests.cpp -- "Ask Synthy about this" on the timeline: a clip's menu (picking it selects a clip that
// was not selected, and keeps a multi-selection whole), the range menu, and a track header's menu (picking it selects
// the track unless it is selected already).

#include "../Timeline/TimelineClipLane/TimelineClipLaneTestFixture.h"
#include "AskSynthyTestSupport.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"

namespace {

class AskLane : public TimelineClipLaneArea {
public:
    using TimelineClipLaneArea::TimelineClipLaneArea;
    juce::PopupMenu clipMenu(ClipId id) { return buildClipContextMenu(id, {0, 0}); }
    juce::PopupMenu rangeMenu() { return buildRangeContextMenu(); }
};

struct AskRig {
    TimelineDoc doc;
    TimelineViewState state;
    ClipSelectionModel selection;
    AppUndoManager undo;
    AskLane lane{state, selection};
    ClipId first, second;
    synth::TrackId track;

    AskRig() {
        lane.setTimelineDoc(&doc);
        lane.setUndoManager(&undo);
        lane.setSize(1200, 400);
        track = doc.addTrack(TrackKind::Midi, "Keys");
        first = doc.addClip(track, 0.0, 4.0, "Intro");
        second = doc.addClip(track, 8.0, 4.0, "Verse");
    }
};

class StubHost : public synth::ui::TrackHeaderHost {
public:
    std::vector<BindingOption> getAvailableTrackInNodes(synth::TrackId) override { return {}; }
    juce::String getNodeDisplayName(const juce::String&) override { return {}; }
    void bindTrackTo(synth::TrackId, const juce::String&) override {}
    void createAndBindTrackInNode(synth::TrackId) override {}
    void selectNodeInGraph(const juce::String&) override {}
    void deleteTrack(synth::TrackId) override {}
    void performTrackEdit(const std::function<void()>& mutation) override {
        if (mutation)
            mutation();
    }
    void addMidiTrack() override {}
    void addAudioTrack() override {}
    void addInstrumentTrack(const juce::String&, bool) override {}
    std::vector<PluginLaneOption> getAvailablePluginLaneOptions() const override { return {}; }
    synth::LaneId addPluginAutomationLane(const PluginLaneOption&) override { return {}; }
};

} // namespace

TEST(AskSynthyTimeline, AClipMenuOffersItAndPickingSelectsAClipThatWasNotSelected) {
    asktest::HandlerGuard guard;
    AskRig rig;
    rig.selection.setSelection({rig.second});
    const auto item = asktest::findAskItem(rig.lane.clipMenu(rig.first));
    ASSERT_TRUE(item.has_value());
    EXPECT_EQ(item->shortcutKeyDescription, "Opt+Cmd+A");
    item->action();
    EXPECT_EQ(rig.selection.getSelected(), std::vector<ClipId>{rig.first}) << "the clicked clip is the selection";
    ASSERT_EQ(guard.asks.size(), 1u);
    EXPECT_FALSE(guard.asks[0].control.has_value());
}

TEST(AskSynthyTimeline, AClipInAMultiSelectionKeepsTheWholeSelection) {
    asktest::HandlerGuard guard;
    AskRig rig;
    rig.selection.setSelection({rig.first, rig.second});
    asktest::findAskItem(rig.lane.clipMenu(rig.first))->action();
    EXPECT_EQ(rig.selection.getSelected().size(), 2u);
    EXPECT_EQ(guard.asks.size(), 1u);
}

TEST(AskSynthyTimeline, NoItemWithoutAHandlerAndTheRangeMenuOffersIt) {
    AskRig rig;
    synth::ui::asksynthy::setHandler(nullptr);
    EXPECT_FALSE(asktest::findAskItem(rig.lane.clipMenu(rig.first)).has_value());

    asktest::HandlerGuard guard;
    rig.lane.setRange(rig.track, 0.0, rig.track, 4.0);
    const auto item = asktest::findAskItem(rig.lane.rangeMenu());
    ASSERT_TRUE(item.has_value()) << "the range is the selection: its menu offers the ask";
    item->action();
    EXPECT_EQ(guard.asks.size(), 1u);
}

TEST(AskSynthyTimeline, ATrackHeaderMenuOffersItAndPickingSelectsTheTrack) {
    asktest::HandlerGuard guard;
    synth::TimelineDoc doc;
    StubHost host;
    const auto id = doc.addTrack(TrackKind::Midi, "Bass");
    synth::ui::TimelineTrackHeaderComponent header(doc, id, &host);
    header.setSize(160, synth::ui::TimelineTrackHeaderComponent::kRowHeight);
    int selectRequests = 0;
    header.onSelectRequested = [&](const juce::ModifierKeys&) {
        ++selectRequests;
        header.setSelected(true);
    };

    juce::PopupMenu captured;
    header.setShowContextMenuHookForTest([&](juce::PopupMenu& menu) { captured = menu; });
    header.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {5.0f, 5.0f},
                                      juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 0.0f, 0.0f, 0.0f,
                                      0.0f, 0.0f, &header, &header, juce::Time::getCurrentTime(), {5.0f, 5.0f},
                                      juce::Time::getCurrentTime(), 1, false));
    header.setShowContextMenuHookForTest(nullptr);

    const auto item = asktest::findAskItem(captured);
    ASSERT_TRUE(item.has_value()) << "the row's right-click menu names the ask";
    item->action();
    EXPECT_EQ(selectRequests, 1) << "a row outside the selection joins it first";
    EXPECT_EQ(guard.asks.size(), 1u);
    item->action();
    EXPECT_EQ(selectRequests, 1) << "a selected row is left as it is";
}
