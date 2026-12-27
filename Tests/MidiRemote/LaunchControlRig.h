#pragma once

// A bound Launch Control XL 3 over a real engine, router and SurfaceController, shared by its unit suites.

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroSet.h"
#include "MidiRemote/ControllerTemplates.h"
#include "MidiRemote/Surface/SurfaceController.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FilterModule.h"
#include "UI/Mixer/MixerFaderTaper.h"

#include <algorithm>
#include <gtest/gtest.h>
#include <set>
#include <vector>

using namespace synth;
using namespace synth::midi;
using Kind = LaunchControlJob::Kind;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace lcxl_rig {

constexpr const char* kPort = "fake-lcxl3";
constexpr const char* kMcuPort = "fake-mcu";
constexpr const char* kFilterUuid = "filter";

// The transport the invoker owns is a plain pair of numbers; the loop is the engine's real transport.
class Invoker : public RemoteActionInvoker {
public:
    explicit Invoker(AudioEngine& engine)
        : engine_(engine) {}
    void invokeRemoteCommand(juce::CommandID) override {}
    double getContinuousValue(ContinuousTargetKind kind) override {
        return kind == ContinuousTargetKind::bpm ? bpm : playhead;
    }
    void setContinuousValue(ContinuousTargetKind kind, double native) override {
        (kind == ContinuousTargetKind::bpm ? bpm : playhead) = native;
        ++writes;
    }
    bool getContinuousWindow(ContinuousTargetKind kind, double& lo, double& hi) override {
        lo = 0.0;
        hi = kWindowBeats;
        return kind == ContinuousTargetKind::playhead;
    }
    static constexpr double kWindowBeats = 32.0;
    double bpm = 120.0;
    double playhead = 0.0;
    int writes = 0;
    void invokeNodeCommand(NodeID node, NodeCommandKind) override {
        auto* strip = dynamic_cast<ChannelStripModule*>(engine_.getGraph().getNodeForId(node)->getProcessor());
        engine_.setChannelStripSoloed(node, !strip->isSoloed());
    }

private:
    AudioEngine& engine_;
};

class RecordingSink : public RemoteFeedbackSink {
public:
    void sendFeedback(const ControllerProfile::Input& output, const juce::MidiMessage& m) override {
        if (output.identifier == "lcxl3-out")
            sent.push_back(m);
    }
    // The last colour sent to a control, 7 bits a channel; -1 when none was.
    int lastLight(int ccNumber) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
            const auto* d = it->getRawData();
            if (it->isSysEx() && it->getRawDataSize() == 13 && d[6] == 0x01 && d[7] == 0x53 && d[8] == ccNumber)
                return d[9] << 16 | d[10] << 8 | d[11];
        }
        return -1;
    }
    int lastPosition(int ccNumber) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it)
            if (it->isController() && it->getChannel() == 16 && it->getControllerNumber() == ccNumber)
                return it->getControllerValue();
        return -1;
    }
    // The last text sent to one field of a screen target; "<none>" when none was.
    juce::String lastText(int target, int field) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
            const auto* d = it->getRawData();
            const int size = it->getRawDataSize();
            if (it->isSysEx() && size >= 10 && d[6] == 0x06 && d[7] == target && d[8] == field)
                return juce::String(juce::CharPointer_ASCII(reinterpret_cast<const char*>(d + 9)),
                                    static_cast<size_t>(size - 10));
        }
        return "<none>";
    }
    std::vector<juce::MidiMessage> sent;
};

struct Rig {
    double nowMs = 1000.0;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    AppUndoManager undo;
    RemoteEngine remote;
    Invoker invoker{engine};
    RecordingSink sink;
    RemoteSinkRouter router{remote};
    SurfaceController surfaces{remote, router, engine.getGraph(), invoker, /*bindsHardware=*/true};
    ControllerProfile profile;
    std::vector<MixerColumn> columns;
    std::set<int> armed;
    std::vector<int> armPresses;
    NodeID selected;

