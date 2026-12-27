// AutomationLanesFoldMotionTests.cpp -- every way a lane comes into sight (a track's fold arrow, the A key, Automate
// from a knob or the lane choices, undo and redo, a folder) passes through the heights between, and the rows below only
// ever move towards where they end up. Headless: the animated path is forced (FadeAnimateGuard) and the tween stepped.

#include "../../Layout/BottomDockActiveTabResetGuard.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AI/AIProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "AutomationLanesMenuFixture.h"
#include "MainComponent/MainComponent.h"
#include "UI/Timeline/TrackFolderFold.h"
#include "UserSettings.h"
#include <cmath>
#include <functional>
#include <vector>

using namespace lane_menu_test;
using synth::TrackKind;

namespace {

// The measures of one panel that a lane coming or going moves: each track's extra height and header y, top to bottom.
std::vector<int> measure(synth::ui::TimelinePanelComponent& panel, int tracks) {
    std::vector<int> values;
    for (int i = 0; i < tracks; ++i) {
        values.push_back(panel.getClipLaneArea().getRowLayout().trackExtraHeight(i));
        values.push_back(panel.getTrackHeaderAt(i)->getY());
    }
    return values;
}

// Runs `act` and samples the motion it starts: the first frame is the layout as it was, each value then only moves
// towards its end value, something is part way at the middle, and the landing leaves nothing in flight.
void expectSmooth(synth::ui::TimelinePanelComponent& panel, int tracks, const std::function<void()>& act,
                  const char* what) {
    SCOPED_TRACE(what);
    auto& lanes = panel.getAutomationLanes();
    const auto before = measure(panel, tracks);
    act();
    ASSERT_TRUE(lanes.isBlockMotionAnimating());
    std::vector<std::vector<int>> samples{measure(panel, tracks)};
    for (const float t : {0.02f, 0.25f, 0.5f, 0.75f, 0.98f}) {
        lanes.stepBlockMotionForTest(t);
        samples.push_back(measure(panel, tracks));
    }
    lanes.stepBlockMotionForTest(1.0f);
    EXPECT_FALSE(lanes.isBlockMotionAnimating());
    const auto after = measure(panel, tracks);
    samples.push_back(after);

    EXPECT_EQ(samples.front(), before) << "frame 0 is what was on screen";
    ASSERT_NE(before, after) << "the step changes something";
    for (size_t i = 0; i < before.size(); ++i) {
        const int direction = after[i] > before[i] ? 1 : (after[i] < before[i] ? -1 : 0);
        int last = before[i];
        for (const auto& sample : samples) {
            if (direction == 0)
                EXPECT_EQ(sample[i], before[i]) << "value " << i << " must not move";
            else
                EXPECT_GE((sample[i] - last) * direction, 0) << "value " << i << " turned back";
            last = sample[i];
        }
        if (std::abs(after[i] - before[i]) > 4)
            EXPECT_TRUE(samples[3][i] != before[i] && samples[3][i] != after[i]) << "value " << i << " jumped";
    }
}

// "Bass" with a lane, "Pad" with none, "Lead" with a lane below them: all folded.
struct FoldScene : MenuPanel {
    synth::TrackId pad, lead;

    FoldScene() {
        panel.setTrackAutomationExpanded(track, false);
        pad = doc.addTrack(TrackKind::Midi, "Pad");
        lead = doc.addTrack(TrackKind::Midi, "Lead");
        addLane(lead, "detune");
    }
    synth::ui::TimelineAutomationLanes& lanes() { return panel.getAutomationLanes(); }
    int extra(synth::TrackId id) { return panel.getClipLaneArea().getRowLayout().trackExtraHeight(indexOf(id)); }
    void arrow(synth::TrackId id) {
        auto* head = panel.getTrackHeaderAt(indexOf(id));
        head->onAutomationToggleRequested(id);
    }
};

class QuietProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "Quiet"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"Model"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return "Model"; }
    void setRequestTimeoutMs(int) override {}
    int getRequestTimeoutMs() const override { return 1000; }
};

