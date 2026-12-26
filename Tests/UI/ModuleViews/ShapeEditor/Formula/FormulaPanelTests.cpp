// The formula box: what it says while empty, on a mistake and on a formula that reads, its keys and Tab order, the
// Examples menu, Save, and the picture's ease.
#include "../../../../UniqueTempDir.h"
#include "../../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/ShapeEditor/ShapeSavePrompts.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using synth::shapes::ShapeFormula;
using synth::shapes::ShapeKind;
using synth::shapes::ShapeLibrary;

namespace {

struct Box {
    explicit Box(FormulaTarget target = FormulaTarget::Lane, const juce::String& text = {}, double w = 0.0)
        : panel({.target = target, .text = text, .pictureW = w, .onUse = [this](const ShapeFormula& f) {
                     used.add(f.getText());
                 }}) {}
    // Declared before the panel, which reads the text as it is built.
    juce::StringArray used;
    FormulaPanel panel;
    float pictured(int sample) const {
        return const_cast<FormulaPanel&>(panel).getPicture().getTargetCurve()[(size_t)sample];
    }
};

constexpr int kMiddle = FormulaPicture::kSamples / 2;
constexpr int kLast = FormulaPicture::kSamples - 1;

} // namespace

TEST(FormulaPanel, EmptyItSaysHowToStartDrawsAFlatLineAndOffersNeitherSaveNorUse) {
    Box box;
    EXPECT_EQ(box.panel.getHint(), "Type a formula, or start from an example");
    EXPECT_FALSE(box.panel.showsMistake());
    EXPECT_FALSE(box.panel.getSaveButton().isEnabled());
    EXPECT_FALSE(box.panel.getUseButton().isEnabled());
    EXPECT_TRUE(box.panel.getExamplesButton().isEnabled());
    for (const float v : box.panel.getPicture().getTargetCurve())
        EXPECT_EQ(v, 0.0f);
    box.panel.use();
    EXPECT_TRUE(box.used.isEmpty());
}

TEST(FormulaPanel, AFormulaIsPicturedAsItIsTypedAndReturnUsesIt) {
    Box box;
    box.panel.setText("x*0.5");
    EXPECT_EQ(box.panel.getHint(), "x runs from -1 to 1 across the shape");
    EXPECT_FLOAT_EQ(box.pictured(0), -0.5f);
    EXPECT_NEAR(box.pictured(kMiddle), 0.0f, 1e-6f);
    EXPECT_FLOAT_EQ(box.pictured(kLast), 0.5f);
    EXPECT_TRUE(box.panel.getUseButton().isEnabled());
    box.panel.getField().onReturnKey();
    EXPECT_EQ(box.used, juce::StringArray{"x*0.5"});
    EXPECT_TRUE(box.panel.keyPressed(juce::KeyPress(juce::KeyPress::returnKey))) << "Return from any control";
    EXPECT_EQ(box.used.size(), 2);
}

TEST(FormulaPanel, AMistakeKeepsTheLastGoodPictureSaysWhyAndTurnsUseOff) {
    Box box;
    box.panel.setText("sin(3*pi*x)");
    const auto good = box.panel.getPicture().getTargetCurve();
    box.panel.setText("sin(3*pi*x");
    EXPECT_TRUE(box.panel.showsMistake());
    EXPECT_EQ(box.panel.getHint(), "A bracket is still open");
    EXPECT_EQ(box.panel.getField().getDescription(), "A bracket is still open") << "a screen reader finds it too";
    EXPECT_EQ(box.panel.getPicture().getTargetCurve(), good);
    EXPECT_FALSE(box.panel.getUseButton().isEnabled());
    EXPECT_FALSE(box.panel.getSaveButton().isEnabled());
    box.panel.getField().onReturnKey();
    EXPECT_TRUE(box.used.isEmpty()) << "nothing changes on a mistake";
}

