// MacroFaceCardTests.cpp
//
// A folded macro with a face draws it as its card (Source/UI/Macros/MacroCardComponent/MacroCardFace.cpp): the face's
// controls from a CardBody, jacks along the top, a width step, and a size measured from the body. The committed
// Tools/ui-verify/fixtures/faced-macro.agsproj is the project the checks run on; a faceless macro is held to the
// strips and size it always had. docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroFace.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "ProjectBundle.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"
#include "UI/Macros/MacroCardComponent/MacroPreviewLayout.h"
#include <gtest/gtest.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

struct FacedProject {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    synth::TimelineDoc timeline;
    synth::MidiRemoteProjectDoc midiRemote;
    juce::String macroId;

    FacedProject() {
        editor.setSize(1600, 1200);
        const auto bundle = juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("faced-macro.agsproj");
        const auto result =
            synth::ProjectBundle::load(bundle, engine.getGraph(), timeline, editor.getPatchDocument(),
                                       editor.getMacros(), midiRemote, nullptr, nullptr, nullptr, nullptr);
        loaded = result.ok;
        editor.updateComponents();
        if (!editor.getMacros().getAll().empty())
            macroId = editor.getMacros().getAll().front().id;
    }
    bool loaded = false;

    MacroCardComponent* card() { return editor.getMacroController().getMacroCard(macroId); }
    NodeID nodeOf(const char* type) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->getProcessor() != nullptr && n->getProcessor()->getName() == type)
                return n->nodeID;
        return {};
    }
    juce::AudioProcessor* processorOf(const char* type) {
        auto* n = engine.getGraph().getNodeForId(nodeOf(type));
        return n != nullptr ? n->getProcessor() : nullptr;
    }
    void setFaceWidth(double step) {
        auto face = *editor.getMacros().find(macroId)->face;
        face.widthStep = step;
        editor.getMacroController().setMacroFace(macroId, face);
    }
};

juce::MouseEvent mouseEvent(juce::Component& comp, juce::Point<float> position, juce::Point<float> downPos,
                            bool dragged) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), position,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &comp, &comp, juce::Time::getCurrentTime(), downPos, juce::Time::getCurrentTime(), 1,
                            dragged);
}

} // namespace

TEST(MacroFaceCard, TheFixtureFaceValidatesAgainstItsGraph) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    const auto* macro = p.editor.getMacros().find(p.macroId);
    ASSERT_NE(macro, nullptr);
    ASSERT_TRUE(macro->face.has_value());
    std::set<juce::String> nodes;
    for (const auto& uuid : p.editor.getMacros().descendantMembers(p.macroId))
        if (!macro->memberIsPort(uuid))
            nodes.insert(uuid);
    EXPECT_EQ(synth::validateMacroFace(*macro->face, nodes, synth::macroFaceParamsInGraph(p.engine.getGraph())), "");
}

TEST(MacroFaceCard, ALoadedFacedMacroShowsItsFaceAndNothingMovesAfterASettle) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    auto* card = p.card();
    ASSERT_NE(card, nullptr);
    EXPECT_TRUE(card->isVisible());
    EXPECT_TRUE(card->isShowingFace());
    EXPECT_EQ(card->getFaceControlCount(), 4);
    EXPECT_EQ(card->getWidth(), 420) << "width step 1.5";
    const auto bounds = card->getBounds();
    p.editor.updateComponents();
    EXPECT_EQ(card->getBounds(), bounds);
    EXPECT_EQ(card->getPosition(), p.editor.getMacros().find(p.macroId)->bounds.getPosition());
}

TEST(MacroFaceCard, TheMeasuredHeightIsTheBuiltHeightAtWidthStepsOneAndTwo) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    for (const double step : {1.0, 2.0}) {
        p.setFaceWidth(step);
        auto* card = p.card();
        ASSERT_NE(card, nullptr);
        EXPECT_EQ(card->getWidth(), step == 1.0 ? 280 : 560);
        EXPECT_EQ(card->getHeight(), card->getFaceSize().y);
        // The body is laid out inside the card, with the bottom padding under its lowest control.
        int lowest = 0;
        for (auto* child : card->getChildren())
            if (child->isVisible())
                lowest = std::max(lowest, child->getBottom());
        EXPECT_LE(lowest + synth::cardbody::kBottomPadding, card->getHeight()) << "step " << step;
    }
}

