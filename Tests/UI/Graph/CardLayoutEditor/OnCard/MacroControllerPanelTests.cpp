// MacroControllerPanelTests.cpp -- a Macros controller's settings opened in one step, on a Macros card and on a folded
// macro's face: the right-click item (from the control and from its Uni / Bi chip), the card editor key, the fields the
// panel shows and leaves out, one undo step per change, and where the keys go when it closes.
// docs/layout/macro-controller-settings.md.

#include "../../../Layout/NativeWindowTestGuard.h"
#include "../../../Layout/PopupTestCleanup.h"
#include "../../../Layout/PressProbe.h"
#include "../../CardBody/CardBodyTestHelpers.h"
#include "MacroFace.h"
#include "Modules/MacroControlModule.h"
#include "Modules/OscillatorModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "TestMode/TestModeInput.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/CardBody/CardItemKey.h"
#include "UI/Graph/CardBody/DefaultCardLayouts.h"
#include "UI/Graph/CardBody/MacroIndex.h"
#include "UI/Graph/CardBody/PolarityChip.h"
#include "UI/Graph/CardBody/PolarityMenuItem.h"
#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroControllerPanel.h"
#include "UI/Graph/CardLayoutEditor/OnCard/ControllerPanel/MacroPanelWiring.h"
#include "UI/Graph/CardLayoutEditor/OnCard/OnCardCells.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/ModuleViews/ModCurve/ModCurveBox.h"

using namespace cardbody_test;
using synth::CardWidget;
using synth::ui::CardLayoutControlPanel;
using synth::ui::kEditControllerMenuItem;

namespace {

synth::CardLayout macrosPreset(const juce::String& name) {
    for (const auto& [preset, layout] : synth::DefaultCardLayouts::builtIn().find("Macros")->presets)
        if (preset == name)
            return layout;
    ADD_FAILURE() << "no Macros preset " << name;
    return {};
}

// A Macros card, optionally shown on a folded macro's face too; the popover it opens is caught instead of shown.
struct ControllerRig {
    synth::test::IgnoreWindowOrder ignoreWindowOrder;
    CardCanvas canvas;
    std::unique_ptr<juce::Component> popup;
    juce::Component holder; // stands in for the call-out box
    NodeID id;
    MacroControlModule* module = nullptr;
    juce::String macroId;

    explicit ControllerRig(const char* preset = "Grid") {
        auto macros = std::make_unique<MacroControlModule>();
        module = macros.get();
        id = canvas.add(std::move(macros), 400, 300, macrosPreset(preset));
        canvas.editor.updateComponents();
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                                 juce::Rectangle<int>) -> juce::CallOutBox* {
            popup = std::move(content);
            holder.addAndMakeVisible(*popup);
            return nullptr;
        };
    }
    ~ControllerRig() {
        synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
        popup.reset();
    }

    void showOnFoldedMacro(CardWidget widget = CardWidget::Auto) {
        const auto other = canvas.add(std::make_unique<OscillatorModule>(), 1100, 300);
        canvas.editor.updateComponents();
        canvas.editor.selectModule(id, /*additive=*/false);
        canvas.editor.selectModule(other, /*additive=*/true);
        auto& controller = canvas.editor.getMacroController();
        macroId = controller.groupSelectionIntoMacro();
        synth::MacroFace face;
        synth::CardSection section;
        section.id = "main";
        for (const char* param : {"macro1", "macro2"}) {
            synth::CardParamItem knob;
            knob.paramId = param;
            knob.widget = widget;
            knob.node = canvas.engine.getGraph().getNodeForId(id)->properties["uuid"].toString();
            section.items.emplace_back(knob);
        }
        face.layout.sections = {section};
        controller.setMacroFace(macroId, face);
        controller.setMacroCollapsed(macroId, true);
    }

