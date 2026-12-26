// HandOnLaneAppTests.cpp -- one rule for every way of turning a parameter, through the whole app: the module card's
// knob, the same knob on a folded macro, a mixer fader, a MIDI controller and the arrow keys each take a playing Read
// lane's parameter, the lane shows the hand, and after the wait the lane takes it back. Runs on
// Tools/ui-verify/fixtures/faced-macro-controls.agsproj, clocked offline; the wait runs on a fake clock.

#include "../../Layout/BottomDockActiveTabResetGuard.h"
#include "../../MidiRemote/MidiRemoteMockProvider.h"
#include "../TimelinePanel/TimelinePanelTestEvents.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Modules/ModuleBase.h"
#include "TestPaths.h"
#include "Timeline/AutomationRecorder.h"
#include "Transport/OfflineTransportDriver.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/KeyGlide/KeyGlideHost.h"
#include "UI/Settings/PreferencesSettingsTab/PreferencesSettingsTab.h"
#include "UI/Timeline/AutomationLanes/LaneHand/LaneHandMark.h"
#include "UI/Timeline/HandWaitSetting.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace {

using Phase = synth::HandOnLane::Phase;
using NodeID = juce::AudioProcessorGraph::NodeID;

constexpr const char* kDevice = "hand-on-lane-controller";
constexpr int kCc = 30;
constexpr int kGlideBlocks = 40;

struct HandApp {
    BottomDockActiveTabResetGuardMDT dockGuard; // the dock opens and persists its state
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    double nowMs = 1000.0; // the recorder's and the MIDI engine's clock
    NodeID filter, strip;

    HandApp() {
        mc.setSize(1600, 1000);
        mc.getAudioEngine().suspendDeviceCallback();
        const auto project =
            juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("faced-macro-controls.agsproj");
        EXPECT_TRUE(mc.openProjectForTest(project));
        auto& graph = mc.getAudioEngine().getGraph();
        for (auto* node : graph.getNodes())
            if (node->getProcessor()->getName() == "Filter")
                filter = node->nodeID;
        auto added = graph.addNode(synth::AIStateMapper::createModule("Channel Strip"));
        added->properties.set("uuid", "hand-on-lane-strip");
        dynamic_cast<ModuleBase*>(added->getProcessor())->setNodeUuid("hand-on-lane-strip");
        strip = added->nodeID;
        driver = std::make_unique<synth::OfflineTransportDriver>(mc.getAudioEngine(), 48000.0, 512, 2);
        recorder().setClock([this] { return nowMs; });
        remote().setClock([this] { return nowMs; });
        remote().setDefaultTakeover(synth::Takeover::jump);
    }
    ~HandApp() { remote().endAllGestures(); }

    synth::AutomationRecorder& recorder() { return mc.getAutomationRecorder(); }
    synth::midi::RemoteEngine& remote() { return mc.getRemoteEngineForTest(); }
    juce::RangedAudioParameter& param(NodeID node, const char* id) {
        return *findParameterByID(mc.getAudioEngine().getGraph().getNodeForId(node)->getProcessor(), id);
    }

    // A Read lane on the parameter with one point at `value`, open in the timeline.
    synth::LaneId automate(NodeID node, const char* id, double value) {
        mc.automateParameter(node, id);
        auto& doc = mc.getTimelineDoc();
        for (const auto& track : doc.getTracks())
            for (const auto& lane : track.lanes)
                if (lane.paramId == id) {
                    const auto laneId = lane.id;
                    doc.addBreakpoint(laneId, 0.0, value);
                    return laneId;
                }
        return {};
    }
    synth::ui::AutomationLaneHeaderComponent* header(synth::LaneId lane) {
        return mc.getTimelinePanel().laneHeaderForTest(lane);
    }
    void run(int blocks) {
        recorder().update(); // the app's 10 Hz poll, before the blocks that follow it
        driver->renderBlocks(blocks);
        mc.getTimelinePanel().updateFromTransport(mc.getAudioEngine().getTransport().getPositionSnapshot(), 0.0);
    }

