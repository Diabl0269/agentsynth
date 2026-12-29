// MacroFaceEditorTests.cpp
//
// "Edit Layout..." on a folded macro (Source/UI/Graph/CardLayoutEditor/OnCard/MacroFaceLayoutSource.cpp): the on-card
// editor over the card's face, opened from the macro menu and driven through its real keys and buttons. The project is
// Tools/ui-verify/fixtures/faced-macro.agsproj (Oscillator, Filter and LFO in "Wobble Bass"), with its face taken off
// for the faceless rules. docs/macros/custom-module-design.md.

#include "../UI/Graph/CardBody/CardBodyTestHelpers.h"
#include "../UI/Graph/CardLayoutEditor/OnCard/OnCardOutlineCheck.h"
#include "../UI/Theme/ThemeSweep/ThemeSweepSupport.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MacroFace.h"
#include "MacroFaceRig.h"
#include "Modules/MacroControlModule.h"
#include "Modules/ModCurve.h"
#include "ProjectBundle.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Assistant/AskSynthyControl.h"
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
#include <gtest/gtest.h>

using namespace macro_face_test;

TEST(MacroFaceEditor, TheMenuOffersEditLayoutOnAFoldedMacroOnly) {
    FaceRig rig;
    const auto folded = rig.editor.buildMacroMenu(rig.macroId);
    EXPECT_NE(cardbody_test::menuItem(folded, "Edit Layout..."), nullptr);
    rig.editor.getMacroController().setMacroCollapsed(rig.macroId, false);
    const auto open = rig.editor.buildMacroMenu(rig.macroId);
    EXPECT_EQ(cardbody_test::menuItem(open, "Edit Layout..."), nullptr);
}

TEST(MacroFaceEditor, AFacelessMacroOpensOnASuggestionAndWritesNothing) {
    FaceRig rig;
    ASSERT_FALSE(rig.card()->isShowingFace());
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    EXPECT_FALSE(rig.hasFace());
    EXPECT_FALSE(rig.undo.canUndo());
    EXPECT_TRUE(rig.card()->isShowingFace());
    const auto keys = rig.drawn();
    EXPECT_GT(keys.size(), 3);
    // The Rate's other half and its Sync button are on the face too, with no outline of their own.
    EXPECT_GT(open->getOutlineCountForTest(), 3);
    EXPECT_LE(open->getOutlineCountForTest(), synth::ui::kSuggestedControls);
    for (const auto& uuid : {kOsc, kFilter, kLfo}) {
        bool any = false;
        for (const auto& key : keys)
            any = any || synth::cardItemKeyNode(key) == uuid;
        EXPECT_TRUE(any) << "every member puts a control on the suggestion: " << uuid;
    }
}

TEST(MacroFaceEditor, TheFirstEditWritesSuggestionAndChangeAsOneStep) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    const auto suggested = rig.drawn();
    const int outlines = rig.onCard()->getOutlineCountForTest();
    const auto gone = suggested[0];
    ASSERT_TRUE(rig.remove(gone));
    ASSERT_TRUE(rig.hasFace());
    EXPECT_EQ(rig.drawn().size(), suggested.size() - 1);
    EXPECT_FALSE(rig.drawn().contains(gone));

    ASSERT_TRUE(rig.undoOnce());
    EXPECT_FALSE(rig.hasFace());
    EXPECT_FALSE(rig.undo.canUndo()) << "one step held the suggestion and the change";
    ASSERT_NE(rig.onCard(), nullptr) << "the editor stays, over the suggestion again";
    EXPECT_EQ(rig.drawn(), suggested);
    EXPECT_EQ(rig.onCard()->getOutlineCountForTest(), outlines);
}

TEST(MacroFaceEditor, DoneWithNoEditsWritesTheSuggestionAsOneStep) {
    FaceRig rig;
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    const auto suggested = rig.drawn();
    const auto size = rig.card()->getBounds();
    open->done();
    ASSERT_TRUE(rig.hasFace());
    EXPECT_EQ(rig.drawn(), suggested);
    EXPECT_EQ(rig.card()->getBounds(), size) << "the preview is the committed card";
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_FALSE(rig.hasFace());
    EXPECT_FALSE(rig.undo.canUndo());
    EXPECT_FALSE(rig.card()->isShowingFace());
}

