#pragma once

// SnapshotsCardRig.h -- a playing Noise -> Delay -> Audio Output patch on a real canvas, the Delay's card open to its
// Snapshots button and panel.
#include "../../../Modules/Snapshots/SnapshotTestRig.h"
#include "../CardBody/CardCanvas.h"
#include "AppUndoManager.h"
#include "SnapshotsCardInput.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotKnobDisplay.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Graph/Snapshots/SnapshotsCardTestHooks.h"
#include "UI/Graph/Snapshots/SnapshotsPanel.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include <stdexcept>

namespace snapshot_test {

using NodeID = juce::AudioProcessorGraph::NodeID;

/** The rig's patch with an LFO that is not connected, and without snapshots when `bare`. */
inline juce::var cardPatch(bool bare, bool withLfo) {
    auto patch = juce::JSON::parse(patchJson(true));
    if (!withLfo)
        patch.getDynamicObject()->removeProperty("modulations");
    if (bare)
        for (auto& node : *patch.getProperty("nodes", {}).getArray())
            node.getDynamicObject()->removeProperty("snapshots");
    return patch;
}

inline constexpr const char* kOutUuid = "b0510000-0000-0000-0000-000000000003";

// One module of `type` with two snapshots that differ in the choice `paramId`, into the output.
inline juce::var choicePatch(const char* type, const char* paramId) {
    const auto item = [&](const char* name, const char* x, const char* value) {
        return juce::String(R"({"name": ")") + name + R"(", "position": [)" + x + R"(, 0.5, 0.5], "values": {")" +
               paramId + "\": " + value + "}}";
    };
    return juce::JSON::parse(juce::String(R"({"nodes": [{"id": 2, "type": ")") + type + R"(", "uuid": ")" + kDelayUuid +
                             R"(", "params": {"snapX": 0.0, "snapY": 0.5}, "snapshots": {"version": 1, "keptOut": [],
        "items": [)" + item("A", "0.0", "0.0") +
                             ", " + item("B", "1.0", "1.0") + R"(]}}, {"id": 3, "type": "Audio Output", "uuid": ")" +
                             kOutUuid + R"("}], "connections": [{"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}]})");
}

struct CardRig : Rig {
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;

    explicit CardRig(bool bare = false, bool withLfo = false)
        : CardRig(cardPatch(bare, withLfo)) {}
    explicit CardRig(const juce::var& patch)
        : Rig(patch) {
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        editor->setSize(2400, 1800);
        editor->setVisible(true); // a cable lands only on what shows
        const char* const uuids[] = {"b0510000-0000-0000-0000-000000000001", kDelayUuid,
                                     "b0510000-0000-0000-0000-000000000003", kLfoUuid};
        const juce::Point<int> places[] = {{40, 40}, {700, 40}, {1700, 40}, {40, 700}};
        for (int i = 0; i < 4; ++i)
            if (auto* n = node(uuids[i])) {
                n->properties.set("x", places[i].x);
                n->properties.set("y", places[i].y);
            }
        editor->updateComponents();
        tick();
    }
    ~CardRig() {
        synth::ui::test_hooks::snapTargetPickerHookForTest() = nullptr;
        editor.reset();
    }

    ModuleComponent* cardOf(const char* uuid) {
        auto* n = node(uuid);
        for (auto* card : editor->getModuleComponents())
            if (n != nullptr && card->getNodeId() == n->nodeID)
                return card;
        return nullptr;
    }
    ModuleComponent& card() { return *cardOf(kDelayUuid); }
    synth::ui::SnapshotsCard& feature() { return *card().getSnapshotsCard(); }
    /** Throws while no panel was ever opened: the test fails with these words and its shard goes on. */
    synth::ui::SnapshotsPanel& panel() {
        if (feature().panel() == nullptr)
            throw std::runtime_error("CardRig::panel(): the snapshots panel is not there, nothing opened it");
        return *feature().panel();
    }
    synth::ui::SnapshotPanels& panels() { return *synth::ui::SnapshotPanels::of(*editor); }
    juce::Component& canvas() { return *card().getParentComponent(); }

    /** The canvas' tick and the cards' own, as a running app interleaves them, then the display frame that moves an
     *  open map's ring (no VBlank reaches an off-screen canvas). */
    void tick() {
        editor->timerCallback();
        for (auto* c : editor->getModuleComponents())
            if (auto* s = c->getSnapshotsCard()) {
                s->poll();
                if (s->isOpen())
                    s->panel()->mapController().getFollowPump().frameForTest();
            }
    }
    /** Plays and ticks for `ms` of real time. */
    void playFor(int ms) {
        const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
        while (juce::Time::getMillisecondCounterHiRes() < end) {
            driver->renderBlocks(1);
            tick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        }
    }
    void click(juce::Button& button) {
        clickAndWait(button);
        tick();
    }
    /** Clicks the Snapshots button, which opens the panel or closes the open one; throws when it did neither. */
    void openPanel() {
        const bool wasOpen = feature().isOpen();
        click(feature().button());
        if (feature().isOpen() == wasOpen)
            throw std::runtime_error(wasOpen ? "CardRig::openPanel(): the click did not close the snapshots panel"
                                             : "CardRig::openPanel(): the click did not open the snapshots panel");
    }

    juce::Slider& knob(const juce::String& paramId) {
        juce::Slider* found = nullptr;
        for (auto* child : card().getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*>(child);
                slider != nullptr && card().findMidiLearnableParamForTest(slider) == &param(paramId))
                found = slider;
        return *found;
    }
    double shown(const juce::String& paramId) { return param(paramId).convertTo0to1((float)knob(paramId).getValue()); }
    /** One knob gesture through the slider's own handlers. */
    void turnKnob(juce::Slider& slider, int dy, const std::function<void()>& whileHeld = {}) {
        drag(slider, slider.getLocalBounds().toFloat().getCentre().translated(0.0f, -8.0f), {0.0f, (float)dy},
             whileHeld);
    }

    /** Presses `target` at `from`, moves by `by` in eight steps, calls `whileHeld` and lets go. */
    void drag(juce::Component& target, juce::Point<float> from, juce::Point<float> by,
              const std::function<void()>& whileHeld = {},
              juce::ModifierKeys mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)) {
        pressAndDrag(target, from, by, whileHeld, mods);
    }

    /** The canvas point `local` on `component`. */
    juce::Point<int> onCanvas(juce::Component& component, juce::Point<float> local) {
        return canvas().getLocalPoint(&component, local).roundToInt();
    }
    void dropCable(const char* fromUuid, juce::Point<int> canvasPoint) {
        const auto screen = canvas().localPointToGlobal(canvasPoint);
        editor->beginConnectionDrag(cardOf(fromUuid), 0, /*isInput*/ false, /*isMidi*/ false, {0, 0});
        editor->dragConnection(screen);
        editor->endConnectionDrag(screen);
    }
    juce::Point<int> buttonPoint() {
        auto& button = feature().button();
        return onCanvas(button, button.getLocalBounds().toFloat().getCentre());
    }
    std::optional<graph_editor_types::VisibleCable> snapCable() {
        for (const auto& cable : editor->buildVisibleCables())
            if (cable.destNodeId == node(kDelayUuid)->nodeID.uid && feature().isSnapChannel(cable.destChannel))
                return cable;
        return {};
    }
    juce::StringArray names() {
        juce::StringArray out;
        for (const auto& s : snapshots().list())
            out.add(s.name);
        return out;
    }
};

} // namespace snapshot_test
