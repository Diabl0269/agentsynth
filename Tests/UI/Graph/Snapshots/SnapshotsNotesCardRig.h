#pragma once

// SnapshotsNotesCardRig.h -- a module with voices on a real canvas, played from a keyboard through Poly MIDI, with two
// snapshots and its panel; and helpers that send mouse events to whatever the panel shows under a point.
#include "../../../Modules/Snapshots/SnapshotTestRig.h"
#include "../../../TestWait.h"
#include "AppUndoManager.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Modules/FilterModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Graph/Snapshots/SnapshotsPanel.h"
#include "UI/ModuleViews/MorphMap/MorphMapNotes.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <set>
#include <stdexcept>

namespace snapshot_test {

using Mode = synth::MorphPerNote::Mode;

/** Midi Input -> Poly MIDI; the module under test with Poly on, its voice chain round it (an Oscillator before a Filter
    or a VCA, a VCA after a Noise), nothing in its own Pitch input. */
struct NotesRig {
    using NodeID = juce::AudioProcessorGraph::NodeID;

    AudioEngine engine{AudioEngine::HostMode::Hosted};
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    NodeID midiIn, keys, subject;

    explicit NotesRig(const juce::String& type, bool withKeys = true) {
        engine.getGraph().setPlayConfigDetails(2, 2, kSampleRate, kBlock);
        undo.setGraphEditor(&editor);
        editor.setSize(2600, 1400);
        editor.setVisible(true);
        if (withKeys) {
            midiIn = add("Midi Input");
            keys = add("Poly MIDI");
            constexpr int midi = juce::AudioProcessorGraph::midiChannelIndex;
            engine.getGraph().addConnection({{midiIn, midi}, {keys, midi}});
        }
        NodeID osc, vca;
        if (type == "Filter" || type == "VCA")
            osc = add("Oscillator");
        subject = add(type);
        if (type == "Noise")
            vca = add("VCA");
        const auto out = add("Audio Output");
        editor.updateComponents();
        const auto cable = [this](NodeID from, int jack, NodeID to, int toJack) {
            editor.connectPorts(from, jack, to, toJack, false, false);
        };
        if (osc.uid != 0) {
            if (withKeys)
                cable(keys, 0, osc, jackOf(osc, PortRole::Pitch));
            cable(osc, 0, subject, 0);
        }
        if (vca.uid != 0)
            cable(subject, 0, vca, 0);
        if (withKeys)
            for (const auto id : {vca, type == "VCA" || type == "ADSR" ? subject : NodeID()})
                if (id.uid != 0)
                    gate(id);
        cable(vca.uid != 0 ? vca : subject, 0, out, 0);
        store();
        engine.prepareForHost(kSampleRate, kBlock, 2, 2);
        tick();
    }
    ~NotesRig() { engine.releaseFromHost(); }

    NodeID add(const juce::String& type) {
        auto processor = synth::AIStateMapper::createModule(type);
        synth::setProcessorPoly(processor.get(), true);
        auto node = engine.getGraph().addNode(std::move(processor));
        const auto uuid = juce::Uuid().toDashedString();
        node->properties.set("uuid", uuid);
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            module->setNodeUuid(uuid);
        node->properties.set("x", x_ += 420);
        node->properties.set("y", 60);
        return node->nodeID;
    }

    ModuleBase& moduleOf(NodeID id) {
        return dynamic_cast<ModuleBase&>(*engine.getGraph().getNodeForId(id)->getProcessor());
    }
    ModuleBase& module() { return moduleOf(subject); }
    synth::ModuleSnapshots& snapshots() { return *module().getSnapshots(); }
    synth::MorphPerNote perNote() { return snapshots().perNote(); }
    juce::RangedAudioParameter& param(const juce::String& id) { return *findParameterByID(&module(), id); }
    int jackOf(NodeID id, PortRole role) {
        auto& module = moduleOf(id);
        for (int ch = 0; ch < module.getTotalNumInputChannels(); ++ch)
            if (const auto port = module.mapInputChannel(ch); port.role == role && port.isPolyGroupHead)
                return port.visibleJackIndex;
        return -1;
    }
    /** Poly MIDI's Gate voices into the ADSR's Gate or the VCA's CV. */
    void gate(NodeID to) {
        for (int v = 0; v < 8; ++v)
            engine.getGraph().addConnection(
                {{keys, 8 + v}, {to, synth::snapshotVoicePortsFor(moduleOf(to).getModuleType())->gate + v}});
    }
    /** The voices of the module's Pitch input that have a cable. */
    int pitchCables() {
        std::set<int> voices;
        for (const auto& c : engine.getGraph().getConnections())
            if (c.destination.nodeID == subject && c.destination.channelIndex < 1000 &&
                module().mapInputChannel(c.destination.channelIndex).role == PortRole::Pitch)
                voices.insert(c.destination.channelIndex);
        return (int)voices.size();
    }

