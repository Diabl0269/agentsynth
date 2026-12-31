#pragma once

// MacroSnapshotsCardRig.h -- the app's macro folded to its card, with the card's Snapshots button and panel.
#include "AI/AIStateMapper/AIStateMapper.h"
#include "MacroFace.h"
#include "MacroSnapshotAppRig.h"
#include "SnapshotsCardInput.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/MacroSnapshotsHost.h"
#include "UI/Graph/Snapshots/SnapshotKnobDisplay.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Graph/Snapshots/SnapshotsCardTestHooks.h"
#include "UI/Graph/Snapshots/SnapshotsPanel.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <algorithm>
#include <stdexcept>

namespace macro_snapshot_test {

struct FoldedMacro : MacroApp {
    FoldedMacro() { fold(true); }
    ~FoldedMacro() { synth::ui::test_hooks::snapTargetPickerHookForTest() = nullptr; }

    void fold(bool folded) {
        editor().getMacroController().setMacroCollapsed(macro, folded);
        hearTheGraph();
        tick();
    }
    AppUndoManager& undo() { return mc.getUndoManager(); }
    synth::ui::SnapshotsCard& feature(const juce::String& id) {
        auto* found = synth::ui::MacroSnapshotsHost::snapshotsOfMacro(editor(), id);
        if (found == nullptr)
            throw std::runtime_error("FoldedMacro::feature(): the macro has no card");
        return *found;
    }
    synth::ui::SnapshotsCard& feature() { return feature(macro); }
    juce::Component& card(const juce::String& id) { return feature(id).host().card(); }
    juce::Component& card() { return card(macro); }
    synth::ui::SnapshotsPanel& panel() {
        if (feature().panel() == nullptr)
            throw std::runtime_error("FoldedMacro::panel(): nothing opened the panel");
        return *feature().panel();
    }
    synth::ui::SnapshotPanels& panels() { return *synth::ui::SnapshotPanels::of(editor()); }
    juce::Component& canvas() { return *card().getParentComponent(); }
    ModuleComponent* moduleCard(NodeID id) {
        for (auto* c : editor().getModuleComponents())
            if (c->getNodeId() == id)
                return c;
        return nullptr;
    }

    /** The canvas' tick and the macro cards' own, then the display frame that moves an open map's ring. */
    void tick() {
        hearTheGraph();
        editor().timerCallback();
        for (const auto& m : macros().getAll())
            if (auto* s = synth::ui::MacroSnapshotsHost::snapshotsOfMacro(editor(), m.id)) {
                s->poll();
                if (s->isOpen())
                    s->panel()->mapController().getFollowPump().frameForTest();
            }
    }
    void play(int blocks = 60) {
        driver->renderBlocks(blocks);
        tick();
    }
    void click(juce::Button& button) {
        snapshot_test::clickAndWait(button);
        tick();
    }
    void openPanel() {
        if (!feature().isOpen())
            click(feature().button());
        if (!feature().isOpen())
            throw std::runtime_error("FoldedMacro::openPanel(): the click did not open the panel");
    }
    /** Two snapshots through the panel, "Closed" at the left and "Open" at the right. */
    void addTwo() {
        openPanel();
        set("Filter", "cutoff", 0.2f);
        set("Distortion", "mix", 0.0f);
        panel().map().onAddAt(0.0f, 0.5f);
        tick();
        set("Filter", "cutoff", 0.9f);
        set("Distortion", "mix", 1.0f);
        panel().map().onAddAt(1.0f, 0.5f);
        tick();
    }
    void set(const juce::String& type, const char* id, float value) {
        knob(macro, type, id).setValueNotifyingHost(value);
        tick();
    }

    juce::AudioProcessorGraph::Node* node() { return synth::macroSnapshotsNode(graph(), macros(), macro); }
    synth::ModuleSnapshots* map() { return node() != nullptr ? synth::snapshotsOf(node()->getProcessor()) : nullptr; }
    int saved() { return map() != nullptr ? (int)map()->list().size() : 0; }
    /** What snapshot `index` holds of the macro's Filter cutoff. */
    float savedCutoff(int index) {
        const auto uuid = member(macro, "Filter")->properties["uuid"].toString();
        const auto* value = map()->list()[(size_t)index].members.at(uuid).values.find("cutoff");
        return value != nullptr ? *value : -1.0f;
    }
    juce::String json() {
        return juce::JSON::toString(synth::AIStateMapper::graphToJSON(graph())) +
               juce::JSON::toString(macros().toVar());
    }

    /** The patch's LFO, made by the first call. */
    NodeID lfo() {
        if (lfo_ == NodeID()) {
            lfo_ = add("LFO");
            tick();
        }
        return lfo_;
    }
    void dropCable(NodeID from, juce::Component& target, juce::Point<float> local) {
        const auto screen = target.localPointToGlobal(local.roundToInt());
        editor().beginConnectionDrag(moduleCard(from), 0, /*isInput*/ false, /*isMidi*/ false, {0, 0});
        editor().dragConnection(screen);
        editor().endConnectionDrag(screen);
        tick();
    }
    std::optional<graph_editor_types::VisibleCable> snapCable() {
        for (const auto& cable : editor().buildVisibleCables())
            if (node() != nullptr && cable.destNodeId == node()->nodeID.uid)
                return cable;
        return {};
    }
    /** Filter cutoff and Distortion mix on the macro's own face. */
    void giveFace() {
        synth::MacroFace face;
        face.widthStep = 1.5;
        synth::CardSection section;
        section.id = "tone";
        section.title = "Tone";
        section.columns = 2;
        for (const auto& [type, param] : {std::pair{"Filter", "cutoff"}, std::pair{"Distortion", "mix"}}) {
            synth::CardParamItem item;
            item.paramId = param;
            item.node = member(macro, type)->properties["uuid"].toString();
            section.items.push_back(item);
        }
        face.layout.sections.push_back(section);
        editor().getMacroController().setMacroFace(macro, face);
        tick();
    }
    juce::Slider& faceKnob(const juce::RangedAudioParameter& param) {
        for (const auto& control : feature().host().controls())
            if (control.param == &param)
                if (auto* slider = dynamic_cast<juce::Slider*>(control.component))
                    return *slider;
        throw std::runtime_error("FoldedMacro::faceKnob(): not on the face");
    }

private:
    NodeID lfo_;
};

} // namespace macro_snapshot_test