// The app with three MIDI tracks; the first plays Track In -> Oscillator -> Filter, so its cutoff lane lands there.
struct AutomateScene {
    BottomDockActiveTabResetGuardMDT tabGuard;
    MainComponent mc{std::make_unique<QuietProvider>()};
    juce::AudioProcessorGraph::NodeID filterId;

    AutomateScene() {
        mc.setSize(1600, 900);
        if (auto* welcome = mc.getWelcomeScreenForTest())
            welcome->setVisible(false);
        for (int i = 0; i < 3; ++i)
            mc.simulateAddMidiTrackClick();
        if (!mc.isBottomDockConfiguredVisible())
            mc.simulateToggleBottomPanelClick();
        auto& graph = mc.getAudioEngine().getGraph();
        const auto trackInUuid = mc.getTimelineDoc().getTracks()[0].bindingUuid;
        juce::AudioProcessorGraph::Node::Ptr trackIn;
        for (auto* node : graph.getNodes())
            if (node->properties["uuid"].toString() == trackInUuid)
                trackIn = node;
        auto osc = graph.addNode(synth::AIStateMapper::createModule("Oscillator"));
        auto filter = graph.addNode(synth::AIStateMapper::createModule("Filter"));
        filterId = filter->nodeID;
        EXPECT_TRUE(trackIn != nullptr);
        graph.addConnection({{trackIn->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                             {osc->nodeID, juce::AudioProcessorGraph::midiChannelIndex}});
        graph.addConnection({{osc->nodeID, 0}, {filter->nodeID, 0}});
    }
    synth::ui::TimelinePanelComponent& panel() { return mc.getTimelinePanel(); }
    synth::TrackId first() { return mc.getTimelineDoc().getTracks()[0].id; }
    int tracks() { return (int)mc.getTimelineDoc().getTracks().size(); }
    void automate() { mc.automateParameter(filterId, "cutoff"); }
};

} // namespace

TEST(AutomationLanesFoldMotionTest, TheFoldArrowOpensAndFoldsATrackThroughTheHeightsBetween) {
    FoldScene f;
    FadeAnimateGuard animate;
    expectSmooth(f.panel, 3, [&] { f.arrow(f.track); }, "open a track with lanes");
    expectSmooth(f.panel, 3, [&] { f.arrow(f.track); }, "fold it");
    EXPECT_EQ(f.header(f.lane), nullptr) << "a folded track's rows go once the fold lands";
    expectSmooth(f.panel, 3, [&] { f.arrow(f.pad); }, "open a track with no lanes");
    expectSmooth(f.panel, 3, [&] { f.arrow(f.pad); }, "fold it");
    EXPECT_EQ(f.lanes().addRowFor(f.pad), nullptr);
}

TEST(AutomationLanesFoldMotionTest, TheAKeyMovesEverySelectedTrackTogether) {
    FoldScene f;
    FadeAnimateGuard animate;
    f.panel.selectTracks({f.track, f.lead}, f.track);
    auto* head = f.panel.getTrackHeaderAt(0);
    ASSERT_TRUE(head->onAutomationToggleSelectionRequested != nullptr);
    expectSmooth(f.panel, 3, [&] { head->onAutomationToggleSelectionRequested(f.track); }, "A opens");
    expectSmooth(f.panel, 3, [&] { head->onAutomationToggleSelectionRequested(f.track); }, "A folds");
}

TEST(AutomationLanesFoldMotionTest, TheEditorAndHeaderAreCutAtTheFoldsBottomEdge) {
    FoldScene f;
    FadeAnimateGuard animate;
    f.arrow(f.track);
    f.lanes().stepBlockMotionForTest(0.25f);
    ASSERT_NE(f.header(f.lane), nullptr);
    EXPECT_EQ(f.header(f.lane)->getHeight(), f.extra(f.track));
    EXPECT_EQ(f.panel.laneEditorForTest(f.lane)->getHeight(), f.extra(f.track));
    EXPECT_GT(f.extra(f.track), 0);
}

