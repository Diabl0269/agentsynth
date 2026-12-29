// The "Draw or type" box, small: what it says while empty, on a mistake and on a formula that reads, a drawing and its
// formula following each other, corners, its pens, keys and Tab order, undo, the Examples menu and Save.
#include "../../../../TestWait.h"
#include "../../../../UniqueTempDir.h"
#include "../../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/ShapeEditor/Formula/SketchHistory.h"
#include "UI/ModuleViews/ShapeEditor/ShapeSavePrompts.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using synth::LfoCustomWave;
using synth::shapes::ShapeKind;
using synth::shapes::ShapeLibrary;

namespace {

struct Box {
    explicit Box(FormulaTarget target = FormulaTarget::Lane, const juce::String& text = {})
        : panel(setup(target, text)) {}
    FormulaSetup setup(FormulaTarget target, const juce::String& text) {
        FormulaSetup made;
        made.target = target;
        made.sketch = typedSketch(text);
        made.onUse = [this](const wavetable::TableSketch& sketch) { used.push_back(sketch); };
        return made;
    }
    // Declared before the panel, which reads the sketch as it is built.
    std::vector<wavetable::TableSketch> used;
    FormulaPanel panel;

    LfoCustomWave pictured() { return waveFromCurveModel(panel.getPicture().getModel()); }
    /** The picture's height, -1 to 1, at `x` in -1 to 1. */
    float heightAt(double x) { return 2.0f * pictured().evaluate((float)((x + 1.0) / 2.0)) - 1.0f; }
    void draw(std::vector<LfoCustomWave::Point> points) {
        LfoCustomWave wave;
        wave.points = std::move(points);
        auto& picture = panel.getPicture();
        picture.commitDrawnCurve(wave);
    }
    bool press(juce::juce_wchar letter) {
        return panel.getPicture().keyPressed(juce::KeyPress(letter, {}, letter)) ||
               panel.keyPressed(juce::KeyPress(letter, {}, letter));
    }
};

} // namespace

TEST(FormulaPanel, EmptyItSaysHowToStartDrawsAFlatLineAndOffersNeitherSaveNorUse) {
    Box box;
    EXPECT_EQ(box.panel.getHint(), "Draw on the picture, or type a formula");
    EXPECT_FALSE(box.panel.showsMistake());
    EXPECT_FALSE(box.panel.getSaveButton().isEnabled());
    EXPECT_FALSE(box.panel.getUseButton().isEnabled());
    EXPECT_TRUE(box.panel.getExamplesButton().isEnabled());
    for (const double x : {-1.0, -0.3, 0.4, 0.99})
        EXPECT_NEAR(box.heightAt(x), 0.0f, 1e-6f);
    box.panel.use();
    EXPECT_TRUE(box.used.empty());
}

TEST(FormulaPanel, AFormulaIsPicturedAsItIsTypedAndReturnUsesIt) {
    Box box;
    box.panel.setText("x*0.5");
    EXPECT_EQ(box.panel.getHint(), "x runs from -1 to 1 across the shape");
    EXPECT_NEAR(box.heightAt(-1.0), -0.5f, 0.01f);
    EXPECT_NEAR(box.heightAt(0.0), 0.0f, 0.01f);
    EXPECT_NEAR(box.heightAt(0.999), 0.5f, 0.01f);
    EXPECT_TRUE(box.panel.getUseButton().isEnabled());
    box.panel.setText("sin(3*pi*x)*0.5");
    EXPECT_TRUE(box.panel.getPicture().getSelectedIndices().empty()) << "typing picks no point";
    box.panel.setText("x*0.5");
    box.panel.getField().onReturnKey();
    ASSERT_EQ(box.used.size(), 1u);
    EXPECT_EQ(box.used[0].shape().getText(), "x*0.5");
    EXPECT_FALSE(box.used[0].shape().isDrawn()) << "a typed formula is used as typed";
    EXPECT_TRUE(box.panel.keyPressed(juce::KeyPress(juce::KeyPress::returnKey))) << "Return from any control";
    EXPECT_EQ(box.used.size(), 2u);
}

