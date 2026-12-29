// The field a formula is typed in: it holds the longest one whole, grows by lines and then scrolls, takes a pasted line
// break as a space, and leaves Return to the box.
#include "../../../../SoundBrowser/LongFormula.h"
#include "../../../../TestWait.h"
#include "../../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using synth::shapes::ShapeFormula;
using synth::test::longFormula;

namespace {

constexpr FormulaTarget kTargets[] = {FormulaTarget::Lane, FormulaTarget::Lfo, FormulaTarget::Wavetable};

struct Box {
    explicit Box(FormulaTarget target, const juce::String& text = {})
        : panel({.target = target, .sketch = typedSketch(text), .onUse = [this](const wavetable::TableSketch& sketch) {
                     used = sketch.shape().getText();
                 }}) {}
    juce::String used;
    FormulaPanel panel;
    int fieldHeight() { return panel.getField().getHeight(); }
};

} // namespace

TEST(FormulaField, TheLongestFormulaIsUsedWholeInEveryPlace) {
    const auto text = longFormula(ShapeFormula::kMaxLength);
    for (const auto target : kTargets) {
        Box box(target, text);
        EXPECT_FALSE(box.panel.showsMistake()) << box.panel.getHint();
        box.panel.getField().onReturnKey();
        EXPECT_EQ(box.used, text);
    }
}

TEST(FormulaField, PastingIsTheSameAsStartingFromTheText) {
    const auto text = synth::test::longMorphingFormula(42000);
    Box box(FormulaTarget::Lfo);
    box.panel.getField().insertTextAtCaret(text);
    EXPECT_EQ(box.panel.getField().getFormula(), text);

    // What the field itself puts on the clipboard has its line breaks in it, and comes back the same.
    const auto copied = box.panel.getField().getText();
    ASSERT_TRUE(copied.containsChar('\n'));
    box.panel.getField().selectAll();
    box.panel.getField().insertTextAtCaret(copied);
    EXPECT_EQ(box.panel.getField().getFormula(), text);
}

TEST(FormulaField, APastedLineBreakIsASpace) {
    Box box(FormulaTarget::Lane);
    box.panel.getField().insertTextAtCaret("x\r\n*0.5\n+\t0.25");
    EXPECT_EQ(box.panel.getField().getFormula(), "x *0.5 +0.25");
    box.panel.use();
    EXPECT_EQ(box.used, "x *0.5 +0.25");
}

TEST(FormulaField, ATooLongPasteStaysAndIsExplained) {
    Box box(FormulaTarget::Lane);
    const auto text =
        longFormula(ShapeFormula::kMaxLength) + "+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x+x";
    box.panel.setText(text);
    EXPECT_EQ(box.panel.getHint(), "This formula is too long: use at most 50,000 characters");
    EXPECT_EQ(box.panel.getField().getFormula(), text);
}

TEST(FormulaField, TheBoxGrowsWithTheTextAndThenTheFieldScrolls) {
    for (const auto target : kTargets) {
        Box box(target, "x");
        EXPECT_EQ(box.fieldHeight(), FormulaField::kOneLineHeight);
        EXPECT_EQ(box.panel.getHeight(), FormulaPanel::kHeight);
        int previous = box.fieldHeight();
        for (const int length : {120, 200}) {
            box.panel.setText(longFormula(length));
            EXPECT_GT(box.fieldHeight(), previous) << length;
            previous = box.fieldHeight();
        }
        box.panel.setText(longFormula(2000));
        const int most = box.fieldHeight();
        EXPECT_GT(most, previous);
        box.panel.setText(longFormula(20000));
        EXPECT_EQ(box.fieldHeight(), most);
        EXPECT_GT(box.panel.getField().getTextHeight(), most) << "the rest scrolls";
        EXPECT_EQ(box.panel.getHeight() - FormulaPanel::kHeight, most - FormulaField::kOneLineHeight);
        const auto inside = box.panel.getLocalBounds().reduced(10);
        for (auto* button : {&box.panel.getExamplesButton(), &box.panel.getSaveButton(), &box.panel.getUseButton()}) {
            EXPECT_EQ(button->getHeight(), 22);
            EXPECT_TRUE(inside.contains(button->getBounds()));
        }
        box.panel.setText("x");
        EXPECT_EQ(box.fieldHeight(), FormulaField::kOneLineHeight) << "and back";
    }
}