TEST(AutomationLanesFoldMotionTest, PressingAgainMidFoldTurnsRoundFromWhereItIs) {
    FoldScene f;
    FadeAnimateGuard animate;
    f.arrow(f.track);
    f.lanes().stepBlockMotionForTest(0.5f);
    const int half = f.extra(f.track);
    f.arrow(f.track);
    EXPECT_EQ(f.extra(f.track), half);
    f.lanes().stepBlockMotionForTest(0.5f);
    EXPECT_LT(f.extra(f.track), half);
    const int closing = f.extra(f.track);
    f.arrow(f.track);
    EXPECT_EQ(f.extra(f.track), closing);
    f.lanes().stepBlockMotionForTest(1.0f);
    EXPECT_EQ(f.extra(f.track), f.lanes().laneRowHeight(f.lane));
}

TEST(AutomationLanesFoldMotionTest, ReduceMotionAndAnimationsOffFoldAtOnce) {
    for (const auto mode : {synth::ui::AnimationMode::reduced, synth::ui::AnimationMode::off}) {
        FoldScene f;
        FadeAnimateGuard guard(mode);
        f.arrow(f.track);
        EXPECT_FALSE(f.lanes().isBlockMotionAnimating());
        EXPECT_EQ(f.extra(f.track), f.lanes().laneRowHeight(f.lane));
        f.arrow(f.track);
        EXPECT_EQ(f.extra(f.track), 0);
    }
}

TEST(AutomationLanesFoldMotionTest, ALoadDuringAFoldLandsAtOnce) {
    FoldScene f;
    FadeAnimateGuard animate;
    const auto saved = f.doc.toVar();
    f.arrow(f.track);
    f.lanes().stepBlockMotionForTest(0.5f);
    ASSERT_TRUE(f.doc.fromVar(saved));
    EXPECT_EQ(f.extra(f.track), f.lanes().laneRowHeight(f.lane));
}

TEST(AutomationLanesFoldMotionTest, UnfoldingAFolderBringsItsOpenLanesBackThroughTheHeightsBetween) {
    FoldScene f;
    f.arrow(f.track);
    const auto folder = f.doc.groupTracks({f.track}, "Folder", 0);
    ASSERT_TRUE(folder.isValid());
    FadeAnimateGuard animate;
    const int leadIndex = f.indexOf(f.lead);
    const int open = f.panel.getTrackHeaderAt(leadIndex)->getY();
    auto& chevron = f.panel.getTrackHeaderAt(f.indexOf(folder))->getFoldArrow();
    chevron.onClick(); // a folder's chevron folds its tracks
    f.panel.getFolderFoldForTest().landForTest();
    const int folded = f.panel.getTrackHeaderAt(leadIndex)->getY();
    ASSERT_LT(folded, open);
    chevron.onClick();
    int last = folded;
    for (const float t : {0.25f, 0.5f, 0.75f}) {
        f.panel.getFolderFoldForTest().stepForTest(t);
        const int y = f.panel.getTrackHeaderAt(leadIndex)->getY();
        EXPECT_GT(y, last);
        EXPECT_LT(y, open);
        last = y;
    }
    f.panel.getFolderFoldForTest().landForTest();
    EXPECT_EQ(f.panel.getTrackHeaderAt(leadIndex)->getY(), open);
}

TEST(AutomationLanesFoldMotionTest, AutomateOnAFoldedTrackAndOnAnOpenEmptyOneGrowsTheLaneIn) {
    FadeAnimateGuard animate;
    {
        AutomateScene s;
        expectSmooth(s.panel(), s.tracks(), [&] { s.automate(); }, "knob Automate, folded track");
    }
    AutomateScene s;
    s.panel().setTrackAutomationExpanded(s.first(), true);
    s.panel().getAutomationLanes().stepBlockMotionForTest(1.0f);
    expectSmooth(s.panel(), s.tracks(), [&] { s.automate(); }, "knob Automate, open track with no lanes");
    expectSmooth(s.panel(), s.tracks(), [&] { s.mc.getUndoManager().undo(); }, "undo");
    expectSmooth(s.panel(), s.tracks(), [&] { s.mc.getUndoManager().redo(); }, "redo");
}

