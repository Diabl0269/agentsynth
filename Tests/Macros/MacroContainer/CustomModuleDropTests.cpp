// Concern: a custom module (one faced macro) dragged in from the library: the outline is one card, it lands folded with
// its face standing where the outline showed, and the copy is independent of the snippet and of the original.
#include "AudioEngine/AudioEngine.h"
#include "MacroContainerTestHelpers.h"
#include "MacroFace.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "SnippetManager.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

using synth::CardParamItem;
using synth::CardSection;
using synth::MacroFace;

class DragSource : public juce::Component {};

juce::String firstParam(AudioEngine& engine, NodeID id) {
    for (auto* param : engine.getGraph().getNodeForId(id)->getProcessor()->getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            return withId->paramID;
    return {};
}

struct Rig {
    AudioEngine engine;
    GraphEditor editor{engine};
    NodeID a, b;
    juce::String macroId;

    explicit Rig(bool withFace) {
        editor.setSize(1600, 1200);
        a = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 100, 100);
        b = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 500, 100);
        editor.setSelectedNodes({a, b});
        macroId = editor.getMacroController().groupSelectionIntoMacro();
        if (withFace) {
            MacroFace face;
            face.widthStep = 1.5;
            CardSection section;
            section.id = "main";
            for (const auto id : {a, b}) {
                CardParamItem item;
                item.node = uuidOf(engine, id);
                item.paramId = firstParam(engine, id);
                section.items.emplace_back(item);
            }
            face.layout.sections.push_back(std::move(section));
            editor.getMacroController().setMacroFace(macroId, face);
        }
        editor.getMacroController().selectMacro(macroId, false);
        const auto snippet = editor.extractSelectionSnippet("Wobble Bass");
        editor.snippetProvider = [snippet](const juce::String&) { return snippet; };
    }

    juce::DragAndDropTarget::SourceDetails details(DragSource& source) {
        return {juce::var(synth::SnippetManager::payloadForName("Wobble Bass")), &source, {900, 700}};
    }

    const synth::Macro* copy() {
        for (const auto& macro : editor.getMacros().getAll())
            if (macro.id != macroId)
                return &macro;
        return nullptr;
    }
};

} // namespace

TEST(CustomModuleDrop, TheOutlineIsTheFacedCardAndTheMacroLandsFoldedExactlyThere) {
    Rig rig(/*withFace=*/true);
    ASSERT_TRUE(rig.editor.getMacros().find(rig.macroId)->face.has_value());
    DragSource source;
    const auto details = rig.details(source);

    rig.editor.itemDragEnter(details);
    ASSERT_TRUE(rig.editor.getDragDropController().isDragPreviewActive());
    const auto outline = rig.editor.getDragDropController().getDragPreviewGhost();
    EXPECT_EQ(outline.getWidth(), 420)
        << "a faced custom module is outlined as its face's card, not a plain folded one";
    EXPECT_GT(outline.getHeight(), 90);

    rig.editor.itemDropped(details);
    const auto* landed = rig.copy();
    ASSERT_NE(landed, nullptr);
    EXPECT_TRUE(landed->collapsed);
    EXPECT_EQ(landed->bounds, outline) << "what the outline showed is where the card stands";
    const auto* card = rig.editor.getMacroController().getMacroCard(landed->id);
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->getBounds(), outline) << "and the card that is drawn there is the same size";
}

TEST(CustomModuleDrop, TheLandedCopyKeepsItsFaceOnItsOwnModulesAndHasNoLinkBack) {
    Rig rig(/*withFace=*/true);
    DragSource source;
    rig.editor.itemDropped(rig.details(source));
    const auto* landed = rig.copy();
    ASSERT_NE(landed, nullptr);
    const auto* original = rig.editor.getMacros().find(rig.macroId);

    EXPECT_NE(landed->id, original->id);
    ASSERT_TRUE(landed->face.has_value());
    EXPECT_EQ(landed->members.size(), 2u);
    for (const auto& item : landed->face->layout.sections[0].items) {
        const auto& node = std::get<CardParamItem>(item).node;
        ASSERT_TRUE(node.has_value());
        EXPECT_TRUE(landed->hasMember(*node)) << "the face's controls resolve to the copy's modules";
        EXPECT_FALSE(original->hasMember(*node));
    }
}

TEST(CustomModuleDrop, TwoDropsAreTwoIndependentCards) {
    Rig rig(/*withFace=*/true);
    DragSource source;
    const auto details = rig.details(source);
    rig.editor.itemDropped(details);
    rig.editor.itemDropped(details);
    EXPECT_EQ(rig.editor.getMacros().size(), 3);
    std::set<juce::String> ids;
    for (const auto& macro : rig.editor.getMacros().getAll())
        ids.insert(macro.id);
    EXPECT_EQ(ids.size(), 3u);
}

TEST(CustomModuleDrop, AMacroWithNoFaceKeepsTheGroupOutlineAndItsOwnFoldState) {
    Rig rig(/*withFace=*/false);
    DragSource source;
    const auto details = rig.details(source);
    rig.editor.itemDragEnter(details);
    EXPECT_NE(rig.editor.getDragDropController().getDragPreviewGhost().getHeight(), 90);
    rig.editor.itemDropped(details);
    const auto* landed = rig.copy();
    ASSERT_NE(landed, nullptr);
    EXPECT_EQ(landed->collapsed, rig.editor.getMacros().find(rig.macroId)->collapsed);
}