TEST(FormulaPanel, WIsForWavetablesOnlyAndThePictureStandsAtTheCardsPosition) {
    Box lane;
    lane.panel.setText("x*w");
    EXPECT_TRUE(lane.panel.showsMistake());

    Box table(FormulaTarget::Wavetable, "x*w", 0.5);
    EXPECT_EQ(table.panel.getHint(), "x is the wave, w is the position in the table (0 to 1)");
    EXPECT_FLOAT_EQ(table.pictured(kLast), 0.5f);
    EXPECT_TRUE(table.panel.getUseButton().isEnabled());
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

TEST(FormulaPanel, TabWalksTheFieldExamplesSaveAndUseAndEachIsNamed) {
    Box box(FormulaTarget::Lane, "x");
    juce::Component* const expected[] = {&box.panel.getField(), &box.panel.getExamplesButton(),
                                         &box.panel.getSaveButton(), &box.panel.getUseButton()};
    const auto order = box.panel.createKeyboardFocusTraverser()->getAllComponents(&box.panel);
    std::vector<juce::Component*> stops;
    for (auto* c : order)
        if (c->getWantsKeyboardFocus())
            stops.push_back(c);
    ASSERT_EQ(stops.size(), std::size(expected));
    for (size_t i = 0; i < stops.size(); ++i) {
        EXPECT_EQ(stops[i], expected[i]) << i;
        EXPECT_TRUE(stops[i]->getTitle().isNotEmpty()) << i;
        auto* tip = dynamic_cast<juce::TooltipClient*>(stops[i]);
        ASSERT_NE(tip, nullptr);
        EXPECT_TRUE(tip->getTooltip().isNotEmpty()) << i;
    }
}

TEST(FormulaPanel, EveryExampleReadsAndShowsAShape) {
    for (const auto target : {FormulaTarget::Lane, FormulaTarget::Lfo, FormulaTarget::Wavetable})
        for (const auto& example : formulaExamples(target)) {
            Box box(target, example.text, 0.5);
            EXPECT_TRUE(box.panel.getUseButton().isEnabled()) << example.text << ": " << box.panel.getHint();
            const auto& curve = box.panel.getPicture().getTargetCurve();
            const auto [lo, hi] = std::minmax_element(curve.begin(), curve.end());
            EXPECT_GT(*hi - *lo, 0.5f) << example.text;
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
    Box box(FormulaTarget::Wavetable, "x*w", 0.5);
    box.panel.getSaveButton().onClick();
    test_hooks::shapeNamePromptHookForTest() = nullptr;
    const auto saved = ShapeLibrary::shared().find(ShapeKind::Lfo, false, "my wobble");
    ShapeLibrary::shared().setRootForTest({});
    dir.deleteRecursively();
    ASSERT_TRUE(saved.has_value());
    EXPECT_NEAR(saved->curve.points.front().y, 0.25f, 1e-4f) << "the frame at the pictured position";
    EXPECT_NEAR(saved->curve.points.back().y, 0.75f, 1e-4f);
    EXPECT_TRUE(box.used.isEmpty()) << "saving uses nothing";
}

TEST(FormulaPicture, OffScreenOrWithMotionOffANewCurveIsThereAtOnce) {
    FormulaPicture picture;
    picture.setSize(268, 80);
    const std::vector<float> ones((size_t)FormulaPicture::kSamples, 1.0f);
    picture.setCurve(ones);
    EXPECT_EQ(picture.getDrawnCurve(), ones);
}

TEST(FormulaPicture, OnScreenItEasesFromTheCurveOnScreen) {
    setReducedMotionForTest(false);
    FormulaPicture picture;
    picture.setSize(268, 80);
    picture.setVisible(true);
    picture.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    if (picture.isShowing()) {
        const std::vector<float> ones((size_t)FormulaPicture::kSamples, 1.0f);
        const std::vector<float> down((size_t)FormulaPicture::kSamples, -1.0f);
        picture.setCurve(ones);
        EXPECT_FLOAT_EQ(picture.getDrawnCurve()[0], 0.0f) << "no jump on the first frame";
        picture.stepEaseForTest(80.0);
        const float half = picture.getDrawnCurve()[0];
        EXPECT_GT(half, 0.0f);
        EXPECT_LT(half, 1.0f);
        picture.setCurve(down);
        EXPECT_FLOAT_EQ(picture.getDrawnCurve()[0], half) << "a second change starts from what is drawn";
        picture.stepEaseForTest(1000.0);
        EXPECT_EQ(picture.getDrawnCurve(), down);

        setReducedMotionForTest(true);
        picture.setCurve(ones);
        EXPECT_EQ(picture.getDrawnCurve(), ones) << "at once under Reduce Motion";
    }
    setReducedMotionForTest(std::nullopt);
}