    ModuleComponent& card() { return *canvas.card(id); }
    MacroCardComponent* face() { return canvas.editor.getMacroController().getMacroCard(macroId); }
    synth::CardBody* body() { return macroId.isEmpty() ? card().getCardBody() : face()->getCardBody(); }
    const synth::CardBodyItem* item(const juce::String& paramId) {
        for (const auto& i : body()->getPlan().items)
            if (i.param != nullptr && i.param->paramID == paramId)
                return &i;
        return nullptr;
    }
    juce::Component* control(const juce::String& paramId) { return item(paramId)->widget; }
    CardLayoutControlPanel* panel() { return dynamic_cast<CardLayoutControlPanel*>(popup.get()); }

    // A folded face hears a press through its window only, so its menu needs one. False where none can be made.
    bool showWindow() {
        if (nativeWindowsAbortHere())
            return false;
        canvas.editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        canvas.editor.setVisible(true);
        return true;
    }

    // A right press on the control, through the handlers a click reaches.
    juce::PopupMenu menuOf(juce::Component& target) {
        if (macroId.isEmpty())
            return rightClickOnCard(card(), target);
        juce::PopupMenu captured;
        face()->setShowContextMenuHookForTest([&](juce::PopupMenu& menu) { captured = menu; });
        juce::String error;
        EXPECT_TRUE(synth::testmode::click(target, synth::testmode::centreOf(target), synth::testmode::Button::right, 1,
                                           {}, error))
            << error;
        face()->setShowContextMenuHookForTest(nullptr);
        return captured;
    }

    CardLayoutControlPanel* open(const juce::String& paramId) {
        popup.reset();
        const auto controller = synth::ui::macroControllerAt(canvas.editor, control(paramId));
        if (!controller.has_value() || !synth::ui::openMacroControllerPanel(canvas.editor, *controller))
            return nullptr;
        return panel();
    }

    void undo() {
        ASSERT_TRUE(canvas.undo.undo());
        body()->pollMacros(); // what the card's own tick does
        if (auto* p = panel())
            p->appUndoneOrRedone(); // what the box passes on when the app runs undo
    }
};

juce::String firstItem(const juce::PopupMenu& menu) {
    juce::PopupMenu::MenuItemIterator it(menu);
    return it.next() ? it.getItem().text : juce::String();
}

void choose(CardLayoutControlPanel& panel, CardWidget widget) {
    const auto kinds = synth::ui::widgetKinds(panel.getOptions().widgetChoices);
    const auto at = std::find(kinds.begin(), kinds.end(), synth::ui::widgetKindOf(widget));
    ASSERT_NE(at, kinds.end());
    panel.getShowAsForTest()->setSelectedIndex((int)(at - kinds.begin()), juce::sendNotificationSync);
}

void rename(CardLayoutControlPanel& panel, const juce::String& name) {
    panel.getNameEditorForTest().setText(name, false);
    panel.commitNameForTest();
}

} // namespace

TEST(MacroControllerPanel, TheRightClickItemComesFirstAndOpensTheSettingsNameFirst) {
    ControllerRig rig;
    ShortcutManager shortcuts;
    rig.canvas.editor.getCardKeyboard().setShortcutManager(&shortcuts);
    const auto menu = rig.menuOf(*rig.control("macro1"));
    ASSERT_EQ(firstItem(menu), kEditControllerMenuItem);
    const auto* item = menuItem(menu, kEditControllerMenuItem);
    EXPECT_EQ(item->shortcutKeyDescription, shortcuts.getBinding("cardOpenEditor").getTextDescriptionWithIcons());
    EXPECT_NE(menuItem(menu, synth::kBipolarMenuItem), nullptr) << "the quick items stay";
    item->action();
    rig.canvas.editor.getCardKeyboard().setShortcutManager(nullptr);

    auto* panel = rig.panel();
    ASSERT_NE(panel, nullptr);
    ASSERT_TRUE(panel->getOptions().macroKnob.has_value());
    EXPECT_EQ(panel->getOptions().macroKnob->index, 0);
    EXPECT_TRUE(panel->isMacroRowsShownForTest());
    EXPECT_NE(panel->getCurveBoxForTest(), nullptr);
    EXPECT_FALSE(panel->isSizeRowShownForTest());
    EXPECT_FALSE(panel->isDirectionRowShownForTest());
    EXPECT_FALSE(panel->isFaderSizeRowShownForTest());
    EXPECT_FALSE(panel->isRangeRowShownForTest());
    EXPECT_FALSE(panel->isLabelRowShownForTest());
    EXPECT_FALSE(panel->isAxisRowShownForTest()) << "only a pad has two controllers";
    EXPECT_FALSE(panel->getHideButtonForTest().isVisible());
    EXPECT_LT(panel->getNameEditorForTest().getY(), panel->getPolarityForTest()->getY());
    EXPECT_LT(panel->getPolarityForTest()->getY(), panel->getShowAsForTest()->getY());
    EXPECT_LT(panel->getShowAsForTest()->getY(), panel->getCurveBoxForTest()->getY());
    EXPECT_LE(panel->getCurveBoxForTest()->getBottom(), panel->getHeight()) << "nothing is cut off";
}