TEST(MacroFaceEditor, CancelOnAnUntouchedFacelessMacroRecordsNothing) {
    FaceRig rig;
    const auto before = rig.card()->getBounds();
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    open->cancel();
    EXPECT_FALSE(rig.hasFace());
    EXPECT_FALSE(rig.undo.canUndo());
    EXPECT_FALSE(rig.card()->isShowingFace());
    EXPECT_EQ(rig.card()->getBounds(), before);
}

TEST(MacroFaceEditor, CancelAfterEditsPutsTheOpeningFaceBackAsOneMoreStep) {
    FaceRig rig;
    const auto before = rig.card()->getBounds();
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    ASSERT_TRUE(rig.remove(rig.drawn()[0]));
    const auto edited = rig.drawn();
    rig.onCard()->cancel();
    EXPECT_FALSE(rig.hasFace());
    EXPECT_EQ(rig.card()->getBounds(), before);
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.hasFace()) << "Cancel was its own step";
    EXPECT_EQ(rig.drawn(), edited);
}

// Everything a face session can change: the modules and their state, and the macros.
static juce::String projectState(FaceRig& rig) {
    return juce::JSON::toString(synth::AIStateMapper::graphToJSON(rig.engine.getGraph())) +
           juce::JSON::toString(rig.editor.getMacros().toVar());
}

TEST(MacroFaceEditor, CancelTakesBackANewKnobAndItsMacrosModuleAsOneStep) {
    FaceRig rig;
    const auto before = projectState(rig);
    ASSERT_NE(rig.open(), nullptr);
    rig.addPanel()->getRowForTest("+knob")->onPick();
    const auto knob = rig.drawn()[0]; // the macro's own knobs lead the face
    ASSERT_EQ(synth::cardItemKeyParam(knob), "macro1");
    ASSERT_TRUE(rig.press(knob, juce::KeyPress::returnKey));
    rig.onCard()->getControlPanelForTest()->onMacroName("Wobble");
    const auto edited = projectState(rig);

    rig.onCard()->cancel();
    EXPECT_EQ(rig.bank(), nullptr);
    EXPECT_EQ(projectState(rig), before);
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_EQ(projectState(rig), edited) << "Cancel was one step";
}

TEST(MacroFaceEditor, CancelPutsBackAnExistingKnobsNameCurveAndCount) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    rig.addPanel()->getRowForTest("+knob")->onPick();
    rig.onCard()->done();
    const auto before = projectState(rig);

    ASSERT_NE(rig.open(), nullptr);
    const auto knob = rig.drawn()[0]; // the macro's own knobs lead the face
    ASSERT_EQ(synth::cardItemKeyParam(knob), "macro1");
    ASSERT_TRUE(rig.press(knob, juce::KeyPress::returnKey));
    rig.onCard()->getControlPanelForTest()->onMacroName("Wobble");
    rig.onCard()->getControlPanelForTest()->onMacroPolarity(true);
    rig.bank()->setMacroCurve(0, synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
    for (int added = 0; added < 4; ++added)
        rig.addPanel()->getRowForTest("+knob")->onPick();

    rig.onCard()->cancel();
    EXPECT_EQ(projectState(rig), before);
}

TEST(MacroFaceEditor, CancelAndDoneOnAnUntouchedFaceRecordNothing) {
    FaceRig rig(true);
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    open->cancel();
    open = rig.open();
    ASSERT_NE(open, nullptr);
    open->done();
    EXPECT_FALSE(rig.undo.canUndo());
}

TEST(MacroFaceEditor, TwoMembersWithTheSameParameterIdStayTwoControls) {
    FaceRig rig(true);
    auto face = *rig.macro().face;
    for (const auto& uuid : {kOsc, kLfo}) {
        synth::CardParamItem level;
        level.paramId = "level";
        level.node = uuid;
        face.layout.sections.back().items.emplace_back(level);
    }
    rig.editor.getMacroController().setMacroFace(rig.macroId, face);
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    const auto oscKey = FaceRig::key(kOsc, "level");
    const auto lfoKey = FaceRig::key(kLfo, "level");
    ASSERT_TRUE(rig.drawn().contains(oscKey));
    ASSERT_TRUE(rig.drawn().contains(lfoKey)) << "both levels are on the face";
    ASSERT_NE(open->getOutlineForTest(oscKey), nullptr);
    ASSERT_NE(open->getOutlineForTest(lfoKey), nullptr);
    ASSERT_TRUE(rig.remove(lfoKey));
    EXPECT_TRUE(rig.drawn().contains(oscKey));
    EXPECT_FALSE(rig.drawn().contains(lfoKey));
}