TEST(FormulaPanel, AMistakeKeepsTheLastGoodPictureSaysWhyAndTurnsUseOff) {
    Box box;
    box.panel.setText("sin(3*pi*x)");
    const auto good = box.pictured();
    box.panel.setText("sin(3*pi*x");
    EXPECT_TRUE(box.panel.showsMistake());
    EXPECT_EQ(box.panel.getHint(), "A bracket is still open");
    EXPECT_EQ(box.panel.getField().getDescription(), "A bracket is still open") << "a screen reader finds it too";
    EXPECT_TRUE(box.pictured() == good);
    EXPECT_FALSE(box.panel.getUseButton().isEnabled());
    EXPECT_FALSE(box.panel.getSaveButton().isEnabled());
    box.panel.getField().onReturnKey();
    EXPECT_TRUE(box.used.empty()) << "nothing changes on a mistake";
}

TEST(FormulaPanel, WIsForWavetablesOnly) {
    Box lane;
    lane.panel.setText("x*w");
    EXPECT_TRUE(lane.panel.showsMistake());

    Box table(FormulaTarget::Wavetable);
    table.panel.setText("x*w");
    EXPECT_TRUE(table.panel.showsMistake()) << "a shape without a table has no w";
}

TEST(FormulaPanel, EveryRowHasItsFullHeightInsideTheBox) {
    Box box;
    const auto inside = box.panel.getLocalBounds().reduced(10);
    for (auto* button : {&box.panel.getExamplesButton(), &box.panel.getSaveButton(), &box.panel.getUseButton()}) {
        EXPECT_EQ(button->getHeight(), 22) << button->getTitle();
        EXPECT_TRUE(inside.contains(button->getBounds())) << button->getTitle();
    }
    EXPECT_EQ(box.panel.getField().getHeight(), 24);
}

TEST(FormulaPanel, EachTargetNamesItsOwnUse) {
    EXPECT_EQ(Box(FormulaTarget::Lane).panel.getUseButton().getButtonText(), "Use on lane");
    EXPECT_EQ(Box(FormulaTarget::Lfo).panel.getUseButton().getButtonText(), "Use in the LFO");
    EXPECT_EQ(Box(FormulaTarget::Wavetable).panel.getUseButton().getButtonText(), "Use as wavetable");
}

TEST(FormulaPanel, TabWalksTheBoxInReadingOrderAndEachStopIsNamed) {
    Box box(FormulaTarget::Lane, "x");
    auto& p = box.panel;
    const auto order = p.createKeyboardFocusTraverser()->getAllComponents(&p);
    std::vector<juce::Component*> stops;
    for (auto* c : order)
        if (c->getWantsKeyboardFocus() && c->isVisible())
            stops.push_back(c);
    const std::vector<juce::Component*> expected{
        &p.getSnapButton(), &p.getGrowButton(), &p.getPens().getButton(p.getPens().getTool()),
        &p.getPicture(),    &p.getField(),      &p.getExamplesButton(),
        &p.getSaveButton(), &p.getUseButton()};
    EXPECT_EQ(stops, expected);
    for (size_t i = 0; i < stops.size(); ++i) {
        EXPECT_TRUE(stops[i]->getTitle().isNotEmpty()) << i;
        auto* tip = dynamic_cast<juce::TooltipClient*>(stops[i]);
        ASSERT_NE(tip, nullptr) << i;
        EXPECT_TRUE(tip->getTooltip().isNotEmpty()) << i;
    }
}

TEST(FormulaPanel, ADrawingWritesItsFormulaAndIsUsedAsDrawn) {
    Box box;
    box.draw({{0, 1, 0}, {0.5f, 0, 0}, {1, 1, 0}});
    EXPECT_EQ(box.panel.getField().getFormula(), "2*abs(x)-1");
    EXPECT_EQ(box.panel.getHint(), "Matches your drawing");
    box.panel.use();
    ASSERT_EQ(box.used.size(), 1u);
    EXPECT_TRUE(box.used[0].shape().isDrawn());
    EXPECT_NEAR(box.used[0].shape().getWave().evaluate(0.5f), 0.0f, 1e-5f);

    box.panel.setText("x");
    EXPECT_NEAR(box.heightAt(-0.5), -0.5f, 0.01f) << "and typing draws it";
    EXPECT_FALSE(box.panel.getSketch().shape().isDrawn());
}