TEST(MacroControllerPanel, NameLookPolarityAndCurveAreOneUndoStepEachWithThePanelOpen) {
    ControllerRig rig;
    auto* panel = rig.open("macro1");
    ASSERT_NE(panel, nullptr);
    const auto curveBefore = rig.module->getMacroCurve(0);

    rename(*panel, "Growl");
    EXPECT_EQ(rig.item("macro1")->captionText(), "Growl") << "the card follows at once";
    EXPECT_EQ(rig.module->getOutputPortLabel(0), "Growl") << "so does the output jack";
    EXPECT_EQ(panel->getTitle(), "Growl settings");
    panel->getPolarityForTest()->setSelectedIndex(1, juce::sendNotificationSync);
    EXPECT_TRUE(rig.module->isBipolar(0));
    choose(*panel, CardWidget::FaderV);
    EXPECT_EQ(rig.item("macro1")->widget, rig.control("macro1"));
    EXPECT_EQ(panel->getOptions().widget, CardWidget::FaderV);
    panel->getCurveBoxForTest()->presetChip(1).onClick();
    EXPECT_FALSE(rig.module->getMacroCurve(0) == curveBefore);
    EXPECT_TRUE(menuItem(rig.menuOf(*rig.control("macro1")), "Automate 'Growl'") != nullptr ||
                menuItem(rig.menuOf(*rig.control("macro1")), "Automate 'Growl'...") != nullptr)
        << "the menu says the name the user gave";

    rig.undo();
    EXPECT_TRUE(rig.module->getMacroCurve(0) == curveBefore);
    EXPECT_EQ(panel->getOptions().widget, CardWidget::FaderV) << "one step at a time";
    rig.undo();
    EXPECT_NE(panel->getOptions().widget, CardWidget::FaderV) << "the open panel follows the undo";
    EXPECT_TRUE(rig.module->isBipolar(0));
    rig.undo();
    EXPECT_FALSE(rig.module->isBipolar(0));
    EXPECT_EQ(rig.module->getMacroName(0), "Growl");
    rig.undo();
    EXPECT_NE(rig.module->getMacroName(0), "Growl");
    EXPECT_NE(rig.item("macro1")->captionText(), "Growl");
    EXPECT_EQ(panel->getNameEditorForTest().getText(), rig.module->getMacroName(0));
}

TEST(MacroControllerPanel, AChangedLookOverlapsNoNeighbourAndIsOneUndoStep) {
    for (const char* preset : {"Grid", "Faders", "Row"}) {
        SCOPED_TRACE(preset);
        ControllerRig rig(preset);
        auto* panel = rig.open("macro2");
        ASSERT_NE(panel, nullptr);
        const auto was = panel->getOptions().widget;
        const auto home = rig.control("macro2")->getBounds();
        for (const auto look : {CardWidget::FaderV, CardWidget::Button, CardWidget::Knob}) {
            choose(*panel, look);
            const auto cells = synth::ui::collectCells(synth::ui::OnCardSurface(&rig.card()));
            for (size_t a = 0; a < cells.size(); ++a)
                for (size_t b = a + 1; b < cells.size(); ++b)
                    EXPECT_FALSE(cells[a].rect.intersects(cells[b].rect))
                        << cells[a].key << " covers " << cells[b].key << " as " << (int)look;
        }
        while (panel->getOptions().widget != was || rig.control("macro2")->getBounds() != home) {
            ASSERT_TRUE(rig.canvas.undo.undo()) << "undo never gave the first look back";
            panel->appUndoneOrRedone();
        }
    }
}