    juce::Component* cardKnob() {
        for (auto* card : mc.getGraphEditor().getModuleComponents())
            if (card->getNodeId() == filter)
                return card->findChildWithID("Cutoff");
        return nullptr;
    }
    // The folded macro card's knob: the Cutoff under the editor that is not the module card's own.
    static juce::Component* otherKnob(juce::Component& under, const juce::Component* own) {
        for (auto* child : under.getChildren()) {
            if (child != own && child->getComponentID() == "Cutoff")
                return child;
            if (auto* found = otherKnob(*child, own))
                return found;
        }
        return nullptr;
    }
    juce::Component* macroKnob() { return otherKnob(mc.getGraphEditor(), cardKnob()); }
    juce::Component* fader() {
        auto& dock = mc.getBottomDock();
        dock.setActiveTab(synth::ui::BottomDockComponent::Tab::Mixer);
        dock.rebuildIfStaleMixerViews();
        // By its title: the project has no other strip (the mixer headers reach too many files to include here).
        std::vector<juce::Component*> pending{&dock};
        while (!pending.empty()) {
            auto* c = pending.back();
            pending.pop_back();
            if (dynamic_cast<juce::Slider*>(c) != nullptr && c->getTitle().endsWith(" fader") &&
                !c->getTitle().startsWithIgnoreCase("master"))
                return c;
            for (auto* child : c->getChildren())
                pending.push_back(child);
        }
        return nullptr;
    }
    void sendCc(int value) {
        mc.getAudioEngine().handleIncomingMidiMessageFromSource(kDevice,
                                                                juce::MidiMessage::controllerEvent(1, kCc, value));
        remote().drain();
    }
    void learnCutoff() {
        auto& learn = mc.getMidiLearnControllerForTest();
        learn.arm(filter, "cutoff");
        remote().setSources({juce::String(kDevice)});
        sendCc(64);
        nowMs += synth::midi::kLearnSettleMs + 1.0;
        remote().drain();
        ASSERT_FALSE(learn.isArmed());
        nowMs += 1000.0;
        remote().drain();
    }
};

const juce::ModifierKeys kLeft(juce::ModifierKeys::leftButtonModifier);

// Press, move: the hand stays on it until let().
void grab(juce::Component& c, float dy) {
    const auto from = c.getLocalBounds().getCentre().toFloat();
    c.mouseDown(makeClickEvent(c, from, kLeft));
    c.mouseDrag(makeDragEvent(c, from + juce::Point<float>(0.0f, dy * 0.5f), from, kLeft));
    c.mouseDrag(makeDragEvent(c, from + juce::Point<float>(0.0f, dy), from, kLeft));
}
void let(juce::Component& c, float dy) {
    const auto from = c.getLocalBounds().getCentre().toFloat();
    c.mouseUp(makeDragEvent(c, from + juce::Point<float>(0.0f, dy), from, kLeft));
}

// The part every source shares once its value has moved: the hand holds against the lane and shows, and the lane takes
// over again. `release` lets go in the source's own way (nothing for a key).
void expectTheHandWinsThenTheLane(HandApp& app, synth::LaneId lane, juce::RangedAudioParameter& param, float laneValue,
                                  Phase whileOn, const std::function<void()>& release) {
    const float hand = param.getValue();
    ASSERT_GT(std::abs(hand - laneValue), 0.02f) << "the source did not turn the parameter";
    app.run(6);
    EXPECT_FLOAT_EQ(param.getValue(), hand) << "the lane overwrote the hand";
    auto* header = app.header(lane);
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getHandMark().phase(), whileOn);
    EXPECT_TRUE(header->getReadout().isShowingHand());
    EXPECT_FLOAT_EQ(header->getHandMark().amount(), 1.0f);

    app.nowMs += 200.0; // on it for longer than the shortest hold
    release();
    app.nowMs += synth::AutomationRecorder::kHandLingerMs;
    app.recorder().update();
    app.run(2);
    EXPECT_EQ(header->getHandMark().phase(), Phase::Gliding);
    EXPECT_NE(param.getValue(), hand);
    EXPECT_GT(std::abs(param.getValue() - laneValue), 0.001f) << "it glides, it does not jump";
    app.run(kGlideBlocks);
    EXPECT_NEAR(param.getValue(), laneValue, 0.002f);
    EXPECT_EQ(header->getHandMark().phase(), Phase::None);
    EXPECT_FALSE(header->getReadout().isShowingHand());
    EXPECT_EQ(app.mc.getTimelineDoc().getLane(lane)->points.size(), 1u) << "a Read lane is never written";
}