TEST(MacroFaceEditor, AddControlListsEveryMembersControlsUnderItsModule) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    auto* panel = rig.addPanel();
    ASSERT_NE(panel, nullptr);
    EXPECT_TRUE(panel->getHeaderTextsForTest().contains("Oscillator"));
    EXPECT_TRUE(panel->getHeaderTextsForTest().contains("Filter"));
    EXPECT_TRUE(panel->getHeaderTextsForTest().contains("LFO"));
    const auto detune = FaceRig::key(kOsc, "detune");
    auto* row = panel->getRowForTest(detune);
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(row->getTitle().startsWith(row->getControl().name + ", Oscillator, ")) << row->getTitle();
    EXPECT_TRUE(row->getTitle().contains(" of ")) << row->getTitle();
    ASSERT_NE(panel->getRowForTest("+knob"), nullptr);

    panel->setQueryForTest("detune");
    EXPECT_NE(panel->getRowForTest(detune), nullptr);
    EXPECT_EQ(panel->getRowForTest(FaceRig::key(kFilter, "drive")), nullptr);
    row = panel->getRowForTest(detune);
    ASSERT_TRUE(row->onPick);
    row->onPick();
    EXPECT_TRUE(rig.drawn().contains(detune));
    EXPECT_TRUE(rig.hasFace());
}

TEST(MacroFaceEditor, ANewKnobBringsAMacrosModuleAndTheKnobInOneStep) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    const auto suggested = rig.drawn();
    ASSERT_EQ(rig.bank(), nullptr);
    const auto jacks = rig.macro().ports.size();
    ASSERT_GT(jacks, 0u);
    auto* panel = rig.addPanel();
    ASSERT_NE(panel, nullptr);
    auto* row = panel->getRowForTest("+knob");
    ASSERT_NE(row, nullptr);
    row->onPick();
    ASSERT_NE(rig.bank(), nullptr);
    EXPECT_EQ(rig.macro().ports.size(), jacks) << "a new knob takes no jack off the card";
    ASSERT_TRUE(rig.hasFace());
    EXPECT_EQ(rig.drawn().size(), suggested.size() + 1);
    // The macro's own knobs lead the face, in their own group across the top.
    EXPECT_EQ(synth::cardItemKeyParam(rig.drawn()[0]), "macro1");

    panel = rig.addPanel();
    ASSERT_NE(panel, nullptr);
    panel->getRowForTest("+knob")->onPick();
    EXPECT_EQ(synth::cardItemKeyParam(rig.drawn()[0]), "macro1");
    EXPECT_EQ(synth::cardItemKeyParam(rig.drawn()[1]), "macro2") << "the next unused knob";

    ASSERT_TRUE(rig.undoOnce());
    ASSERT_TRUE(rig.undoOnce());
    EXPECT_EQ(rig.bank(), nullptr) << "the module, its membership and the knob went together";
    EXPECT_FALSE(rig.hasFace());
    EXPECT_FALSE(rig.undo.canUndo());
    EXPECT_EQ(rig.drawn(), suggested);
}

TEST(MacroFaceEditor, RenamingAKnobOnTheFaceIsOneStepAndUndoPutsTheCaptionBack) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    auto* panel = rig.addPanel();
    ASSERT_NE(panel, nullptr);
    panel->getRowForTest("+knob")->onPick();
    const auto knob = rig.drawn()[0]; // the macro's own knobs lead the face
    ASSERT_EQ(synth::cardItemKeyParam(knob), "macro1");
    ASSERT_TRUE(rig.press(knob, juce::KeyPress::returnKey));
    auto* control = rig.onCard()->getControlPanelForTest();
    ASSERT_NE(control, nullptr);
    ASSERT_TRUE(control->onMacroName);
    control->onMacroName("Wobble");
    EXPECT_EQ(rig.bank()->getMacroName(0), "Wobble");
    const auto captionOf = [&rig, &knob] {
        const auto& plan = rig.card()->getCardBody()->getPlan();
        const int index = plan.findParam(knob);
        auto* label = index >= 0 ? dynamic_cast<juce::Label*>(plan.items[(size_t)index].label) : nullptr;
        return label != nullptr ? label->getText() : juce::String();
    };
    EXPECT_EQ(captionOf(), "Wobble");
    const auto* widget = rig.card()->getCardBody()->findWidget(knob);
    ASSERT_NE(widget, nullptr);
    const auto asked = rig.card()->controlAt(*widget);
    ASSERT_TRUE(asked.has_value());
    EXPECT_TRUE(asked->label().startsWith("Wobble on "))
        << "the AI panel calls it what its menu does: " << asked->label();
    ASSERT_TRUE(rig.undoOnce());
    EXPECT_NE(captionOf(), "Wobble");
}