// The last line keeps the room it has when it is the only one.
TEST(FormulaField, AFullFieldScrolledToItsEndKeepsRoomBelowTheText) {
    Box box(FormulaTarget::Wavetable, longFormula(5000));
    auto& field = box.panel.getField();
    field.moveCaretToEnd();
    const auto last = field.getCaretRectangle();
    EXPECT_GE(field.getHeight() - last.getBottom(), 4);
    field.setCaretPosition(0);
    EXPECT_GE(field.getCaretRectangle().getY(), 4);
}

// The bar narrows the text, which can add lines below the one the field had scrolled to.
TEST(FormulaField, TheCaretStaysInViewWhenTheHeightOrTheBarChanges) {
    Box box(FormulaTarget::Wavetable, "x");
    auto& field = box.panel.getField();
    for (const int length : {5000, 200, 260, 300, 340, 380, 420, 1000, 20000, 60, 2000}) {
        box.panel.setText(longFormula(length));
        EXPECT_GE(field.getCaretRectangle().getY(), 1) << length;
        EXPECT_LE(field.getCaretRectangle().getBottom(), field.getHeight() - 4) << length;
    }
}

// A new theme's look and feel has the new colour before the text does.
TEST(FormulaField, AThemeChangeRecoloursTheTextThatIsThere) {
    juce::LookAndFeel_V4 theme;
    theme.setColour(juce::TextEditor::textColourId, juce::Colours::red);
    synth::ui::FormulaField field;
    field.setLookAndFeel(&theme);
    field.setBounds(0, 0, 200, FormulaField::kOneLineHeight);
    field.setColour(juce::TextEditor::backgroundColourId, juce::Colours::black);
    field.setTextColour(juce::Colours::red);
    field.setFormula("sin(8*x)");

    const auto countOf = [&](bool red) {
        juce::Image image(juce::Image::ARGB, 200, FormulaField::kOneLineHeight, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        field.paintEntireComponent(g, true);
        int count = 0;
        for (int y = 3; y < image.getHeight() - 3; ++y)
            for (int x = 3; x < image.getWidth() - 3; ++x) {
                const auto p = image.getPixelAt(x, y);
                count += (red ? p.getRed() > p.getGreen() + 40 : p.getGreen() > p.getRed() + 40) ? 1 : 0;
            }
        return count;
    };
    EXPECT_GT(countOf(true), 0);
    theme.setColour(juce::TextEditor::textColourId, juce::Colours::lime);
    field.setTextColour(juce::Colours::lime);
    EXPECT_EQ(countOf(true), 0);
    EXPECT_GT(countOf(false), 0);
    field.setLookAndFeel(nullptr);
}

TEST(FormulaField, OnScreenTheBoxGlidesToItsHeight) {
    setReducedMotionForTest(false);
    Box box(FormulaTarget::Wavetable, "x");
    box.panel.setVisible(true);
    box.panel.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    if (box.panel.isShowing()) {
        box.panel.setText(longFormula(2000));
        EXPECT_EQ(box.fieldHeight(), FormulaField::kOneLineHeight) << "no jump on the first frame";
        box.panel.stepGrowthForTest(40.0);
        const int part = box.fieldHeight();
        EXPECT_GT(part, FormulaField::kOneLineHeight);
        box.panel.stepGrowthForTest(1000.0);
        const int full = box.fieldHeight();
        EXPECT_GT(full, part);
        box.panel.setText("x");
        EXPECT_EQ(box.fieldHeight(), full);
        box.panel.stepGrowthForTest(1000.0);
        EXPECT_EQ(box.fieldHeight(), FormulaField::kOneLineHeight);

        setReducedMotionForTest(true);
        box.panel.setText(longFormula(2000));
        EXPECT_EQ(box.fieldHeight(), full) << "at once under Reduce Motion";
    }
    setReducedMotionForTest(std::nullopt);
}

TEST(FormulaField, ReturnUsesTheFormulaAndNeverStartsALine) {
    Box box(FormulaTarget::Lane, "x");
    EXPECT_TRUE(box.panel.getField().isMultiLine());
    box.panel.getField().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    synth::test::flushMessageQueue();
    EXPECT_EQ(box.used, "x");
    EXPECT_EQ(box.panel.getField().getText(), "x");
}

TEST(FormulaField, AShortNameIsTheStartOfALongFormula) {
    EXPECT_EQ(shortFormula("sin(pi*x)", 24), "sin(pi*x)");
    EXPECT_EQ(shortFormula("0123456789abcdef", 10), "0123456...");
}
