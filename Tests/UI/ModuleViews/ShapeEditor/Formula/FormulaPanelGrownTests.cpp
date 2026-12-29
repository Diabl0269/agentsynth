// The "Draw or type" box grown: it glides from the small box and back, its rows stay inside it, and for a wavetable its
// frames, harmonics, Tidy up, what lies between frames and a loaded sound edit the table, each as one step of the box's
// undo.
#include "../../../../TestWait.h"
#include "../../../../UniqueTempDir.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanelTable.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using wavetable::DrawnFrame;
using wavetable::DrawnTable;
using wavetable::TableSketch;

namespace {

TableSketch tableOf(std::initializer_list<const char*> formulas) {
    DrawnTable table;
    for (const char* text : formulas)
        table.frames.push_back(DrawnFrame::fromFormula(text));
    return {table, 0, {}};
}

struct TableBox {
    FormulaPanel panel;
    std::optional<TableSketch> used;
    TableBox()
        : panel({.target = FormulaTarget::Wavetable,
                 .sketch = tableOf({"x", "x^3", "sin(pi*x)"}),
                 .onUse = [this](const TableSketch& sketch) { used = sketch; },
                 .readSound =
                     [](const juce::File& file) {
                         return file.getFileName().startsWith("bad")
                                    ? wavetable::TablePtr()
                                    : wavetable::buildDrawnTable(tableOf({"-x", "abs(x)"}).table(), "sound");
                     }}) {
        panel.setGrown(true);
    }
    FrameStrip& strip() { return panel.getTableParts()->frames; }
    juce::String frame(int i) { return panel.getSketch().table().frames[(size_t)i]->text; }
    bool undo() { return panel.keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)); }
};

const juce::KeyPress kRight(juce::KeyPress::rightKey);

} // namespace

TEST(FormulaPanelGrown, ALaneOrLfoGrowsWithoutFramesAndShrinksBack) {
    FormulaPanel panel({.sketch = typedSketch("x"), .place = "Cutoff lane"});
    const auto small = panel.getBounds();
    panel.getGrowButton().onClick();
    EXPECT_TRUE(panel.isGrown());
    EXPECT_GT(panel.getWidth(), 600);
    EXPECT_GT(panel.getHeight(), 330);
    EXPECT_GT(panel.getPicture().getHeight(), 180);
    EXPECT_EQ(panel.getTableParts(), nullptr);
    EXPECT_TRUE(panel.getCancelButton().isVisible());
    for (auto* child : panel.getChildren())
        if (child->isVisible())
            EXPECT_TRUE(panel.getLocalBounds().contains(child->getBounds())) << child->getComponentID();
    panel.getGrowButton().onClick();
    EXPECT_FALSE(panel.isGrown());
    EXPECT_EQ(panel.getWidth(), small.getWidth());
    EXPECT_EQ(panel.getHeight(), small.getHeight());
    EXPECT_FALSE(panel.getCancelButton().isVisible());
}

TEST(FormulaPanelGrown, OnScreenItGlidesAndUnderReduceMotionItIsThereAtOnce) {
    setReducedMotionForTest(false);
    FormulaPanel panel({.sketch = typedSketch("x")});
    panel.setVisible(true);
    panel.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    if (panel.isShowing()) {
        panel.setGrown(true);
        EXPECT_EQ(panel.getWidth(), FormulaPanel::kWidth) << "no jump on the first frame";
        for (const double ms : {20.0, 60.0, 120.0, 180.0}) {
            panel.stepGrowthForTest(ms);
            const auto cancel = panel.getCancelButton().getBounds();
            EXPECT_FALSE(cancel.intersects(panel.getUseButton().getBounds())) << ms;
            EXPECT_FALSE(cancel.intersects(panel.getSaveButton().getBounds())) << ms;
        }
        const int part = panel.getWidth();
        EXPECT_GT(part, FormulaPanel::kWidth);
        panel.stepGrowthForTest(1000.0);
        const int full = panel.getWidth();
        EXPECT_GT(full, part);
        panel.setGrown(false);
        EXPECT_EQ(panel.getWidth(), full);
        panel.stepGrowthForTest(1000.0);
        EXPECT_EQ(panel.getWidth(), FormulaPanel::kWidth);
        setReducedMotionForTest(true);
        panel.setGrown(true);
        EXPECT_EQ(panel.getWidth(), full);
    }
    setReducedMotionForTest(std::nullopt);
}

TEST(FormulaPanelGrown, AWavetablesEditorHasEveryPartInsideAndNamed) {
    TableBox box;
    ASSERT_NE(box.panel.getTableParts(), nullptr);
    for (const char* id : {"formulaFrames", "formulaFrameStack", "formulaBetween", "formulaChange", "formulaHarmonics",
                           "formulaLevelOrPhase", "formulaLoadSound", "formulaTidyFullheight", "formulaCancel"}) {
        auto* part = box.panel.findChildWithID(id);
        ASSERT_NE(part, nullptr) << id;
        EXPECT_TRUE(part->isVisible()) << id;
        EXPECT_FALSE(part->getBounds().isEmpty()) << id;
        EXPECT_TRUE(box.panel.getLocalBounds().contains(part->getBounds())) << id;
    }
    for (int i = 0; i < box.panel.getNumChildComponents(); ++i)
        for (int j = i + 1; j < box.panel.getNumChildComponents(); ++j) {
            const auto *a = box.panel.getChildComponent(i), *b = box.panel.getChildComponent(j);
            if (a->isVisible() && b->isVisible())
                EXPECT_TRUE(a->getBounds().getIntersection(b->getBounds()).isEmpty())
                    << a->getComponentID() << a->getName() << " over " << b->getComponentID() << b->getName();
        }
    for (auto* stop : box.panel.createKeyboardFocusTraverser()->getAllComponents(&box.panel))
        if (stop->getWantsKeyboardFocus() && stop->isVisible()) {
            EXPECT_TRUE(stop->getTitle().isNotEmpty()) << stop->getComponentID();
            auto* tip = dynamic_cast<juce::TooltipClient*>(stop);
            EXPECT_TRUE(tip != nullptr && tip->getTooltip().isNotEmpty()) << stop->getTitle();
        }
}