TEST(MacroFaceEditor, DeletingAMemberWhileOpenDropsItsControlsAndKeepsTheEditorSound) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    const auto lfoNode = rig.editor.getMacroController().resolveMemberNodeId(kLfo);
    ModuleComponent* lfoCard = nullptr;
    for (auto* comp : rig.editor.getModuleComponents())
        if (comp != nullptr && comp->getNodeId() == lfoNode)
            lfoCard = comp;
    ASSERT_NE(lfoCard, nullptr);
    rig.editor.deleteModule(lfoCard);
    ASSERT_NE(rig.onCard(), nullptr);
    rig.onCard()->runQueuedSyncForTest();
    for (const auto& key : rig.drawn())
        EXPECT_NE(synth::cardItemKeyNode(key), kLfo) << key;
    EXPECT_EQ(rig.onCard()->getOutlineCountForTest(), rig.drawn().size());
    rig.onCard()->done();
    ASSERT_TRUE(rig.hasFace());
    for (const auto& key : rig.drawn())
        EXPECT_NE(synth::cardItemKeyNode(key), kLfo) << key;
}

TEST(MacroFaceEditor, ExpandingTheMacroClosesTheEditorAndLeavesNoPreview) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    rig.editor.getMacroController().setMacroCollapsed(rig.macroId, false);
    if (auto* open = rig.onCard())
        open->runQueuedSyncForTest();
    EXPECT_EQ(rig.onCard(), nullptr);
    EXPECT_FALSE(rig.macro().previewFace.has_value());
    EXPECT_FALSE(rig.hasFace());
}

TEST(MacroFaceEditor, EscapeOnAControlCancelsAndTheOutlinesAreKeyboardStops) {
    FaceRig rig;
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    // One stop a control: the Rate's other half and the Sync button in its caption go with it, as on the LFO's card.
    for (const auto& item : rig.card()->getCardBody()->getPlan().items) {
        if (item.param == nullptr || !item.shown || item.sync)
            continue;
        const auto key = item.key();
        auto* outline = reinterpret_cast<juce::Component*>(open->getOutlineForTest(key));
        ASSERT_NE(outline, nullptr) << key;
        EXPECT_TRUE(outline->getWantsKeyboardFocus()) << key;
        EXPECT_TRUE(outline->getTitle().isNotEmpty()) << key;
    }
    ASSERT_TRUE(rig.press(rig.drawn()[0], juce::KeyPress::escapeKey));
    EXPECT_EQ(rig.onCard(), nullptr);
    EXPECT_FALSE(rig.hasFace());
}

TEST(MacroFaceEditor, TheWidthHandleStepsTheFaceAndDoneKeepsIt) {
    FaceRig rig;
    auto* open = rig.open();
    ASSERT_NE(open, nullptr);
    ASSERT_EQ(rig.card()->getWidth(), 560) << "three modules side by side";
    auto* handle = reinterpret_cast<juce::Component*>(open->getWidthHandleForTest());
    ASSERT_NE(handle, nullptr);
    ASSERT_TRUE(handle->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(rig.card()->getWidth(), 700);
    rig.onCard()->done();
    EXPECT_EQ(rig.card()->getWidth(), 700);
    EXPECT_EQ(rig.macro().face->widthStep, 2.5);
}

// Arrows select a folded card; the menu key must then open that card's menu, or Edit Layout is mouse only.
TEST(MacroFaceEditor, TheMenuKeyOnASelectedFoldedMacroOpensItsCardMenu) {
    FaceRig rig;
    rig.editor.getMacroController().selectMacro(rig.macroId, false);
    bool offersEditLayout = false;
    rig.card()->setShowContextMenuHookForTest(
        [&](juce::PopupMenu& menu) { offersEditLayout = cardbody_test::menuItem(menu, "Edit Layout...") != nullptr; });

    EXPECT_TRUE(rig.editor.showContextMenuForKeyboardFocus());
    EXPECT_TRUE(offersEditLayout);
}

TEST(MacroFaceEditor, TheNewKnobRowsTooltipReadsAsASentence) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    EXPECT_EQ(rig.addPanel()->getRowForTest("+knob")->getTooltip(), "Add a new knob of your own to the face");
}