TEST(MacroControllerPanel, ANameStillBeingTypedIsWrittenWhenThePanelGoesAway) {
    ControllerRig rig;
    auto* panel = rig.open("macro1");
    ASSERT_NE(panel, nullptr);
    panel->getNameEditorForTest().setText("Drive", false);
    rig.holder.removeChildComponent(panel); // a press beside the call-out takes it down
    EXPECT_EQ(rig.module->getMacroName(0), "Drive");
}

TEST(MacroControllerPanel, APadsAxisSwitchPicksWhichControllerIsEdited) {
    ControllerRig rig("XY");
    auto* panel = rig.open("macro1");
    ASSERT_NE(panel, nullptr);
    ASSERT_TRUE(panel->isAxisRowShownForTest());
    ASSERT_TRUE(panel->getOptions().yParamId.has_value());
    const int y = synth::macroIndexOf(*panel->getOptions().yParamId);
    ASSERT_GT(y, 0);
    const auto yName = rig.module->getMacroName(y);

    panel->getNameEditorForTest().setText("Tone", false); // not committed yet
    panel->getAxisForTest()->setSelectedIndex(1, juce::sendNotificationSync);
    EXPECT_EQ(rig.module->getMacroName(0), "Tone") << "the typed name lands on the axis it was typed for";
    EXPECT_EQ(rig.module->getMacroName(y), yName);
    EXPECT_EQ(panel->getNameEditorForTest().getText(), yName);

    rename(*panel, "Air");
    panel->getPolarityForTest()->setSelectedIndex(1, juce::sendNotificationSync);
    panel->getCurveBoxForTest()->presetChip(1).onClick();
    EXPECT_EQ(rig.module->getMacroName(y), "Air");
    EXPECT_TRUE(rig.module->isBipolar(y));
    EXPECT_FALSE(rig.module->isBipolar(0));
    EXPECT_FALSE(rig.module->getMacroCurve(y).isLinear());
    EXPECT_TRUE(rig.module->getMacroCurve(0).isLinear());

    choose(*panel, CardWidget::Knob);
    EXPECT_FALSE(panel->isAxisRowShownForTest()) << "a knob has one controller";
    EXPECT_EQ(panel->getNameEditorForTest().getText(), "Tone") << "and it is the X one";
}

// Regression test for FRO1858: a right press on the Uni / Bi chip flipped the polarity and opened no menu.
TEST(MacroControllerPanel, ARightPressOnTheChipOpensItsControlsMenuAndFlipsNothing) {
    ControllerRig rig;
    auto* chip = synth::PolarityChip::of(*rig.control("macro1"), 0);
    ASSERT_NE(chip, nullptr);
    EXPECT_EQ(firstItem(rig.menuOf(*chip)), kEditControllerMenuItem);
    EXPECT_FALSE(rig.module->isBipolar(0));

    ControllerRig xy("XY");
    auto* pad = xy.control("macro1");
    const int y = synth::macroIndexOf(*xy.open("macro1")->getOptions().yParamId);
    auto* yChip = synth::PolarityChip::of(*pad, y);
    ASSERT_NE(yChip, nullptr);
    const auto menu = xy.menuOf(*yChip);
    ASSERT_EQ(firstItem(menu), kEditControllerMenuItem);
    EXPECT_FALSE(xy.module->isBipolar(y));
    menuItem(menu, kEditControllerMenuItem)->action();
    ASSERT_NE(xy.panel(), nullptr);
    EXPECT_EQ(xy.panel()->getOptions().editsYAxis, std::optional<bool>(true)) << "the Y chip opens on Y";

    ControllerRig folded;
    folded.showOnFoldedMacro();
    if (!folded.showWindow())
        GTEST_SKIP() << "no native window in this environment";
    auto* faceChip = synth::PolarityChip::of(*folded.control("macro1"), 0);
    ASSERT_NE(faceChip, nullptr);
    EXPECT_EQ(firstItem(folded.menuOf(*faceChip)), kEditControllerMenuItem);
    EXPECT_FALSE(folded.module->isBipolar(0));
}

