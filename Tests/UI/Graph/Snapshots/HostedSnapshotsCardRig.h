#pragma once

// HostedSnapshotsCardRig.h -- HostedSnapshotRig.h's patch on a real canvas: a hosted plugin's card with a knob per
// parameter, its Snapshots button and its panel.
#include "../../../Plugin/Snapshots/HostedSnapshotRig.h"
#include "AppUndoManager.h"
#include "SnapshotsCardInput.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/Snapshots/SnapshotKnobDisplay.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Graph/Snapshots/SnapshotsPanel.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"

namespace hosted_snapshot_test {

struct HostedCardRig : Rig {
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;

    explicit HostedCardRig(const juce::var& json, std::vector<StubParamSpec> params = specs(), bool wait = true)
        : Rig(json, std::move(params), wait) {
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        editor->setSize(2400, 1800);
        editor->setVisible(true);
        int x = 40;
        for (auto* n : engine.getGraph().getNodes()) {
            n->properties.set("x", x);
            n->properties.set("y", 40);
            x += 700;
        }
        editor->updateComponents();
        tick();
    }
    ~HostedCardRig() { editor.reset(); }

    ModuleComponent* cardOrNull() {
        auto* n = node();
        for (auto* c : editor->getModuleComponents())
            if (n != nullptr && c->getNodeId() == n->nodeID)
                return c;
        return nullptr;
    }
    ModuleComponent& card() { return *cardOrNull(); }
    synth::ui::SnapshotsCard& feature() { return *card().getSnapshotsCard(); }
    synth::ui::SnapshotsPanel& panel() {
        if (feature().panel() == nullptr)
            throw std::runtime_error("HostedCardRig::panel(): nothing opened the snapshots panel");
        return *feature().panel();
    }
    void tick() {
        editor->timerCallback();
        for (auto* c : editor->getModuleComponents())
            if (auto* s = c->getSnapshotsCard()) {
                s->poll();
                if (s->isOpen())
                    s->panel()->mapController().getFollowPump().frameForTest();
            }
    }
    void playFor(int ms) {
        const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
        while (juce::Time::getMillisecondCounterHiRes() < end) {
            driver->renderBlocks(1);
            tick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        }
    }
    void click(juce::Button& button) {
        snapshot_test::clickAndWait(button);
        tick();
    }
    void openPanel() { click(feature().button()); }

    template <typename Widget>
    Widget& widget(const juce::String& componentId) {
        auto* found = dynamic_cast<Widget*>(card().findChildWithID(componentId));
        if (found == nullptr)
            throw std::runtime_error(("no " + componentId + " on the card").toStdString());
        return *found;
    }
    juce::Slider& knob(const juce::String& paramId) { return widget<juce::Slider>("hostedKnob:" + paramId); }
    void turnKnob(juce::Slider& slider, int dy, const std::function<void()>& whileHeld = {}) {
        snapshot_test::pressAndDrag(slider, slider.getLocalBounds().toFloat().getCentre().translated(0.0f, -8.0f),
                                    {0.0f, (float)dy}, whileHeld);
    }
    juce::String text() { return juce::JSON::toString(json()); }
};

} // namespace hosted_snapshot_test
