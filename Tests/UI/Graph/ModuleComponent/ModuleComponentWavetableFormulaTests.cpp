// The Wavetable card's ways to a wave of one's own: the pencil on the wave, a double-click on it and the Table menu's
// last row open one box, and using a formula or a drawing is one undo step the card follows both ways.
#include "../../../SoundBrowser/LongFormula.h"
#include "../../../TestWait.h"
#include "../CardBody/CardCanvas.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "UI/Graph/ModuleComponent/WavetableTable/WavetableTableBox.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/WavetableDisplayComponent.h"

using namespace cardbody_test;
using synth::ui::FormulaPanel;
using synth::ui::WavetableTableBox;

namespace {

struct WavetableCard {
    CardCanvas canvas;
    NodeID id;
    WavetableOscillatorModule* module = nullptr;
    WavetableTableBox* box = nullptr;
    std::unique_ptr<juce::Component> opened;

    WavetableCard() {
        id = canvas.add(synth::AIStateMapper::createModule("Wavetable"), 0, 0);
        canvas.editor.updateComponents();
        module = dynamic_cast<WavetableOscillatorModule*>(canvas.processor(id));
        for (auto* child : canvas.card(id)->getChildren())
            if (auto* table = dynamic_cast<WavetableTableBox*>(child))
                box = table;
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> c,
                                                                 juce::Rectangle<int>) {
            opened = std::move(c);
            return nullptr;
        };
        canvas.undo.clearUndoHistory();
    }
    ~WavetableCard() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }

    FormulaPanel* open() {
        opened.reset();
        box->openFormulaBox();
        return dynamic_cast<FormulaPanel*>(opened.get());
    }
    juce::AudioParameterChoice& table() {
        return *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, "table"));
    }
    void tickDisplay(double ms) {
        dynamic_cast<WavetableDisplayComponent*>(canvas.card(id)->findChildWithID("wavetableDisplay"))->tick(ms);
    }
    bool shows(const juce::String& text) {
        for (auto* child : canvas.card(id)->getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->getText() == text)
                return true;
        return false;
    }
};

} // namespace

TEST(WavetableFormulaCard, TheMenuEndsInDrawYourOwnAndEveryChoiceStillPicksItsOwnTable) {
    WavetableCard c;
    ASSERT_NE(c.box, nullptr);
    juce::StringArray names;
    const auto menu = c.box->popupMenuForShowing();
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        names.add(it.getItem().isSeparator ? "-" : it.getItem().text);
    juce::StringArray expected = c.table().choices;
    expected.addArray({"-", "Draw your own..."});
    EXPECT_EQ(names, expected);

    EXPECT_EQ(c.box->getNumItems(), c.table().choices.size()) << "drawing is no item of the combo";
    for (int i = 0; i < c.box->getNumItems(); ++i) {
        c.box->setSelectedId(c.box->getItemId(i), juce::sendNotificationSync);
        EXPECT_EQ(c.table().getIndex(), i);
    }
}

TEST(WavetableFormulaCard, UseIsOneUndoStepTheCardFollowsBothWays) {
    WavetableCard c;
    c.tickDisplay(0.0);
    auto* box = c.open();
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getUseButton().getButtonText(), "Use as wavetable");
    box->setText("sin(3*pi*x");
    box->use();
    EXPECT_FALSE(c.canvas.undo.canUndo()) << "a mistake changes nothing";
    EXPECT_EQ(c.table().getIndex(), 0);

    box->setText("sin(3*pi*x)*x");
    box->use();
    EXPECT_EQ(c.module->getFormulaText(), "sin(3*pi*x)*x");
    EXPECT_EQ(c.table().getIndex(), WavetableOscillatorModule::kLoadedTableChoice);
    EXPECT_EQ(c.box->getText(), "Formula");
    EXPECT_TRUE(c.shows("sin(3*pi*x)*x"));
    c.tickDisplay(100.0);

    c.canvas.undo.undo();
    EXPECT_FALSE(c.canvas.undo.canUndo()) << "one step";
    EXPECT_TRUE(c.module->getFormulaText().isEmpty());
    EXPECT_EQ(c.table().getIndex(), 0);
    c.tickDisplay(200.0);
    EXPECT_TRUE(c.shows("(built-in table)"));
    EXPECT_EQ(c.box->getItemText(WavetableOscillatorModule::kLoadedTableChoice), "Loaded File");

    c.canvas.undo.redo();
    EXPECT_EQ(c.module->getFormulaText(), "sin(3*pi*x)*x");
    EXPECT_EQ(c.table().getIndex(), WavetableOscillatorModule::kLoadedTableChoice);
    c.tickDisplay(300.0);
    EXPECT_TRUE(c.shows("sin(3*pi*x)*x"));
}

