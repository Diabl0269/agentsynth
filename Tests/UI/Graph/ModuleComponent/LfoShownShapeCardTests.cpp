// LfoShownShapeCardTests.cpp -- what surrounds the curve of the cards that show one shape of several: the LFO card's
// name line and its list, the greyed Shapes and Tools, the blend line and its button, and the card's layout.
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../ModuleViews/ShapeEditor/MorphHostRigs.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/ShapeNameLine.h"
#include "UI/Layout/IconButton.h"
#include "UI/ModuleViews/ShapeEditor/ShownShapeCurve.h"

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

juce::TextButton* buttonTitled(ModuleComponent& card, const juce::String& title) {
    for (auto* child : card.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child))
            if (b->getButtonText() == title && b->isVisible())
                return b;
    return nullptr;
}

CapturedMenu openShapeList(MorphHost& host) {
    CapturedMenu menu;
    host.card->setShowContextMenuHookForTest([&](juce::PopupMenu& m) { menu.capture(m); });
    host.morph().getNameLine().onClick();
    host.card->setShowContextMenuHookForTest(nullptr);
    return menu;
}

} // namespace

TEST_F(ModuleComponentTest, TheNameLineNamesTheShownShapeOrTheBlend) {
    auto host = makeMorphHost(true, false);
    auto& line = host->morph().getNameLine();
    ASSERT_TRUE(line.isVisible());
    EXPECT_EQ(line.getShownName(), "Blend");
    host->clickDot(1);
    EXPECT_EQ(line.getShownName(), "two");
    EXPECT_EQ(line.getTitle(), "Shown shape, two");
    host->controller().renameShape(1, "wobble");
    host->tick();
    EXPECT_EQ(line.getShownName(), "wobble");
    host->clickRing();
    EXPECT_EQ(line.getShownName(), "Blend");
    EXPECT_FALSE(line.getTooltip().isEmpty());
    EXPECT_TRUE(line.getWantsKeyboardFocus());

    auto filter = makeMorphHost(false, false);
    EXPECT_FALSE(filter->morph().getNameLine().isVisible()) << "the LFO's large curve only";
}

TEST_F(ModuleComponentTest, TheNameLinesListPicksAShapeOrTheBlendWithTheMapHidden) {
    auto host = makeMorphHost(true, false);
    host->morph().getToggle().setToggleState(false, juce::sendNotificationSync);
    ASSERT_FALSE(host->map().isVisible());
    auto menu = openShapeList(*host);
    EXPECT_EQ(menu.items, (std::vector<std::string>{"one", "two", "three", "Blend"}));
    ASSERT_TRUE(menu.run("three"));
    EXPECT_EQ(host->morph().shownShape(), 2);
    host->tick();
    EXPECT_EQ(host->morph().shownShape(), 2) << "the choice stays with the map hidden";
    ASSERT_TRUE(openShapeList(*host).run("Blend"));
    EXPECT_EQ(host->morph().shownShape(), -1);
}

TEST_F(ModuleComponentTest, TheNameLineTakesTwentyPixelsFromTwoShapesUpAndNothingOverlaps) {
    auto host = makeMorphHost(true, false);
    auto& line = host->morph().getNameLine();
    auto& curve = host->curve();
    EXPECT_EQ(line.getHeight(), ShapeNameLine::kHeight);
    EXPECT_EQ(line.getBottom(), curve.getY());
    const auto* shapes = buttonTitled(*host->card, "Shapes");
    ASSERT_NE(shapes, nullptr);
    EXPECT_LE(shapes->getBottom(), line.getY());
    EXPECT_GE(host->map().getY(), curve.getBottom());
    EXPECT_TRUE(host->card->getLocalBounds().contains(host->map().getBounds()));
    const int withLine = curve.getY();
    host->controller().deleteShape(2);
    host->controller().deleteShape(1);
    host->tick();
    EXPECT_FALSE(line.isVisible());
    EXPECT_EQ(curve.getY(), withLine - ShapeNameLine::kHeight);
}

// The place a saved card has is its top-left corner; the card grows down by the name line's height.
TEST_F(ModuleComponentTest, AnOldProjectsCardMeasuresTheNameLineBeforeItsFirstTick) {
    auto host = makeMorphHost(true, false);
    ModuleComponent rebuilt(host->node->getProcessor(), host->node->nodeID, host->editor, &host->undo);
    EXPECT_EQ(rebuilt.getHeight(), host->card->getHeight()) << "no jump after the load";
    EXPECT_TRUE(rebuilt.getMorphCard()->getNameLine().isVisible());
    for (auto* child : rebuilt.getChildren())
        if (child->isVisible())
            EXPECT_LE(child->getBottom(), rebuilt.getHeight()) << child->getName();
}