    explicit Rig(int strips) {
        EXPECT_TRUE(loadControllerTemplate("template-novation-launch-control-xl-3", profile));
        profile.id = "xl";
        profile.input = {kPort, "LCXL3 1 DAW Out"};
        for (int i = 0; i < strips; ++i) {
            auto node = engine.getGraph().addNode(std::make_unique<ChannelStripModule>());
            node->properties.set("uuid", "strip-" + juce::String(i));
            MixerColumn column;
            column.nodeId = node->nodeID;
            column.name = "Ch " + juce::String(i + 1);
            column.colour = juce::Colour(0xff000000u + static_cast<juce::uint32>(0x100000 + i * 0x0a0a0a));
            columns.push_back(column);
        }
        auto filter = engine.getGraph().addNode(std::make_unique<FilterModule>());
        filter->properties.set("uuid", kFilterUuid);

        const auto clock = [this] { return nowMs; };
        remote.setClock(clock);
        remote.setSources({kPort, kMcuPort});
        remote.setFeedbackSink(&sink);
        surfaces.setClock(clock);
        surfaces.setUndoManager(&undo);
        surfaces.setFeedbackSink(&sink);
        surfaces.setColumnsProvider([this] { return columns; });
        surfaces.hooks.selectNode = [this](NodeID node) { selected = node; };
        surfaces.hooks.isNodeSelected = [this](NodeID node) { return node == selected; };
        surfaces.hooks.toggleTrackArm = [this](TrackId track) {
            const int id = static_cast<int>(track.value);
            armPresses.push_back(id);
            if (armed.erase(id) == 0)
                armed.insert(id);
        };
        surfaces.hooks.isTrackArmed = [this](TrackId track) { return armed.count(static_cast<int>(track.value)) > 0; };
        engine.setRemoteMessageSink(&router);
    }
    ~Rig() {
        engine.setRemoteMessageSink(nullptr);
        surfaces.detachAll();
        remote.endAllGestures();
    }

    // Binding is separate from construction so a test can add sends and tracks first.
    void bind(std::vector<ControllerProfile> others = {}) {
        others.push_back(profile);
        remote.setProfiles(others);
        remote.reconcile(engine.getGraph());
        surfaces.setProfiles(others);
        surfaces.refreshLayout();
        remote.setHandshakeFeedbackOutputs({{"xl", output()}});
        surfaces.setHandshakeOutputs({{"xl", output()}});
        remote.drain();
    }
    static ControllerProfile::Input output() { return {"lcxl3-out", "LCXL3 1 DAW In"}; }

    bool send(int channel, int number, int value) {
        const auto m = juce::MidiMessage::controllerEvent(channel, number, value);
        const bool consumed = router.handleMessage(kPort, m);
        remote.drain();
        return consumed;
    }
    void press(int number) {
        send(1, number, 127);
        send(1, number, 0);
    }
    void knob(int index, int value) { send(16, 13 + index, value); }
    void fader(int index, int value) { send(16, 5 + index, value); }
    void rest() {
        nowMs += 1000.0;
        remote.drain();
    }
    void assign(int controlIndex, const juce::String& paramId, int page = 1) {
        const auto spec = lcxl::specOf(controlIndex);
        const auto it = std::find_if(profile.controls.begin(), profile.controls.end(),
                                     [&](const Control& c) { return c.message == spec; });
        Assignment a;
        a.id = "own";
        a.control = {profile.id, it->id};
        a.spec = spec;
        a.target.kind = Target::Kind::parameter;
        a.target.parameter.nodeUuid = kFilterUuid;
        a.target.parameter.paramId = paramId;
        a.takeover = Takeover::jump;
        a.page = page;
        remote.setAssignments({a});
        remote.reconcile(engine.getGraph());
        remote.drain();
    }
    void clearAssignments() {
        remote.setAssignments({});
        remote.reconcile(engine.getGraph());
        remote.drain();
    }

    ChannelStripModule& strip(int i) {
        return *dynamic_cast<ChannelStripModule*>(
            engine.getGraph().getNodeForId(columns[(size_t)i].nodeId)->getProcessor());
    }
    float param(int i, const juce::String& id) { return findParameterByID(&strip(i), id)->getValue(); }
    float filterParam(const juce::String& id) {
        for (auto* node : engine.getGraph().getNodes())
            if (auto* f = dynamic_cast<FilterModule*>(node->getProcessor()))
                return findParameterByID(f, id)->getValue();
        return -1.0f;
    }
    float faderAt(int i) {
        auto* gain = findParameterByID(&strip(i), "gain");
        return synth::ui::faderDbToFraction(gain->convertFrom0to1(gain->getValue()));
    }
    const LaunchControlJobs& jobs() { return *surfaces.jobsFor("xl"); }
    const LaunchControlJob& job(int index) { return jobs().controls[(size_t)index]; }
    int bank() { return surfaces.launchControlForTest("xl")->bankOffset(); }

    void addSends(int count) {
        for (int s = 0; s < count; ++s) {
            MixerSendEntry entry;
            entry.slot = s;
            entry.targetNodeId = columns.back().nodeId;
            entry.targetName = "Bus " + juce::String(s + 1);
            columns.front().sends.push_back(entry);
        }
    }
};

inline TrackId trackId(int n) {
    TrackId id;
    id.value = static_cast<decltype(id.value)>(n);
    return id;
}

} // namespace lcxl_rig