TEST(FormulaPanelGrown, KeysChooseMoveCopyAndDeleteFramesAndEachIsUndone) {
    TableBox box;
    auto& strip = box.strip();
    EXPECT_TRUE(strip.keyPressed(kRight));
    EXPECT_EQ(box.panel.getSketch().frame(), 1);
    EXPECT_EQ(box.panel.getField().getFormula(), "x^3");
    EXPECT_TRUE(box.panel.getHint().contains("frame 2 only"));

    EXPECT_TRUE(strip.keyPressed(juce::KeyPress(juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0)));
    EXPECT_EQ(box.frame(0), "x^3");
    EXPECT_EQ(box.panel.getSketch().frame(), 0);
    EXPECT_TRUE(strip.keyPressed(juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0)));
    EXPECT_EQ(box.panel.getSketch().numFrames(), 4);
    EXPECT_TRUE(strip.keyPressed(juce::KeyPress(juce::KeyPress::backspaceKey)));
    EXPECT_EQ(box.panel.getSketch().numFrames(), 3);
    EXPECT_TRUE(box.undo());
    EXPECT_EQ(box.panel.getSketch().numFrames(), 4);
    EXPECT_TRUE(box.undo());
    EXPECT_EQ(box.panel.getSketch().numFrames(), 3);
    EXPECT_TRUE(box.undo());
    EXPECT_EQ(box.frame(0), "x");
    EXPECT_EQ(box.frame(1), "x^3");
}

TEST(FormulaPanelGrown, ATypedFormulaIsForTheFrameOnShowAndUseHandsOverTheTable) {
    TableBox box;
    box.strip().keyPressed(kRight);
    box.panel.setText("abs(x)");
    EXPECT_EQ(box.frame(0), "x");
    EXPECT_EQ(box.frame(1), "abs(x)");
    box.panel.use();
    ASSERT_TRUE(box.used.has_value());
    EXPECT_FALSE(box.used->wholeFormula().has_value());
    EXPECT_EQ(box.used->numFrames(), 3);
}

TEST(FormulaPanelGrown, TidyBetweenAndAllFramesReachTheTable) {
    TableBox box;
    auto* flip = dynamic_cast<juce::Button*>(box.panel.findChildWithID("formulaTidyTurnupsidedown"));
    ASSERT_NE(flip, nullptr);
    const auto before = box.panel.getSketch().table().frames;
    box.panel.getTableParts()->change.onChange(1);
    flip->onClick();
    for (size_t i = 0; i < before.size(); ++i) {
        const auto was = before[i]->cycle(), now = box.panel.getSketch().table().frames[i]->cycle();
        EXPECT_NEAR(now[500], -was[500], 0.02f) << i;
    }
    box.panel.getTableParts()->between.onChange(1);
    EXPECT_EQ(box.panel.getSketch().table().between, DrawnTable::Between::harmonics);
    EXPECT_TRUE(box.undo());
    EXPECT_EQ(box.panel.getSketch().table().between, DrawnTable::Between::fade);
}

TEST(FormulaPanelGrown, AHarmonicIsMovedByKeysAndTheFormulaFollows) {
    TableBox box;
    auto& bars = box.panel.getTableParts()->harmonics;
    const auto text = box.panel.getField().getFormula();
    for (int i = 0; i < 4; ++i)
        EXPECT_TRUE(bars.keyPressed(kRight));
    EXPECT_EQ(bars.getChosen(), 4);
    const float before = box.panel.getSketch().harmonics()[4].level;
    EXPECT_TRUE(bars.keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_GT(box.panel.getSketch().harmonics()[4].level, before);
    EXPECT_NE(box.panel.getField().getFormula(), text);
    EXPECT_TRUE(box.undo());
    EXPECT_EQ(box.panel.getField().getFormula(), text);
}

TEST(FormulaPanelGrown, ADroppedSoundAddsItsFramesAndABadOneSaysSo) {
    TableBox box;
    const auto loop = synth::test::uniqueTempFile("loop.wav"), bad = synth::test::uniqueTempFile("bad.wav");
    box.strip().onDropSound(loop);
    ASSERT_TRUE(synth::test::waitUntil([&] { return box.panel.getSketch().numFrames() == 5; }));
    EXPECT_TRUE(box.panel.getHint().contains("2 frames from " + loop.getFileName()));
    box.strip().onDropSound(bad);
    ASSERT_TRUE(
        synth::test::waitUntil([&] { return box.panel.getHint().contains("Could not read " + bad.getFileName()); }));
    EXPECT_EQ(box.panel.getSketch().numFrames(), 5);
}