// Regression test for FRO1858: a chip outlived its card and kept calling the card's freed mouse listener.
TEST(MacroControllerPanel, TheChipsGoWithTheControlsTheySitOn) {
    ControllerRig rig;
    rig.showOnFoldedMacro();
    juce::Component::SafePointer<juce::Component> onCard, onFace;
    onFace = synth::PolarityChip::of(*rig.control("macro1"), 0);
    const auto& plan = rig.card().getCardBody()->getPlan();
    onCard = synth::PolarityChip::of(*plan.items[(size_t)plan.findParam("macro1")].widget, 0);
    ASSERT_TRUE(onFace != nullptr && onCard != nullptr);
    rig.canvas.engine.getGraph().removeNode(rig.id);
    rig.canvas.editor.updateComponents();
    EXPECT_EQ(onCard.getComponent(), nullptr);
    EXPECT_EQ(onFace.getComponent(), nullptr);
}

TEST(MacroControllerPanel, EscapeInsideThePopoverIsLeftToThePopover) {
    ControllerRig rig;
    auto* panel = rig.open("macro1");
    ASSERT_NE(panel, nullptr);
    juce::Component parent;
    parent.setSize(1200, 900);
    juce::CallOutBox box(*panel, {500, 400, 40, 40}, &parent);
    EXPECT_FALSE(panel->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))) << "the box gives the keys back";
    EXPECT_NE(rig.panel(), nullptr);
}

TEST(MacroControllerPanel, OnAFoldedMacroTheNameChangesEverywhereAndTheLookOnlyThere) {
    ControllerRig rig;
    rig.showOnFoldedMacro();
    ASSERT_TRUE(rig.face() != nullptr && rig.face()->isShowingFace());
    if (rig.showWindow()) {
        const auto menu = rig.menuOf(*rig.control("macro1"));
        ASSERT_EQ(firstItem(menu), kEditControllerMenuItem);
        menuItem(menu, kEditControllerMenuItem)->action();
    } else {
        rig.open("macro1");
    }
    auto* panel = rig.panel();
    ASSERT_NE(panel, nullptr);

    const auto cardWidget = [&rig] {
        const auto& plan = rig.card().getCardBody()->getPlan();
        return plan.items[(size_t)plan.findParam("macro1")].widget;
    };
    auto* knobOnCard = cardWidget();
    rename(*panel, "Growl");
    EXPECT_EQ(rig.item("macro1")->captionText(), "Growl");
    EXPECT_EQ(rig.module->getMacroName(0), "Growl");
    panel->getPolarityForTest()->setSelectedIndex(1, juce::sendNotificationSync);
    EXPECT_TRUE(rig.module->isBipolar(0));
    choose(*panel, CardWidget::FaderV);
    EXPECT_EQ(panel->getOptions().widget, CardWidget::FaderV);
    EXPECT_EQ(cardWidget(), knobOnCard) << "the Macros card keeps its own look";

    rig.undo();
    EXPECT_NE(panel->getOptions().widget, CardWidget::FaderV);
    rig.undo();
    EXPECT_FALSE(rig.module->isBipolar(0));
    rig.undo();
    EXPECT_NE(rig.module->getMacroName(0), "Growl");
    EXPECT_NE(rig.item("macro1")->captionText(), "Growl");
}