struct CutoffApp : HandApp {
    synth::LaneId lane;
    juce::RangedAudioParameter* cutoff = nullptr;
    float laneValue = 0.0f;
    CutoffApp() {
        lane = automate(filter, "cutoff", 1200.0);
        cutoff = &param(filter, "cutoff");
        laneValue = cutoff->convertTo0to1(1200.0f);
    }
    void play() {
        EXPECT_TRUE(mc.getAudioEngine().getTransport().play());
        run(4);
        EXPECT_NEAR(cutoff->getValue(), laneValue, 0.002f) << "the lane plays";
    }
};

} // namespace

TEST(HandOnLaneAppTest, TheCardsKnob) {
    CutoffApp app;
    ASSERT_TRUE(app.lane.isValid());
    app.play();
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    grab(*knob, -200.0f);
    expectTheHandWinsThenTheLane(app, app.lane, *app.cutoff, app.laneValue, Phase::Held, [&] { let(*knob, -200.0f); });
}

TEST(HandOnLaneAppTest, TheSameKnobOnAFoldedMacro) {
    CutoffApp app;
    app.play();
    auto* knob = app.macroKnob();
    ASSERT_NE(knob, nullptr);
    grab(*knob, -200.0f);
    expectTheHandWinsThenTheLane(app, app.lane, *app.cutoff, app.laneValue, Phase::Held, [&] { let(*knob, -200.0f); });
}

TEST(HandOnLaneAppTest, AMixerFader) {
    HandApp app;
    const auto lane = app.automate(app.strip, "gain", -6.0);
    ASSERT_TRUE(lane.isValid());
    auto& gain = app.param(app.strip, "gain");
    const float laneValue = gain.convertTo0to1(-6.0f);
    ASSERT_TRUE(app.mc.getAudioEngine().getTransport().play());
    app.run(4);
    auto* fader = app.fader();
    ASSERT_NE(fader, nullptr);
    grab(*fader, 40.0f);
    expectTheHandWinsThenTheLane(app, lane, gain, laneValue, Phase::Held, [&] { let(*fader, 40.0f); });
}

TEST(HandOnLaneAppTest, AnArrowKeyOnAFocusedKnob) {
    CutoffApp app;
    app.play();
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    for (int i = 0; i < 6; ++i)
        ASSERT_TRUE(knob->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    expectTheHandWinsThenTheLane(app, app.lane, *app.cutoff, app.laneValue, Phase::Waiting, [] {});
}

// The key is still down but its repeats have not come yet (the system's repeat delay can be longer than the wait): the
// hand is still there.
TEST(HandOnLaneAppTest, AnArrowKeyHeldDownKeepsTheHandPastTheWait) {
    CutoffApp app;
    const juce::ScopeGuard letGo{[] { synth::ui::setHeldKeys(std::nullopt); }};
    app.play();
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    synth::ui::setHeldKeys(synth::ui::HeldKeys{{juce::KeyPress::upKey}});
    for (int i = 0; i < 6; ++i)
        ASSERT_TRUE(knob->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    app.nowMs += synth::AutomationRecorder::kHandLingerMs * 4.0;
    app.run(2);
    EXPECT_NE(app.header(app.lane)->getHandMark().phase(), Phase::None);
    EXPECT_NE(app.header(app.lane)->getHandMark().phase(), Phase::Gliding);

    synth::ui::setHeldKeys(synth::ui::HeldKeys{});
    expectTheHandWinsThenTheLane(app, app.lane, *app.cutoff, app.laneValue, Phase::Waiting, [] {});
}

// A controller never says it let go. Its messages keep the hold up, one that comes during the wait still counts (it
// used to be dropped, so a slow turn stuttered), and once the knob is still for the wait the lane takes over.
TEST(HandOnLaneAppTest, AMidiControllersKnob) {
    CutoffApp app;
    app.learnCutoff();
    app.recorder().setHandLingerMs(600.0); // longer than the engine's own idle time, so there is a wait to turn it in
    app.play();
    for (const int value : {90, 100, 110}) {
        app.sendCc(value);
        app.nowMs += 20.0;
        app.run(1);
    }
    EXPECT_NEAR(app.cutoff->getValue(), 110.0f / 127.0f, 0.002f);
    EXPECT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::Held);

    app.nowMs += synth::midi::kGestureIdleMs + 1.0; // still long enough for the engine to end its gesture ...
    app.remote().drain();
    app.run(1);
    EXPECT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::Waiting);
    app.sendCc(120); // ... and turned again within the wait
    EXPECT_NEAR(app.cutoff->getValue(), 120.0f / 127.0f, 0.002f) << "the message was dropped";
    app.recorder().setHandLingerMs(synth::AutomationRecorder::kHandLingerMs);

    expectTheHandWinsThenTheLane(app, app.lane, *app.cutoff, app.laneValue, Phase::Held, [&] {
        app.nowMs += synth::midi::kGestureIdleMs + 1.0;
        app.remote().drain();
    });
}

