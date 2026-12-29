#pragma once

// AutomationRecordAppRig.h -- the whole app with a lane to record into, shared by AutomationRecordAppTests.cpp and the
// mixer's record tests (MixerRowBypassTests.cpp). Nothing here calls the recorder: a test that armed or polled it
// itself would pass with the app never doing so. Header-only.

#include "../../Layout/BottomDockActiveTabResetGuard.h"
#include "../../MidiRemote/MidiRemoteMockProvider.h"
#include "../TimelinePanel/TimelinePanelTestEvents.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "TestPaths.h"
#include "Timeline/AutomationRecorder.h"
#include "Transport/OfflineTransportDriver.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace automation_record_test {

using Mode = synth::LaneRecordMode;
using NodeID = juce::AudioProcessorGraph::NodeID;
using Points = std::vector<std::pair<double, double>>;

const juce::ModifierKeys kLeft(juce::ModifierKeys::leftButtonModifier);

inline void grab(juce::Component& c, float dy) {
    const auto from = c.getLocalBounds().getCentre().toFloat();
    c.mouseDown(makeClickEvent(c, from, kLeft));
    c.mouseDrag(makeDragEvent(c, from + juce::Point<float>(0.0f, dy * 0.5f), from, kLeft));
    c.mouseDrag(makeDragEvent(c, from + juce::Point<float>(0.0f, dy), from, kLeft));
}
inline void let(juce::Component& c, float dy) {
    const auto from = c.getLocalBounds().getCentre().toFloat();
    c.mouseUp(makeDragEvent(c, from + juce::Point<float>(0.0f, dy), from, kLeft));
}

struct RecordApp {
    BottomDockActiveTabResetGuardMDT dockGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    NodeID filter;
    synth::LaneId lane;

    static juce::File fixture() {
        return juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("faced-macro-controls.agsproj");
    }

    explicit RecordApp(const juce::File& project = fixture()) {
        mc.setSize(1600, 1000);
        mc.getAudioEngine().suspendDeviceCallback();
        EXPECT_TRUE(mc.openProjectForTest(project));
        for (auto* node : graph().getNodes())
            if (node->getProcessor()->getName() == "Filter")
                filter = node->nodeID;
        driver = std::make_unique<synth::OfflineTransportDriver>(mc.getAudioEngine(), 48000.0, 512, 2);
    }

    juce::AudioProcessorGraph& graph() { return mc.getAudioEngine().getGraph(); }
    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    juce::RangedAudioParameter& param(NodeID node, const juce::String& id) {
        return *findParameterByID(graph().getNodeForId(node)->getProcessor(), id);
    }
    synth::TransportService& transport() { return mc.getAudioEngine().getTransport(); }

    // A lane on the parameter holding `value` from the start to far past anything played here.
    synth::LaneId automate(NodeID node, const juce::String& id, double value) {
        mc.automateParameter(node, id);
        for (const auto& track : doc().getTracks())
            for (const auto& l : track.lanes)
                if (l.paramId == id && l.nodeUuid == graph().getNodeForId(node)->properties["uuid"].toString()) {
                    const auto laneId = l.id;
                    doc().addBreakpoint(laneId, 0.0, value);
                    doc().addBreakpoint(laneId, 64.0, value);
                    return laneId;
                }
        return {};
    }

    // The pick the user makes in the lane header's Read / Write menu.
    void choose(synth::LaneId id, Mode mode) {
        auto* header = mc.getTimelinePanel().laneHeaderForTest(id);
        ASSERT_NE(header, nullptr);
        header->applyMenuChoice(synth::ui::AutomationLaneHeaderComponent::kRecordModeMenuIdBase + (int)mode);
    }
    int mode(synth::LaneId id) { return doc().getLane(id)->recordMode; }

    // Time passing in the app: audio blocks, with the app's own timer between them.
    void run(int blocks) {
        for (int i = 0; i < blocks; i += 4) {
            mc.timerCallback();
            driver->renderBlocks(4);
        }
        mc.timerCallback();
    }
    void play() {
        mc.timerCallback(); // the timer has been running since launch
        EXPECT_TRUE(transport().play());
        run(8);
    }
    double stop() {
        EXPECT_TRUE(transport().stop());
        driver->renderBlocks(1);
        const double at = transport().getPositionSnapshot().ppq;
        mc.timerCallback();
        return at;
    }

    Points points(synth::LaneId id) {
        Points out;
        for (const auto& p : doc().getLane(id)->points)
            out.emplace_back(p.beat, p.value);
        return out;
    }
    double valueAt(synth::LaneId id, double beat) {
        const auto pts = points(id);
        for (size_t i = 1; i < pts.size(); ++i)
            if (beat <= pts[i].first)
                return pts[i - 1].second + (pts[i].second - pts[i - 1].second) * (beat - pts[i - 1].first) /
                                               (pts[i].first - pts[i - 1].first);
        return pts.empty() ? 0.0 : pts.back().second;
    }

    juce::Component* cardKnob() {
        for (auto* card : mc.getGraphEditor().getModuleComponents())
            if (card->getNodeId() == filter)
                return card->findChildWithID("Cutoff");
        return nullptr;
    }
};

struct CutoffRecordApp : RecordApp {
    CutoffRecordApp() { lane = automate(filter, "cutoff", 1200.0); }
    float plain() { return param(filter, "cutoff").convertFrom0to1(param(filter, "cutoff").getValue()); }

    // Play, turn the card's knob up, hold it, let go, play on. Returns the value the hand left.
    float take() {
        play();
        auto* knob = cardKnob();
        EXPECT_NE(knob, nullptr);
        grab(*knob, -200.0f);
        const float hand = plain();
        EXPECT_GT(hand, 2000.0f) << "the knob did not turn";
        run(16);
        EXPECT_NEAR(plain(), hand, 1.0f) << "playback fought the held knob";
        let(*knob, -200.0f);
        run(48);
        return hand;
    }
};

// Latch is picked, the song plays, `move` is what the user does, and the stop leaves `expected` on the lane.
inline void latchRecords(RecordApp& app, const std::function<void()>& move, const std::function<double()>& expected) {
    app.choose(app.lane, Mode::Latch);
    const auto before = app.points(app.lane);
    app.play();
    move();
    const double value = expected();
    app.run(16);
    const double stoppedAt = app.stop();
    ASSERT_NE(app.points(app.lane), before) << "nothing was recorded";
    EXPECT_NEAR(app.valueAt(app.lane, stoppedAt - 0.01), value, 0.05);
}

inline double plainValue(juce::RangedAudioParameter& p) { return p.convertFrom0to1(p.getValue()); }

} // namespace automation_record_test
