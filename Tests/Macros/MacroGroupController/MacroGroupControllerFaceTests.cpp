// MacroGroupControllerFaceTests.cpp
//
// MacroGroupController::setMacroFace: one undo step per write, no step for an unchanged write, and a member removed
// through the controller taking its face items with it in the same step (undo brings them back).

#include "../MacroContainer/MacroContainerTestHelpers.h"
#include "AppUndoManager.h"
#include "MacroFace.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/VCAModule.h"

#include <gtest/gtest.h>

namespace {

using synth::CardParamItem;
using synth::CardSection;
using synth::MacroFace;

juce::String firstParamId(AudioEngine& engine, NodeID id) {
    for (auto* param : engine.getGraph().getNodeForId(id)->getProcessor()->getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            return withId->paramID;
    return {};
}

MacroFace faceOver(const std::vector<std::pair<juce::String, juce::String>>& nodeAndParam) {
    MacroFace face;
    face.widthStep = 1.5;
    CardSection s;
    s.id = "main";
    for (const auto& [node, paramId] : nodeAndParam) {
        CardParamItem item;
        item.node = node;
        item.paramId = paramId;
        s.items.emplace_back(item);
    }
    face.layout.sections.push_back(std::move(s));
    return face;
}

struct Rig {
    AudioEngine engine;
    AppUndoManager undoManager;
    GraphEditor editor{engine, &undoManager};
    NodeID a, b, c;
    juce::String uuidA, uuidB, uuidC;
    juce::String macroId;

    Rig() {
        undoManager.setGraphEditor(&editor);
        editor.setSize(1600, 1200);
        a = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 100, 100);
        b = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 500, 100);
        c = addModuleAt(editor, engine, std::make_unique<VCAModule>(), 900, 100);
        uuidA = uuidOf(engine, a);
        uuidB = uuidOf(engine, b);
        uuidC = uuidOf(engine, c);
        editor.setSelectedNodes({a, b, c});
        macroId = editor.getMacroController().groupSelectionIntoMacro();
        undoManager.clearUndoHistory();
    }

    MacroFace face() { return faceOver({{uuidA, firstParamId(engine, a)}, {uuidB, firstParamId(engine, b)}}); }
    const synth::Macro* macro() { return editor.getMacros().find(macroId); }
};

} // namespace

TEST(MacroGroupControllerFace, SetFaceIsOneUndoStepAndRedoRestoresIt) {
    Rig rig;
    ASSERT_FALSE(rig.macroId.isEmpty());
    const auto face = rig.face();

    rig.editor.getMacroController().setMacroFace(rig.macroId, face);
    ASSERT_TRUE(rig.macro()->face.has_value());
    EXPECT_EQ(*rig.macro()->face, face);

    ASSERT_TRUE(rig.undoManager.canUndo());
    rig.undoManager.undo();
    EXPECT_FALSE(rig.macro()->face.has_value()) << "one undo removes the face";
    EXPECT_FALSE(rig.undoManager.canUndo()) << "the write was exactly one step";

    rig.undoManager.redo();
    ASSERT_TRUE(rig.macro()->face.has_value());
    EXPECT_EQ(*rig.macro()->face, face);
}

TEST(MacroGroupControllerFace, ClearingAFaceIsOneUndoStep) {
    Rig rig;
    rig.editor.getMacroController().setMacroFace(rig.macroId, rig.face());
    rig.undoManager.clearUndoHistory();

    rig.editor.getMacroController().setMacroFace(rig.macroId, std::nullopt);
    EXPECT_FALSE(rig.macro()->face.has_value());
    ASSERT_TRUE(rig.undoManager.canUndo());
    rig.undoManager.undo();
    EXPECT_TRUE(rig.macro()->face.has_value());
}

TEST(MacroGroupControllerFace, SettingTheSameFaceAgainRecordsNothing) {
    Rig rig;
    rig.editor.getMacroController().setMacroFace(rig.macroId, rig.face());
    rig.undoManager.clearUndoHistory();

    rig.editor.getMacroController().setMacroFace(rig.macroId, rig.face());
    EXPECT_FALSE(rig.undoManager.canUndo());

    rig.editor.getMacroController().setMacroFace("no-such-macro", rig.face());
    EXPECT_FALSE(rig.undoManager.canUndo());
}

TEST(MacroGroupControllerFace, RemovingAMemberDropsItsFaceItemsInTheSameStepAndUndoBringsThemBack) {
    Rig rig;
    rig.editor.getMacroController().setMacroFace(rig.macroId, rig.face());
    rig.undoManager.clearUndoHistory();

    rig.editor.getMacroController().removeSelectionFromMacro(rig.macroId, {rig.uuidA});
    ASSERT_NE(rig.macro(), nullptr);
    ASSERT_FALSE(rig.macro()->hasMember(rig.uuidA));
    ASSERT_TRUE(rig.macro()->face.has_value());
    const auto& items = rig.macro()->face->layout.sections[0].items;
    ASSERT_EQ(items.size(), 1u) << "the removed member's item is gone";
    EXPECT_EQ(*std::get<CardParamItem>(items[0]).node, rig.uuidB);

    ASSERT_TRUE(rig.undoManager.canUndo());
    rig.undoManager.undo();
    ASSERT_NE(rig.macro(), nullptr);
    EXPECT_TRUE(rig.macro()->hasMember(rig.uuidA));
    ASSERT_TRUE(rig.macro()->face.has_value());
    EXPECT_EQ(*rig.macro()->face, rig.face()) << "one undo restores the member and its face item together";
    EXPECT_FALSE(rig.undoManager.canUndo()) << "the removal and the prune were one step";
}