    /** Two snapshots, left and right, and the ring between them. */
    void store() {
        auto a = snapshots().capture("Left"), b = snapshots().capture("Right");
        a.position = {0.15f, 0.4f, 0.5f};
        b.position = {0.85f, 0.4f, 0.5f};
        snapshots().setList({a, b});
        param("snapX").setValueNotifyingHost(0.5f);
        param("snapY").setValueNotifyingHost(0.9f);
    }
    void setMode(Mode mode) {
        auto p = perNote();
        p.mode = mode;
        p.smoothness = 0.0f;
        snapshots().setPerNote(p);
    }

    ModuleComponent& card() {
        for (auto* c : editor.getModuleComponents())
            if (c->getNodeId() == subject)
                return *c;
        throw std::runtime_error("NotesRig: no card");
    }
    synth::ui::SnapshotsCard& feature() { return *card().getSnapshotsCard(); }
    synth::ui::SnapshotsPanel& panel() { return *feature().panel(); }
    synth::ui::PerNoteBar& bar() { return panel().notes(); }
    const std::vector<synth::ui::MorphMapNotes::Drawn>& dots() { return panel().map().getNotes().drawn(); }
    void open() {
        feature().open(false, false);
        tick();
    }
    int bodyHeight() { return panel().getHeight() - 2 * synth::ui::SnapshotsPanel::kMargin; }

    void tick() {
        editor.timerCallback();
        for (auto* c : editor.getModuleComponents())
            if (auto* s = c->getSnapshotsCard()) {
                s->poll();
                if (s->isOpen())
                    s->panel()->mapController().getFollowPump().frameForTest();
            }
    }
    /** Renders `blocks`, the first with `midi`, and ticks. */
    void play(juce::MidiBuffer midi = {}, int blocks = 4) {
        for (int i = 0; i < blocks; ++i) {
            juce::AudioBuffer<float> buffer(2, kBlock);
            buffer.clear();
            engine.processHostBlock(buffer, midi);
            midi.clear();
        }
        tick();
    }
    static juce::MidiBuffer on(std::initializer_list<int> notes) {
        juce::MidiBuffer midi;
        for (const int note : notes)
            midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
        return midi;
    }
    static juce::MidiBuffer off(std::initializer_list<int> notes) {
        juce::MidiBuffer midi;
        for (const int note : notes)
            midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        return midi;
    }

    /** Presses at `from` on `target`, moves by `by` and lets go; throws when something else lies over the point. */
    void drag(juce::Component& target, juce::Point<float> from, juce::Point<float> by = {}) {
        const auto onPanel = panel().getLocalPoint(&target, from).roundToInt();
        auto* hit = panel().getComponentAt(onPanel);
        if (hit != &target)
            throw std::runtime_error(("NotesRig: the point is on " +
                                      (hit != nullptr ? hit->getName() + "/" + hit->getComponentID() : "nothing"))
                                         .toStdString());
        const auto now = juce::Time::getCurrentTime();
        const auto event = [&](juce::Point<float> at, bool dragged) {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                                    juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                    0.0f, &target, &target, now, from, now, 1, dragged);
        };
        target.mouseDown(event(from, false));
        const bool moves = !by.isOrigin();
        for (int step = 1; moves && step <= 8; ++step)
            target.mouseDrag(event(from + by * ((float)step / 8.0f), true));
        target.mouseUp(event(from + by, moves));
        tick();
    }
    void clickMode(Mode mode) {
        auto& sw = bar().getModeSwitch();
        drag(sw, sw.getSegment((int)mode)->getBounds().toFloat().getCentre());
    }
    void clickKey(int note) {
        auto& strip = bar().getKeyStrip();
        const auto key = strip.getKeyBounds(note).toFloat();
        drag(strip, {key.getCentreX(), key.getBottom() - 6.0f});
    }

private:
    int x_ = -380;
};

} // namespace snapshot_test