TEST(WavetableFormulaCard, ASecondFormulaIsItsOwnStepAndTheBoxOpensOnTheOnePlaying) {
    WavetableCard c;
    c.open()->setText("x");
    dynamic_cast<FormulaPanel*>(c.opened.get())->use();
    auto* box = c.open();
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->getField().getFormula(), "x");
    box->setText("x^3");
    box->use();
    c.canvas.undo.undo();
    EXPECT_EQ(c.module->getFormulaText(), "x");
    EXPECT_EQ(c.table().getIndex(), WavetableOscillatorModule::kLoadedTableChoice);
    EXPECT_EQ(c.open()->getField().getText(), "x") << "the box follows the undo, not the last use";
}

// The card has room for a name, not for thousands of characters: it shows how the formula starts, the box all of it.
TEST(WavetableFormulaCard, ALongFormulaIsShortenedOnTheCardAndWholeInTheBox) {
    WavetableCard c;
    const auto text = synth::test::longFormula(5000);
    auto* panel = c.open();
    ASSERT_NE(panel, nullptr);
    panel->setText(text);
    panel->use();
    EXPECT_EQ(c.module->getFormulaText(), text);
    EXPECT_TRUE(c.shows(synth::ui::shortFormula(text, 60)));
    for (auto* child : c.canvas.card(c.id)->getChildren())
        if (auto* tip = dynamic_cast<juce::SettableTooltipClient*>(child))
            EXPECT_LT(tip->getTooltip().length(), 300);
    c.module->finishBackgroundWork();
    c.tickDisplay(0.0);
    auto* display = dynamic_cast<WavetableDisplayComponent*>(c.canvas.card(c.id)->findChildWithID("wavetableDisplay"));
    EXPECT_EQ(display->getCaption(), synth::ui::shortFormula(text, 24) + "  1/1");
    EXPECT_EQ(c.open()->getField().getFormula(), text);

    ASSERT_TRUE(c.canvas.undo.undo());
    EXPECT_TRUE(c.module->getFormulaText().isEmpty());
    ASSERT_TRUE(c.canvas.undo.redo());
    EXPECT_EQ(c.module->getFormulaText(), text);
}

// A structural undo restores the module from a snapshot, a different path from the formula's own step.
TEST(WavetableFormulaCard, AFormulaSurvivesAStructuralUndoOfAnotherEdit) {
    WavetableCard c;
    c.open()->setText("x");
    dynamic_cast<FormulaPanel*>(c.opened.get())->use();
    auto& graph = c.canvas.engine.getGraph();
    c.canvas.undo.recordStructuralChange(graph, [&] { graph.removeNode(c.id); });
    c.canvas.undo.undo();
    auto* restored = dynamic_cast<WavetableOscillatorModule*>(c.canvas.processor(c.id));
    for (auto* node : graph.getNodes())
        if (auto* w = dynamic_cast<WavetableOscillatorModule*>(node->getProcessor()))
            restored = w;
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->getFormulaText(), "x");
    EXPECT_EQ(restored->getNumFrames(), 1);
}

TEST(WavetableFormulaCard, ThePencilAndADoubleClickOnTheWaveOpenTheSameBox) {
    WavetableCard c;
    auto* display = dynamic_cast<WavetableDisplayComponent*>(c.canvas.card(c.id)->findChildWithID("wavetableDisplay"));
    ASSERT_NE(display, nullptr);
    auto& pencil = display->getPencil();
    EXPECT_TRUE(pencil.isVisible());
    EXPECT_TRUE(pencil.getWantsKeyboardFocus());
    EXPECT_TRUE(display->getLocalBounds().contains(pencil.getBounds()));
    pencil.onClick();
    EXPECT_NE(dynamic_cast<FormulaPanel*>(c.opened.get()), nullptr);

    c.opened.reset();
    auto& card = *c.canvas.card(c.id);
    const auto at = display->getBounds().getCentre().toFloat();
    card.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                                           juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &card, &card,
                                           juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 2, false));
    synth::test::flushMessageQueue();
    EXPECT_NE(dynamic_cast<FormulaPanel*>(c.opened.get()), nullptr);
}

TEST(WavetableFormulaCard, ADrawingOnTheBuiltInTableIsOneUndoStepAndTheCardNamesIt) {
    WavetableCard c;
    auto* box = c.open();
    ASSERT_NE(box, nullptr);
    synth::LfoCustomWave dip;
    dip.points = {{0, 1, 0}, {0.5f, 0, 0}, {1, 1, 0}};
    box->getPicture().commitDrawnCurve(dip);
    EXPECT_EQ(box->getField().getFormula(), "2*abs(x)-1");
    box->use();
    ASSERT_NE(c.module->getDrawnTable(), nullptr);
    EXPECT_EQ(c.box->getText(), "Drawn");
    EXPECT_EQ(c.table().getIndex(), WavetableOscillatorModule::kLoadedTableChoice);
    ASSERT_TRUE(c.canvas.undo.undo());
    EXPECT_FALSE(c.canvas.undo.canUndo()) << "one step";
    EXPECT_EQ(c.module->getDrawnTable(), nullptr);
    EXPECT_EQ(c.table().getIndex(), 0);
    ASSERT_TRUE(c.canvas.undo.redo());
    ASSERT_NE(c.module->getDrawnTable(), nullptr);
    c.tickDisplay(100.0);
    EXPECT_EQ(c.box->getText(), "Drawn");
}