TEST(MacroControllerPanel, TheEditorKeyOpensAFocusedControllerAndElsewhereTheCardsOwnEditor) {
    ControllerRig rig;
    auto& keys = rig.canvas.editor.getCardKeyboard();
    EXPECT_TRUE(keys.canOpenCardEditor(rig.control("macro3")));
    EXPECT_TRUE(keys.openCardEditor(rig.control("macro3")));
    ASSERT_NE(rig.panel(), nullptr);
    EXPECT_EQ(rig.panel()->getOptions().macroKnob->index, 2);
    juce::TextEditor typing;
    rig.card().addAndMakeVisible(typing);
    EXPECT_FALSE(keys.canOpenCardEditor(&typing)) << "a text field keeps the letter";
    rig.card().removeChildComponent(&typing);

    ControllerRig folded;
    folded.showOnFoldedMacro();
    auto& foldedKeys = folded.canvas.editor.getCardKeyboard();
    EXPECT_TRUE(foldedKeys.openCardEditor(folded.control("macro2")));
    ASSERT_NE(folded.panel(), nullptr);
    EXPECT_EQ(folded.panel()->getOptions().macroKnob->index, 1);
    EXPECT_FALSE(synth::ui::macroControllerAt(folded.canvas.editor, folded.face()).has_value())
        << "the card itself is no controller, so the key still opens Edit Layout there";
}

TEST(MacroControllerPanel, TheNameIsTheFirstStopAndEscapeGivesTheKeysToTheControlNowOnTheCard) {
    ControllerRig rig;
    if (!rig.showWindow())
        GTEST_SKIP() << "no native window in this environment";
    auto* panel = rig.open("macro1");
    ASSERT_NE(panel, nullptr);
    std::vector<juce::Component*> stops;
    if (auto traverser = panel->createKeyboardFocusTraverser())
        for (auto* stop : traverser->getAllComponents(panel))
            if (stop->getWantsKeyboardFocus() && stop->isVisible() && !stop->getBounds().isEmpty())
                stops.push_back(stop);
    ASSERT_FALSE(stops.empty());
    EXPECT_EQ(stops.front(), &panel->getNameEditorForTest());

    auto* before = rig.control("macro1");
    choose(*panel, CardWidget::FaderV);
    ASSERT_NE(rig.control("macro1"), before) << "the look rebuilt the control";
    EXPECT_TRUE(panel->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(panel->isVisible());
    auto* now = rig.control("macro1");
    const auto holdsKeys = [now] {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        return focused == now || now->isParentOf(focused);
    };
    const bool given = holdsKeys();
    if (!given) {
        now->grabKeyboardFocus();
        if (!holdsKeys())
            GTEST_SKIP() << "no window manager on this display to give the window keyboard focus";
    }
    EXPECT_TRUE(given);
}

// The panel is placed while it still grows: the window must fit the whole panel, not its first 40% frame.
TEST(MacroControllerPanel, PlacingTheBoxWhileThePanelGrowsKeepsRoomForAllOfIt) {
    juce::Component parent;
    parent.setSize(1200, 900);
    juce::Component content;
    content.setSize(268, 474);
    const juce::Rectangle<int> control(500, 400, 40, 40);
    // As the popover's own box does: the motion's scale does not place the window again.
    struct Box final : juce::CallOutBox {
        using juce::CallOutBox::CallOutBox;
        void childBoundsChanged(juce::Component*) override {}
    };
    Box box(content, control, &parent);
    const auto full = box.getBounds();
    const auto small = juce::AffineTransform::scale(0.4f, 0.4f, 10.0f, 200.0f);
    content.setTransform(small);
    synth::ui::placePanelBox(box, std::nullopt, control);
    EXPECT_EQ(box.getWidth(), full.getWidth());
    EXPECT_EQ(box.getHeight(), full.getHeight());
    EXPECT_EQ(content.getTransform(), small) << "the motion goes on from where it was";
}

TEST(MacroControllerPanel, AControllerThatIsGoneClosesThePanel) {
    ControllerRig rig;
    auto* panel = rig.open("macro1");
    ASSERT_NE(panel, nullptr);
    rig.canvas.editor.deleteModule(&rig.card());
    panel->appUndoneOrRedone();
    EXPECT_FALSE(panel->isVisible());
}