TEST(MacroFaceCard, AFacelessMacroKeepsItsStripsAndItsSize) {
    AudioEngine engine;
    GraphEditor editor(engine);
    editor.setSize(1600, 1200);
    auto addAt = [&](std::unique_ptr<juce::AudioProcessor> proc, int x) {
        auto node = engine.getGraph().addNode(std::move(proc));
        node->properties.set("x", x);
        node->properties.set("y", 100);
        node->properties.set("uuid", juce::Uuid().toDashedString());
        editor.updateComponents();
        return node->nodeID;
    };
    const auto a = addAt(std::make_unique<OscillatorModule>(), 100);
    const auto b = addAt(std::make_unique<FilterModule>(), 500);
    editor.setSelectedNodes({a, b});
    const auto macroId = editor.getMacroController().groupSelectionIntoMacro();
    ASSERT_FALSE(macroId.isEmpty());
    auto& controller = editor.getMacroController();
    controller.addMacroPort(macroId, true, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, "In");
    controller.addMacroPort(macroId, false, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, "Out");

    auto* card = controller.getMacroCard(macroId);
    ASSERT_NE(card, nullptr);
    EXPECT_FALSE(card->isShowingFace());
    EXPECT_EQ(card->getFaceControlCount(), 0);
    EXPECT_EQ(card->getWidth(), synth::LayoutUtil::kSingleWidth);
    EXPECT_EQ(card->getHeight(), detail::macroCardHeightFor(1));
    EXPECT_EQ(controller.macroCardStripWidths(macroId).first, detail::kMacroCardStripWidth);
    for (const auto& port : controller.macroCardPortLayout(macroId)) {
        const int x = port.isInput ? detail::kMacroCardJackInsetX
                                   : synth::LayoutUtil::kSingleWidth - detail::kMacroCardJackInsetX;
        EXPECT_EQ(port.jackPos, juce::Point<int>(x, detail::kMacroPortRowsTop + detail::kMacroPortRowHeight / 2));
    }
}

TEST(MacroFaceCard, JacksSitAlongTheTopAndEveryCableEndIsItsPaintedJack) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    auto& controller = p.editor.getMacroController();
    controller.addMacroPort(p.macroId, true, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, "In");
    controller.addMacroPort(p.macroId, false, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1, "Out");
    const auto stereo = controller.addMacroPort(p.macroId, false, synth::MacroPortKind::AudioCV, MacroPortShape::Stereo,
                                                1, "Stereo out");
    ASSERT_FALSE(stereo.isEmpty());
    auto* card = p.card();
    ASSERT_NE(card, nullptr);
    ASSERT_TRUE(card->isShowingFace());

    int rowsOut = 0, jacksOfStereo = 0;
    for (const auto& port : controller.macroCardPortLayout(p.macroId)) {
        EXPECT_EQ(port.jackPos.x, port.isInput ? 10 : card->getWidth() - 10);
        EXPECT_EQ(port.jackPos.y, macro_face::jackY(port.row));
        if (!port.isInput)
            rowsOut = std::max(rowsOut, port.row + 1);
        jacksOfStereo += port.nodeUuid == stereo ? 1 : 0;
        const auto anchor = controller.collapsedCardJackAnchor(controller.resolveMemberNodeId(port.nodeUuid),
                                                               std::max(0, port.visibleJack), port.isInput);
        ASSERT_TRUE(anchor.has_value());
        EXPECT_EQ(anchor->toInt(), card->getPosition() + port.jackPos);
    }
    EXPECT_GE(rowsOut, 2);
    EXPECT_GE(jacksOfStereo, 1);
    EXPECT_EQ(card->getHeight(), card->getFaceSize().y);
    EXPECT_GE(card->getHeight(), macro_face::bodyTop(rowsOut)) << "the body starts under the lowest jack";
    for (auto* child : card->getChildren())
        if (child->isVisible() && dynamic_cast<juce::Slider*>(child) != nullptr)
            EXPECT_GE(child->getY(), macro_face::bodyTop(rowsOut)) << "a control sits below every jack";
}