// Regression test for FRO2800: the New knob row was the last of about 35 rows, below the fold of the scrolling list.
TEST(MacroFaceEditor, TheNewKnobRowStaysInViewWhateverTheListScrollsTo) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    auto* panel = rig.addPanel();
    ASSERT_NE(panel, nullptr);
    ASSERT_GT(panel->getRowCountForTest(), 20) << "every member's controls are listed";
    auto* knob = panel->getRowForTest("+knob");
    ASSERT_NE(knob, nullptr);
    const auto inPanel = [&] { return panel->getLocalBounds().contains(knob->getBoundsInParent()); };
    EXPECT_EQ(knob->getParentComponent(), panel) << "pinned outside the scrolling list";
    EXPECT_TRUE(inPanel());
    // Walk to the last of the other rows: the list scrolls, the pinned row does not move.
    const auto before = knob->getBoundsInParent();
    for (int i = 0; i < panel->getRowCountForTest(); ++i)
        panel->getSearchFieldForTest().onNavigationKey(juce::KeyPress(juce::KeyPress::downKey));
    EXPECT_EQ(knob->getBoundsInParent(), before);
    EXPECT_TRUE(inPanel());
    // The pinned row is the last stop of the arrow walk, and Return adds it.
    EXPECT_EQ(panel->getChosenIndexForTest(), panel->getRowCountForTest() - 1);
    EXPECT_TRUE(knob->isSelected());
    panel->setQueryForTest("detune");
    EXPECT_EQ(panel->getRowForTest("+knob")->getParentComponent(), panel);
}

// Regression test for FRO2800: the dashed boxes round the LFO's Bipolar and Retrig overlapped a few pixels. Boxes that
// stood edge to edge read as one, so there is room between any two, in both arrangements.
TEST(MacroFaceEditor, NoTwoOutlinesOnTheSuggestedFaceTouch) {
    FaceRig rig;
    ASSERT_NE(rig.open(), nullptr);
    for (const bool rows : {false, true}) {
        SCOPED_TRACE(rows ? "rows" : "columns");
        if (rows)
            ASSERT_TRUE(rig.onCard()->getEditBarForTest().getArrangeSwitch().keyPressed(
                juce::KeyPress(juce::KeyPress::leftKey)));
        std::vector<std::pair<juce::String, juce::Rectangle<float>>> areas;
        for (const auto& key : rig.drawn())
            if (auto* outline = rig.onCard()->getOutlineForTest(key); outline != nullptr && !outline->isPassThrough())
                areas.emplace_back(
                    key, outline->getOutlineArea().translated((float)outline->getX(), (float)outline->getY()));
        ASSERT_GT(areas.size(), 3u);
        for (size_t i = 0; i < areas.size(); ++i)
            for (size_t j = i + 1; j < areas.size(); ++j)
                EXPECT_FALSE(areas[i].second.expanded(1.99f).intersects(areas[j].second))
                    << areas[i].first << " " << areas[i].second.toString() << " and " << areas[j].first << " "
                    << areas[j].second.toString() << " touch or overlap";
    }
}

// The outline was stroked at the theme's radius over a card with its own, so a second corner showed.
TEST(MacroFaceEditor, OneOutlineFollowsTheMacroCardsCornersInEveryTheme) {
    for (const auto& theme : synth::test::theme_sweep::sweepThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel look;
        look.applyTheme(theme);
        FaceRig rig(true);
        rig.editor.setLookAndFeel(&look);
        auto* open = rig.open();
        ASSERT_NE(open, nullptr);
        const auto card = rig.card()->getLocalBounds();
        const float radius = synth::ui::kMacroCardCornerRadius;
        oncard_test::expectOneOutline(*open, oncard_test::roundedPath(card.toFloat().reduced(3.0f), radius - 1.5f),
                                      oncard_test::roundedPath(card.toFloat().expanded(0.5f), radius + 0.5f),
                                      card); // half a px of anti-alias
        auto& macroCard = *rig.card();
        rig.editor.getMacros().find(rig.macroId)->colour = juce::Colours::blue;
        const auto blue = oncard_test::cardUnderOverlay(macroCard, *open);
        rig.editor.getMacros().find(rig.macroId)->colour = juce::Colours::lime;
        const auto lime = oncard_test::cardUnderOverlay(macroCard, *open);
        oncard_test::expectNoRimShows(blue, lime,
                                      oncard_test::roundedPath(card.toFloat().reduced(3.0f), radius - 2.0f));
        rig.editor.setLookAndFeel(nullptr);
    }
}
