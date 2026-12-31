#pragma once

// A real MainComponent with sequencer cards, kits and tracks cabled the way a song has them, for the tests of a
// sequencer's pattern put in the song and a clip copied to a sequencer.

#include "../../UI/Graph/CardBody/CardCanvas.h" // mouseAt, cardbody_test::NodeID
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentSequencerClips.h"
#include "MainComponentTestFixture.h"
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "Modules/PolySequencerModule.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Graph/DrumSequencerLink.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/DrumSequencer/DrumSequencerCardView.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

class SequencerClipsTest : public MainComponentTest {
protected:
    using NodeID = juce::AudioProcessorGraph::NodeID;
    using Panel = synth::ui::TimelinePanelComponent;
    static constexpr int kKick = 36, kSnare = 38;
    static constexpr int kMidi = juce::AudioProcessorGraph::midiChannelIndex;

    void SetUp() override {
        MainComponentTest::SetUp();
        mc = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
    }
    void TearDown() override {
        mc.reset();
        MainComponentTest::TearDown();
    }

    juce::AudioProcessorGraph& graph() { return mc->getAudioEngine().getGraph(); }
    synth::TimelineDoc& doc() { return mc->getTimelineDoc(); }
    synth::ui::TimelineClipLaneArea& lanes() { return mc->getTimelinePanel().getClipLaneArea(); }
    /** The toast that is up, or nothing. */
    juce::String toast() {
        for (auto* child : mc->getChildren())
            if (auto* found = dynamic_cast<synth::ui::ToastComponent*>(child);
                found != nullptr && found->isToastShown())
                return found->getMessageForTest();
        return {};
    }

    NodeID add(const char* type) {
        const auto node = graph().addNode(synth::AIStateMapper::createModule(type));
        node->properties.set("x", 100);
        node->properties.set("y", 100);
        node->properties.set("uuid", juce::Uuid().toDashedString());
        mc->getGraphEditor().updateComponents();
        return node->nodeID;
    }
    template <typename Module>
    Module& module(NodeID id) {
        return *dynamic_cast<Module*>(graph().getNodeForId(id)->getProcessor());
    }
    template <typename Module>
    std::vector<NodeID> all() {
        std::vector<NodeID> found;
        for (auto* node : graph().getNodes())
            if (dynamic_cast<Module*>(node->getProcessor()) != nullptr)
                found.push_back(node->nodeID);
        return found;
    }
    ModuleComponent* card(NodeID id) {
        for (auto* comp : mc->getGraphEditor().getModuleComponents())
            if (comp != nullptr && comp->getNodeId() == id)
                return comp;
        return nullptr;
    }
    void cable(NodeID from, NodeID to) { ASSERT_TRUE(graph().addConnection({{from, kMidi}, {to, kMidi}})); }
    NodeID trackInOf(synth::TrackId track) {
        for (auto* node : graph().getNodes())
            if (node->properties["uuid"].toString() == doc().getTrack(track)->bindingUuid)
                return node->nodeID;
        return {};
    }
    std::vector<NodeID> playedFrom(NodeID source) {
        std::vector<NodeID> found;
        for (const auto& connection : graph().getConnections())
            if (connection.source.nodeID == source && connection.source.isMIDI())
                found.push_back(connection.destination.nodeID);
        return found;
    }
    synth::TrackId addTrack(int menuId) {
        mc->getTimelinePanel().applyAddTrackMenuChoice(menuId);
        return doc().getTracks().back().id;
    }
    /** A track whose notes go to `instrument`, and nowhere else. */
    synth::TrackId trackPlaying(NodeID instrument) {
        const auto track = addTrack(Panel::kAddMidiTrackMenuId);
        const auto trackIn = trackInOf(track);
        for (const auto& connection : graph().getConnections())
            if (connection.source.nodeID == trackIn && connection.source.isMIDI())
                graph().removeConnection(connection);
        cable(trackIn, instrument);
        return track;
    }

    void set(NodeID id, const char* paramId, float value) {
        auto* param = findParameterByID(graph().getNodeForId(id)->getProcessor(), paramId);
        ASSERT_NE(param, nullptr) << paramId;
        param->setValueNotifyingHost(param->convertTo0to1(value));
    }
    float get(NodeID id, const char* paramId) {
        const auto* param = findParameterByID(graph().getNodeForId(id)->getProcessor(), paramId);
        return param != nullptr ? param->convertFrom0to1(param->getValue()) : -1.0f;
    }

    static synth::MidiNote note(double startBeat, int pitch, double length = 0.25, int velocity = 100) {
        synth::MidiNote made;
        made.startBeat = startBeat;
        made.lengthBeats = length;
        made.pitch = pitch;
        made.velocity = velocity;
        return made;
    }
    /** A one-bar pattern: a kick on each of `steps` sixteenths. */
    static synth::Clip kicks(std::initializer_list<int> steps) {
        synth::Clip clip;
        clip.lengthBeats = 4.0;
        for (const int step : steps)
            clip.notes.push_back(note(step * 0.25, kKick));
        return clip;
    }
    NodeID addDrumSequencer(std::initializer_list<int> steps) {
        const auto id = add("Drum Sequencer");
        EXPECT_TRUE(module<synth::DrumSequencerModule>(id).setPatternClip(0, kicks(steps)));
        return id;
    }
    synth::ClipId addClip(synth::TrackId track, std::initializer_list<synth::MidiNote> notes, double start = 0.0,
                          double length = 4.0) {
        const auto clip = doc().addClip(track, start, length, "Part");
        for (const auto& each : notes)
            EXPECT_TRUE(doc().addNote(clip, each).isValid());
        return clip;
    }
    void put(NodeID sequencer) { MainComponentSequencerClips::putInSong(*mc, sequencer, std::nullopt, nullptr); }

    /** Undoes what is on the stack and says how many steps that was. */
    int undoEverything() {
        int steps = 0;
        for (; mc->getUndoManager().canUndo(); ++steps)
            mc->getUndoManager().undo();
        return steps;
    }

    std::unique_ptr<MainComponent> mc;
};