TEST(MacroFaceCard, TurningAFaceKnobMovesTheMembersParameterAndUndoRestoresIt) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    auto* card = p.card();
    ASSERT_NE(card, nullptr);
    auto* knob = dynamic_cast<juce::Slider*>(card->findChildWithID("Cutoff"));
    ASSERT_NE(knob, nullptr);
    auto* cutoff = findParameterByID(p.processorOf("Filter"), "cutoff");
    ASSERT_NE(cutoff, nullptr);
    const float before = cutoff->getValue();

    const juce::Point<float> down(knob->getWidth() * 0.5f, knob->getHeight() * 0.4f);
    knob->mouseDown(mouseEvent(*knob, down, down, false));
    knob->mouseDrag(mouseEvent(*knob, down + juce::Point<float>(0.0f, -40.0f), down, true));
    knob->mouseUp(mouseEvent(*knob, down + juce::Point<float>(0.0f, -40.0f), down, true));
    EXPECT_NE(cutoff->getValue(), before);

    ASSERT_TRUE(p.undo.undo());
    cutoff = findParameterByID(p.processorOf("Filter"), "cutoff");
    EXPECT_NEAR(cutoff->getValue(), before, 1.0e-4f);
}

TEST(MacroFaceCard, DeletingAMemberDropsItsItemsAndUngroupingDropsTheFace) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    p.editor.setSelectedNodes({p.nodeOf("Filter")});
    p.editor.deleteSelection();
    auto* card = p.card();
    ASSERT_NE(card, nullptr);
    EXPECT_TRUE(card->isShowingFace());
    EXPECT_EQ(card->getFaceControlCount(), 2) << "the Oscillator's and the LFO's controls are left";
    EXPECT_EQ(card->findChildWithID("Cutoff"), nullptr);
    EXPECT_EQ(card->getHeight(), card->getFaceSize().y);

    ASSERT_TRUE(p.undo.undo()); // the Filter is back, with its items
    card = p.card();
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->getFaceControlCount(), 4);

    p.editor.getMacroController().selectMacro(p.macroId, false);
    p.editor.getMacroController().ungroupSelection();
    EXPECT_EQ(p.card(), nullptr);
}

TEST(MacroFaceCard, EachMemberFliesToTheBoundsOfItsOwnControlsAndOneWithNoneToTheCentre) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    auto* card = p.card();
    ASSERT_NE(card, nullptr);
    const auto& controller = p.editor.getMacroController();
    const auto previews = controller.macroMemberPreviews(p.macroId);
    const auto uuids = controller.macroPreviewUuids(previews);
    ASSERT_EQ(uuids.size(), 3u);
    auto boxes = card->faceMemberBoxes(uuids);
    ASSERT_EQ(boxes.size(), 3u);
    for (size_t i = 0; i < boxes.size(); ++i) {
        EXPECT_TRUE(card->getLocalBounds().toFloat().contains(boxes[i])) << "box " << i << " is on the card";
        EXPECT_GT(boxes[i].getWidth(), 2.0f) << "a member with controls flies to them, not a point";
    }
    // The Filter has two knobs side by side: its box is wider than the LFO's single knob.
    size_t filter = 0, lfo = 0;
    for (size_t i = 0; i < previews.size(); ++i) {
        filter = previews[i].nodeUid == p.nodeOf("Filter").uid ? i : filter;
        lfo = previews[i].nodeUid == p.nodeOf("LFO").uid ? i : lfo;
    }
    EXPECT_GT(boxes[filter].getWidth(), boxes[lfo].getWidth());

    boxes = card->faceMemberBoxes({{"not-a-member"}});
    ASSERT_EQ(boxes.size(), 1u);
    EXPECT_EQ(boxes[0].getCentre(), card->getLocalBounds().getCentre().toFloat());

    const auto none =
        macro_preview::faceBoxes({{}, {juce::Rectangle<int>(10, 10, 20, 20), juce::Rectangle<int>(50, 40, 20, 20)}},
                                 juce::Rectangle<int>(0, 0, 200, 100));
    EXPECT_EQ(none[0].getCentre(), juce::Point<float>(100.0f, 50.0f));
    EXPECT_EQ(none[1], juce::Rectangle<float>(10.0f, 10.0f, 60.0f, 50.0f));
}

TEST(MacroFaceCard, TheCardReportsItsFaceToTestMode) {
    FacedProject p;
    ASSERT_TRUE(p.loaded);
    juce::DynamicObject state;
    p.card()->addTestModeState(state);
    EXPECT_TRUE((bool)state.getProperty("face"));
    EXPECT_EQ((int)state.getProperty("faceControls"), 4);
    EXPECT_EQ((double)state.getProperty("faceWidthStep"), 1.5);
}