TEST_F(ModuleComponentTest, ShapesAndToolsGreyOnTheBlendAndSayWhy) {
    auto host = makeMorphHost(true, false);
    auto* shapes = buttonTitled(*host->card, "Shapes");
    auto* tools = buttonTitled(*host->card, "Tools");
    ASSERT_TRUE(shapes != nullptr && tools != nullptr);
    for (auto* b : {shapes, tools}) {
        EXPECT_FALSE(b->isEnabled());
        EXPECT_TRUE(b->getTooltip().contains("click a dot first")) << b->getTooltip();
    }
    const auto before = host->adapter->getShapes();
    const int serial = host->undo.getEditSerial();
    host->card->applyLfoWavePreset(3);
    host->card->applyLfoWaveTool(0);
    EXPECT_EQ(host->adapter->getShapes(), before) << "refused behind the buttons too";
    EXPECT_EQ(host->undo.getEditSerial(), serial);

    host->clickDot(2);
    for (auto* b : {shapes, tools}) {
        EXPECT_TRUE(b->isEnabled());
        EXPECT_FALSE(b->getTooltip().contains("click a dot first"));
    }
    host->card->applyLfoWaveTool(0);
    const auto after = host->adapter->getShapes();
    EXPECT_EQ(after[0], before[0]);
    EXPECT_EQ(after[1], before[1]);
    EXPECT_NE(after[2], before[2]);
    EXPECT_EQ(host->undo.getEditSerial(), serial + 1);
}

TEST_F(ModuleComponentTest, TheBlendLineIsOffByDefaultDrawsWhatPlaysAndIsRemembered) {
    for (const bool lfo : {true, false}) {
        SCOPED_TRACE(lfo ? "LFO" : "Filter");
        auto host = makeMorphHost(lfo, false);
        auto& button = host->morph().getBlendLineButton();
        ASSERT_TRUE(button.isVisible());
        EXPECT_FALSE(button.getToggleState());
        EXPECT_FALSE(host->curve().hasReferenceLine());
        EXPECT_FALSE(dynamic_cast<ModuleBase*>(host->node->getProcessor())->getCardViewState().showBlendLine);
        EXPECT_TRUE(host->map().getBounds().contains(button.getBounds()));
        const auto inMap = button.getBounds().translated(-host->map().getX(), -host->map().getY()).toFloat();
        EXPECT_FALSE(host->map().getPlotArea().intersects(inMap));
        host->card->setVisible(true); // a hidden card finds nothing under a point
        EXPECT_EQ(host->card->getComponentAt(button.getBounds().getCentre()), &button) << "the map must not cover it";
        for (const auto axis : {MorphMap::Axis::X, MorphMap::Axis::Y})
            EXPECT_FALSE(host->map().getStripBounds(axis).intersects(inMap));

        host->clickDot(1);
        host->moveRing(0.4f, 0.4f);
        EXPECT_FALSE(host->curve().isMarkerDotAllowed());
        button.setToggleState(true, juce::sendNotificationSync);
        ASSERT_TRUE(host->curve().hasReferenceLine());
        EXPECT_TRUE(host->curve().isMarkerDotAllowed()) << "the playhead's dot rides the dashed line";
        const auto blend = host->adapter->blendCurve();
        const auto& dashed = *host->curve().getReferenceLine();
        for (float x = 0.03f; x < 1.0f; x += 0.1f) {
            const auto on = dashed.playheadForX((double)x);
            EXPECT_NEAR(dashed.valueAt(on.segment, on.progress), blend.evaluate(x), 1.0e-3f);
        }
        if (lfo)
            EXPECT_TRUE(host->morph().getNameLine().isNoteShown());

        ModuleComponent rebuilt(host->node->getProcessor(), host->node->nodeID, host->editor, &host->undo);
        EXPECT_TRUE(rebuilt.getMorphCard()->getBlendLineButton().getToggleState());

        host->clickRing();
        EXPECT_FALSE(host->curve().hasReferenceLine()) << "the blend itself is on screen";
        host->clickDot(1);
        button.setToggleState(false, juce::sendNotificationSync);
        EXPECT_FALSE(host->curve().hasReferenceLine());
        EXPECT_FALSE(dynamic_cast<ModuleBase*>(host->node->getProcessor())->getCardViewState().showBlendLine);
    }
}

TEST_F(ModuleComponentTest, TheBlendLineButtonGreysWithOneShapeAndWithTheCurveHidden) {
    auto filter = makeMorphHost(false, false);
    auto& button = filter->morph().getBlendLineButton();
    EXPECT_TRUE(button.isEnabled());
    EXPECT_TRUE(button.getTooltip().startsWith("Show Blend Line")) << button.getTooltip();
    filter->morph().getCurveToggle().setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(button.isEnabled());
    EXPECT_TRUE(button.getTooltip().contains("Show Curve"));

    auto lfo = makeMorphHost(true, false);
    lfo->controller().deleteShape(2);
    lfo->controller().deleteShape(1);
    lfo->morph().getToggle().setToggleState(true, juce::sendNotificationSync);
    EXPECT_FALSE(lfo->morph().getBlendLineButton().isEnabled());
}

TEST_F(ModuleComponentTest, TabReadsTheNameLineTheCurveTheButtonsTheMapThenTheBlendLine) {
    auto host = makeMorphHost(true, false);
    host->clickDot(0); // Edit, Pick and the map follow in reading order
    auto& morph = host->morph();
    const juce::Component* order[] = {&morph.getNameLine(),       &host->curve(),     &morph.getEditButton(),
                                      &morph.getPickButton(),     &morph.getToggle(), &host->map(),
                                      &morph.getBlendLineButton()};
    const auto before = [](const juce::Component& a, const juce::Component& b) {
        return a.getY() != b.getY() ? a.getY() < b.getY() : a.getX() < b.getX();
    };
    for (size_t i = 1; i < std::size(order); ++i)
        EXPECT_TRUE(before(*order[i - 1], *order[i])) << "stop " << i;
}
