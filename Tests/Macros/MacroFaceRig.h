// MacroFaceRig.h -- a folded macro in a real GraphEditor with "Edit Layout..." opened from its real menu, for the tests
// of a macro's face. The project comes from Tools/ui-verify/fixtures; a test may change its JSON before it loads.

#pragma once

#include "../UI/Graph/CardBody/CardBodyTestHelpers.h"
#include "../UI/Graph/CardLayoutEditor/OnCard/OnCardOutlineCheck.h"
#include "../UI/Theme/ThemeSweep/ThemeSweepSupport.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroFace.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModCurve.h"
#include "ProjectBundle.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardItemKey.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutAddPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditor.h"
#include "UI/Graph/CardLayoutEditor/OnCard/MacroFaceEditor.h"
#include "UI/Graph/CardLayoutEditor/OnCard/MacroFaceSuggestion.h"
#include "UI/Graph/CardOutline.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <functional>
#include <gtest/gtest.h>

namespace macro_face_test {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::ui::CardLayoutOnCardEditor;

inline const juce::String kOsc = "aaaaaaaa-0000-4000-8000-000000000001";
inline const juce::String kFilter = "aaaaaaaa-0000-4000-8000-000000000002";
inline const juce::String kLfo = "aaaaaaaa-0000-4000-8000-000000000004";

inline const juce::String kBank = "aaaaaaaa-0000-4000-8000-000000000007";
/** Wobble Bass, folded and faceless: a Macros module of two knobs, Oscillator, Filter and LFO, with a Reverb to its
 *  right and a Delay under it. */
inline const juce::String kWobbleBass = "wobble-bass-folded.agsproj";

/** Takes members out of the project's one macro (their modules stay in the patch). */
inline void dropMembers(juce::var& project, const juce::StringArray& uuids) {
    auto* members = project["macros"][0]["members"].getArray();
    for (const auto& uuid : uuids)
        members->removeAllInstancesOf(uuid);
}

/** Puts one more module inside the macro. */
inline void addMember(juce::var& project, int id, const juce::String& type, const juce::String& uuid, int x) {
    auto* position = new juce::DynamicObject();
    position->setProperty("x", x);
    position->setProperty("y", 200);
    auto* node = new juce::DynamicObject();
    node->setProperty("id", id);
    node->setProperty("type", type);
    node->setProperty("uuid", uuid);
    node->setProperty("params", juce::var(new juce::DynamicObject()));
    node->setProperty("position", juce::var(position));
    project["nodes"].getArray()->add(juce::var(node));
    project["macros"][0]["members"].getArray()->add(uuid);
}

struct FaceRig {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    synth::TimelineDoc timeline;
    synth::MidiRemoteProjectDoc midiRemote;
    juce::String macroId;
    std::unique_ptr<juce::Component> panel;

    /** `change` edits the project's JSON before it loads. */
    explicit FaceRig(const juce::String& project, const std::function<void(juce::var&)>& change = {},
                     bool reducedMotion = true) {
        const auto source =
            juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile(project).getChildFile("project.json");
        auto json = juce::JSON::parse(source);
        if (change)
            change(json);
        const auto bundle = juce::File::createTempFile("agsproj");
        EXPECT_TRUE(bundle.createDirectory().wasOk());
        EXPECT_TRUE(bundle.getChildFile("project.json").replaceWithText(juce::JSON::toString(json)));
        load(bundle, reducedMotion);
        bundle.deleteRecursively();
    }
    explicit FaceRig(bool faced = false) {
        load(juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("faced-macro.agsproj"), true);
        if (!faced) {
            editor.getMacros().setFace(macroId, std::nullopt);
            editor.updateComponents();
        }
    }
    void load(const juce::File& bundle, bool reducedMotion) {
        synth::ui::setReducedMotionForTest(reducedMotion);
        CardLayoutOnCardEditor::setControlPanelLauncherForTest(
            [this](std::unique_ptr<juce::Component> launched) { panel = std::move(launched); });
        editor.setSize(1600, 1200);
        editor.setVisible(true);
        const auto result =
            synth::ProjectBundle::load(bundle, engine.getGraph(), timeline, editor.getPatchDocument(),
                                       editor.getMacros(), midiRemote, nullptr, nullptr, nullptr, nullptr);
        EXPECT_TRUE(result.ok);
        editor.updateComponents();
        macroId = editor.getMacros().getAll().front().id;
    }
    ~FaceRig() {
        if (auto* open = onCard())
            open->cancel();
        panel.reset();
        CardLayoutOnCardEditor::setControlPanelLauncherForTest(nullptr);
        synth::ui::setReducedMotionForTest(std::nullopt);
        editor.detachAllModuleComponents();
    }

    const synth::Macro& macro() { return *editor.getMacros().find(macroId); }
    bool hasFace() { return macro().face.has_value(); }
    MacroCardComponent* card() { return editor.getMacroController().getMacroCard(macroId); }

    CardLayoutOnCardEditor* onCard() {
        for (auto* child : editor.getChildren())
            if (auto* found = dynamic_cast<CardLayoutOnCardEditor*>(child); found != nullptr && found->isVisible())
                return found;
        return nullptr;
    }

    /** Picks "Edit Layout..." from the folded card's menu. */
    CardLayoutOnCardEditor* open() {
        const auto menu = editor.buildMacroMenu(macroId);
        const auto* item = cardbody_test::menuItem(menu, "Edit Layout...");
        if (item == nullptr || !item->action)
            return nullptr;
        item->action();
        return onCard();
    }

    static juce::String key(const juce::String& node, const juce::String& param) {
        return synth::cardItemKey(node, param);
    }

    /** The keys on the face the card draws now, in order. */
    juce::StringArray drawn() {
        juce::StringArray keys;
        if (auto* c = card(); c != nullptr && c->getCardBody() != nullptr)
            for (const auto& item : c->getCardBody()->getPlan().items)
                if (item.param != nullptr)
                    keys.add(item.key());
        return keys;
    }

    bool press(const juce::String& itemKey, int keyCode) {
        auto* open = onCard();
        auto* outline =
            open != nullptr ? reinterpret_cast<juce::Component*>(open->getOutlineForTest(itemKey)) : nullptr;
        return outline != nullptr && outline->keyPressed(juce::KeyPress(keyCode));
    }
    bool remove(const juce::String& itemKey) { return press(itemKey, juce::KeyPress::deleteKey); }

    synth::ui::CardLayoutAddPanel* addPanel() {
        auto* open = onCard();
        if (open == nullptr || !open->getAddButtonForTest().onClick)
            return nullptr;
        open->getAddButtonForTest().onClick();
        return open->getAddPanelForTest();
    }

    MacroControlModule* bank() {
        for (auto* node : engine.getGraph().getNodes())
            if (auto* found = dynamic_cast<MacroControlModule*>(node->getProcessor()))
                return found;
        return nullptr;
    }
    bool undoOnce() {
        const bool done = undo.undo();
        if (auto* open = onCard())
            open->runQueuedSyncForTest();
        return done;
    }
};

} // namespace macro_face_test