// The mixer column's and the plugin card's Automate add through the host.
TEST(AutomationLanesFoldMotionTest, AutomateThroughTheLaneChoicesGrowsTheLaneIn) {
    FadeAnimateGuard animate;
    AutomateScene s;
    synth::ui::TrackHeaderHost::PluginLaneOption option;
    option.nodeUuid = juce::Uuid().toDashedString();
    s.mc.getAudioEngine().getGraph().getNodeForId(s.filterId)->properties.set("uuid", option.nodeUuid);
    option.paramId = "resonance";
    expectSmooth(
        s.panel(), s.tracks(), [&] { s.mc.trackHeaderHostForTest().addPluginAutomationLane(option); },
        "added from the lane choices, folded track");
}

// The Add automation picker adds to the track it was opened from, then shows the lane the way a knob's does.
TEST(AutomationLanesFoldMotionTest, AddAutomationFromThePickerGrowsTheLaneIn) {
    FadeAnimateGuard animate;
    AutomateScene s;
    const auto parameters = s.mc.getAutomatableParametersForTest(s.first());
    ASSERT_FALSE(parameters.empty());
    expectSmooth(
        s.panel(), s.tracks(),
        [&] { s.panel().showAutomationLane(s.mc.addAutomationLaneForTest(s.first(), parameters.front())); },
        "picked in Add automation, folded track");
}

// The dock is closed: nothing can be seen growing until it has slid open, so the lane waits for that.
TEST(AutomationLanesFoldMotionTest, ALaneMadeOnAnOpenTrackBehindAClosedDockWaitsAndThenGrows) {
    FadeAnimateGuard animate;
    AutomateScene s;
    s.panel().setTrackAutomationExpanded(s.first(), true);
    auto& lanes = s.panel().getAutomationLanes();
    lanes.stepBlockMotionForTest(1.0f);
    const int emptyExtra = s.panel().getClipLaneArea().getRowLayout().trackExtraHeight(0);
    s.mc.simulateToggleBottomPanelClick(); // close
    auto& slide = s.mc.panelSlideForTest(MainComponent::SlidingPanel::Timeline);
    slide.snapTo(0.0f);
    slide.retarget(1.0f, false);
    slide.snapTo(0.3f);
    slide.retarget(1.0f, true);
    ASSERT_TRUE(slide.isMoving());
    s.automate();
    EXPECT_EQ(s.panel().getClipLaneArea().getRowLayout().trackExtraHeight(0), emptyExtra) << "held while it slides";
    slide.snapTo(1.0f);
    s.mc.resized();
    slide.runSettled();
    expectSmooth(s.panel(), s.tracks(), [] {}, "grows once the dock has settled");
}

// The dock shows the Mixer: the Timeline cross-fades in, and the lane waits until it can be seen.
TEST(AutomationLanesFoldMotionTest, ALaneMadeFromTheMixerTabGrowsOnceTheTimelineHasFadedIn) {
    FadeAnimateGuard animate;
    AutomateScene s;
    s.panel().setTrackAutomationExpanded(s.first(), true);
    s.panel().getAutomationLanes().stepBlockMotionForTest(1.0f);
    const int emptyExtra = s.panel().getClipLaneArea().getRowLayout().trackExtraHeight(0);
    auto& dock = s.mc.getBottomDock();
    dock.setActiveTab(synth::ui::BottomDockComponent::Tab::Mixer);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    ASSERT_EQ(dock.getActiveTab(), synth::ui::BottomDockComponent::Tab::Mixer);
    s.automate();
    EXPECT_EQ(s.panel().getClipLaneArea().getRowLayout().trackExtraHeight(0), emptyExtra) << "held while it fades";
    expectSmooth(
        s.panel(), s.tracks(), [] { synth::ui::FadeVisibility::stepAllForTest(1.0f); }, "grows once the tab is in");
}