// Settings > Preferences > "Automation: take the knob back after": the field reaches the lane at once, while it plays.
TEST(HandOnLaneAppTest, TheWaitInPreferencesAppliesWhileTheSongPlays) {
    CutoffApp app;
    auto& props = app.mc.getAppPropertiesForTest();
    auto* settings = props.getUserSettings();
    const juce::ScopeGuard restore{[&] { settings->removeValue(synth::ui::kHandWaitKey); }};
    app.play();
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    PreferencesSettingsTab tab(props);

    // The phase right after letting go, and after 900 ms more.
    const auto turnAndLetGo = [&] {
        grab(*knob, -200.0f);
        app.run(2);
        app.nowMs += 200.0;
        let(*knob, -200.0f);
        app.run(2);
        const auto atOnce = app.header(app.lane)->getHandMark().phase();
        app.nowMs += 900.0;
        app.run(2);
        const auto later = app.header(app.lane)->getHandMark().phase();
        app.nowMs += 2000.0;
        app.run(kGlideBlocks);
        EXPECT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::None);
        return std::pair(atOnce, later);
    };
    const auto choose = [&](double seconds) {
        tab.setHandWaitSeconds(seconds);
        settings->dispatchPendingMessages(); // the settings listener, now
    };
    choose(1.0);
    EXPECT_EQ(turnAndLetGo(), std::pair(Phase::Waiting, Phase::Waiting));
    choose(0.0);
    EXPECT_EQ(turnAndLetGo().first, Phase::Gliding) << "0 seconds: it glides back at once";
    choose(0.25);
    EXPECT_EQ(turnAndLetGo(), std::pair(Phase::Waiting, Phase::Gliding));
}

// The saved wait counts from launch, not only once a setting changes.
TEST(HandOnLaneAppTest, TheSavedWaitAppliesAtLaunch) {
    MainComponent seed(std::make_unique<MidiRemoteMockProvider>());
    auto* settings = seed.getAppPropertiesForTest().getUserSettings();
    settings->setValue(synth::ui::kHandWaitKey, "1.5");
    settings->saveIfNeeded();
    const juce::ScopeGuard restore{[&] {
        settings->removeValue(synth::ui::kHandWaitKey);
        settings->saveIfNeeded();
    }};
    CutoffApp app;
    app.play();
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    grab(*knob, -200.0f);
    app.run(2);
    app.nowMs += 200.0;
    let(*knob, -200.0f);
    app.nowMs += 1400.0;
    app.run(2);
    EXPECT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::Waiting);
    app.nowMs += 101.0;
    app.run(2);
    EXPECT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::Gliding);
}

// Stopping the song frees every knob and takes the mark away at once, hand or no hand.
TEST(HandOnLaneAppTest, StoppingTakesTheMarkAway) {
    CutoffApp app;
    app.play();
    auto* knob = app.cardKnob();
    ASSERT_NE(knob, nullptr);
    grab(*knob, -200.0f);
    app.run(2);
    ASSERT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::Held);
    app.mc.getAudioEngine().getTransport().stop();
    app.run(2);
    EXPECT_EQ(app.header(app.lane)->getHandMark().phase(), Phase::None);
    EXPECT_FALSE(app.header(app.lane)->getReadout().isShowingHand());
    let(*knob, -200.0f);
}