TEST(FormulaPanel, TheBoxsOwnUndoWalksDrawingsAndFormulasAndThenLeavesTheKeyToTheApp) {
    Box box;
    const juce::KeyPress undo('z', juce::ModifierKeys::commandModifier, 0);
    const juce::KeyPress redo('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    EXPECT_FALSE(box.panel.keyPressed(undo)) << "nothing of its own to undo";
    box.panel.setText("x");
    box.draw({{0, 1, 0}, {0.5f, 0, 0}, {1, 1, 0}});
    EXPECT_TRUE(box.panel.keyPressed(undo));
    EXPECT_EQ(box.panel.getField().getFormula(), "x");
    EXPECT_FALSE(box.panel.getSketch().shape().isDrawn());
    EXPECT_TRUE(box.panel.keyPressed(redo));
    EXPECT_EQ(box.panel.getField().getFormula(), "2*abs(x)-1");
    EXPECT_TRUE(box.panel.getSketch().shape().isDrawn());
}

TEST(FormulaPanel, CSwitchesAPointBetweenACornerAndSmoothAndTheFormulaFollows) {
    Box box;
    box.draw({{0, 0.5f, 0}, {0.25f, 1, 0}, {0.75f, 0, 0}, {1, 0.5f, 0}});
    const auto cornered = box.panel.getField().getFormula();
    auto& picture = box.panel.getPicture();
    ASSERT_TRUE(picture.keyPressed(juce::KeyPress(juce::KeyPress::rightKey))) << "the first point that can move";
    ASSERT_EQ(picture.getSelectedIndex(), 0);
    ASSERT_TRUE(picture.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    ASSERT_EQ(picture.getSelectedIndex(), 1);
    ASSERT_TRUE(box.press('c'));
    EXPECT_TRUE(box.pictured().points[1].smooth);
    EXPECT_TRUE(box.panel.getSketch().shape().getPicture().points[1].smooth);
    EXPECT_NE(box.panel.getField().getFormula(), cornered);
    EXPECT_FALSE(box.panel.showsMistake());
    ASSERT_TRUE(box.press('c'));
    EXPECT_FALSE(box.pictured().points[1].smooth);
    EXPECT_EQ(box.panel.getField().getFormula(), cornered);
}

TEST(FormulaPanel, TheNumbersPickThePensAndTheBoxRemembersThePen) {
    auto memory = std::make_shared<FormulaBoxMemory>();
    {
        FormulaPanel panel({.memory = memory});
        EXPECT_TRUE(panel.keyPressed(juce::KeyPress('5', {}, '5')));
        EXPECT_EQ(panel.getPens().getTool(), ShapeTool(DrawShape::Triangle));
        EXPECT_EQ(panel.getPicture().getDrawPen(), ShapeTool(DrawShape::Triangle));
        EXPECT_TRUE(panel.keyPressed(juce::KeyPress('1', {}, '1')));
        EXPECT_FALSE(panel.getPicture().getDrawPen().has_value()) << "Select";
        EXPECT_TRUE(panel.keyPressed(juce::KeyPress('8', {}, '8')));
    }
    FormulaPanel again({.memory = memory});
    EXPECT_EQ(again.getPens().getTool(), ShapeTool(DrawShape::Steps));
}

TEST(FormulaPanel, EnterOnThePictureDrawsThePensShapeWithoutAMouse) {
    Box box;
    box.panel.keyPressed(juce::KeyPress('6', {}, '6'));
    EXPECT_TRUE(box.panel.getPicture().onPenApply());
    EXPECT_TRUE(box.panel.getSketch().shape().isDrawn());
    EXPECT_LT(box.heightAt(-0.9), box.heightAt(0.9));
    EXPECT_TRUE(box.panel.getUseButton().isEnabled());

    box.panel.keyPressed(juce::KeyPress('2', {}, '2'));
    const auto before = box.pictured();
    EXPECT_TRUE(box.panel.getPicture().onPenApply());
    EXPECT_TRUE(box.pictured() == before);
    EXPECT_TRUE(box.panel.getHint().contains("draws with the mouse")) << "Free says why, never a dead key";
}

TEST(FormulaPanel, TheMagnetTurnsTheGridOnAndItsMenuSetsTheCells) {
    Box box;
    EXPECT_FALSE(box.panel.getSnapButton().getToggleState());
    box.panel.getSnapButton().onClick();
    EXPECT_TRUE(box.panel.getSnapButton().getToggleState());
    const auto menu = box.panel.makeGridMenu();
    juce::PopupMenu::MenuItemIterator items(menu);
    while (items.next())
        if (items.getItem().text == "4 x 4")
            items.getItem().action();
    EXPECT_TRUE(box.panel.getGridButton().getButtonText().startsWith("Grid 4 x 4"));
}

TEST(FormulaPanel, EveryExampleReadsAndShowsAShape) {
    for (const auto target : {FormulaTarget::Lane, FormulaTarget::Lfo, FormulaTarget::Wavetable})
        for (const auto& example : formulaExamples(target)) {
            Box box(target);
            if (target == FormulaTarget::Wavetable) {
                // The box a wavetable opens has a table behind it, so w reads.
                const auto parsed =
                    synth::shapes::ShapeFormula::parse(example.text, synth::shapes::ShapeFormula::Variables::xAndW);
                EXPECT_TRUE(parsed.formula.has_value()) << example.text;
                continue;
            }
            box.panel.setText(example.text);
            EXPECT_TRUE(box.panel.getUseButton().isEnabled()) << example.text << ": " << box.panel.getHint();
            float lo = 1.0f, hi = -1.0f;
            for (double x = -1.0; x < 1.0; x += 0.02) {
                lo = std::min(lo, box.heightAt(x));
                hi = std::max(hi, box.heightAt(x));
            }
            EXPECT_GT(hi - lo, 0.5f) << example.text;
        }
}

TEST(FormulaPanel, PickingAnExampleTypesIt) {
    Box box;
    const auto menu = box.panel.makeExamplesMenu();
    juce::PopupMenu::MenuItemIterator items(menu);
    ASSERT_TRUE(items.next());
    ASSERT_TRUE(items.next());
    items.getItem().action();
    EXPECT_EQ(box.panel.getField().getText(), "sin(3*pi*x)*x");
    EXPECT_TRUE(box.panel.getUseButton().isEnabled());
}

TEST(FormulaPanel, SaveAddsThePicturedCurveToTheSavedShapes) {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("formula-save-" + juce::Uuid().toDashedString());
    ShapeLibrary::shared().setRootForTest(dir);
    test_hooks::shapeNamePromptHookForTest() = [](const juce::String&, const juce::String&,
                                                  std::function<void(juce::String)> done) { done("my wobble"); };
    Box box(FormulaTarget::Lane, "x*0.5");
    box.panel.getSaveButton().onClick();
    test_hooks::shapeNamePromptHookForTest() = nullptr;
    const auto saved = ShapeLibrary::shared().find(ShapeKind::Lfo, false, "my wobble");
    ShapeLibrary::shared().setRootForTest({});
    dir.deleteRecursively();
    ASSERT_TRUE(saved.has_value());
    EXPECT_NEAR(saved->curve.points.front().y, 0.25f, 1e-4f);
    EXPECT_NEAR(saved->curve.points.back().y, 0.75f, 1e-4f);
    EXPECT_TRUE(box.used.empty()) << "saving uses nothing";
}

TEST(FormulaPanel, LettersTypedInOneRunAreOneStepBack) {
    SketchHistory history;
    const auto a = typedSketch("x"), b = typedSketch("x*2"), c = typedSketch("x*2+1");
    EXPECT_FALSE(history.undo(a).has_value());
    history.record(a, true);
    history.record(b, true); // the same run
    auto back = history.undo(c);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->shape().getText(), "x");
    EXPECT_FALSE(history.undo(*back).has_value());
    ASSERT_TRUE(history.redo(*back).has_value());

    history.record(a);
    history.record(b); // two edits that are not typing
    back = history.undo(c);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->shape().getText(), "x*2");
}

TEST(FormulaPanel, TheBoxOpensWithItsFormulaChosenSoTypingReplacesIt) {
    FormulaPanel panel({.sketch = typedSketch("sin(pi*x)")});
    juce::Component window; // as the call-out is
    window.setSize(400, 400);
    window.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    window.setVisible(true);
    window.addAndMakeVisible(panel);
    if (!panel.isShowing())
        GTEST_SKIP() << "no window";
    EXPECT_TRUE(synth::test::waitUntil([&] { return panel.getField().getHighlightedRegion().getLength() == 9; }));
    panel.getField().insertTextAtCaret("x");
    EXPECT_EQ(panel.getField().getFormula(), "x");
}
