// ModuleComponentMorphDirectionsTests.cpp -- Morph 4, 5 and 6 on the Filter and LFO cards: the + pill, its knob and
// bar, what the bars set (the selected shape, else the position), removing a direction, and greying without enough
// shapes.
#include "../../../Macros/MacroContainer/MacroContainerTestHelpers.h"
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "MorphDirectionsTestRig.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardHeightGlide.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"

using namespace synth::ui;
using namespace morph_directions_test;

TEST_F(ModuleComponentTest, TheAddDirectionPillIsGreyedWithAReasonUntilTheMapHasFiveShapes) {
    DirectionRig rig(4);
    ASSERT_NE(rig.addButton(), nullptr);
    auto& add = *rig.addButton();
    EXPECT_TRUE(add.isVisible());
    EXPECT_FALSE(add.isEnabled());
    EXPECT_EQ(add.getTitle(), "Add Morph 4");
    EXPECT_TRUE(add.getTooltip().contains("Morph 4 needs 5 shapes"));

    *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(rig.module, "morph3d")) = false;
    rig.card->timerCallback();
    EXPECT_FALSE(add.isVisible()) << "directions belong to 3D";
}

TEST_F(ModuleComponentTest, AddingADirectionShowsItsKnobAndBarAsOneUndoStep) {
    for (const bool lfo : {true, false}) {
        DirectionRig rig(5, lfo);
        EXPECT_FALSE(rig.knobShown("Morph 4"));
        EXPECT_TRUE(rig.map().getStripBounds(MorphMap::Axis::Morph4).isEmpty());
        const int serial = rig.undo.getEditSerial();

        rig.pressAdd();
        EXPECT_TRUE(rig.on("morph4d"));
        EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
        EXPECT_TRUE(rig.knobShown("Morph 4"));
        EXPECT_TRUE(rig.knob("Morph 4")->isEnabled());
        EXPECT_FALSE(rig.map().getStripBounds(MorphMap::Axis::Morph4).isEmpty());
        EXPECT_GT(rig.map().getStripBounds(MorphMap::Axis::Morph4).getX(),
                  rig.map().getStripBounds(MorphMap::Axis::Z).getRight());
        EXPECT_EQ(rig.addButton()->getTitle(), "Add Morph 5");
        EXPECT_FALSE(rig.addButton()->isEnabled()) << "Morph 5 needs six shapes";
        ASSERT_NE(rig.stop("morphStrip4"), nullptr);
        EXPECT_TRUE(rig.stop("morphStrip4")->isVisible());
    }
}

TEST_F(ModuleComponentTest, TheBarsSetTheSelectedShapesPlaceElseThePositions) {
    DirectionRig rig(5);
    rig.pressAdd();
    auto& map = rig.map();
    auto* lfo = static_cast<LFOModule*>(rig.module);
    EXPECT_EQ(map.getBarsCaption(), "Bars: Position");
    auto* bar = rig.stop("morphStrip4");
    ASSERT_NE(bar, nullptr);

    EXPECT_TRUE(bar->keyPressed(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_GT(findParameterByID(lfo, "morph4")->getValue(), 0.5f) << "the ring's place is the Morph 4 knob";

    click(map, map.getDotCentre(1));
    const auto name = juce::String(lfo->getCustomShapes().shapes[1].name);
    EXPECT_TRUE(map.getBarsCaption().startsWith("Bars: "));
    EXPECT_NE(map.getBarsCaption(), "Bars: Position");
    const float ring = findParameterByID(lfo, "morph4")->getValue();
    const auto at = map.getStripBounds(MorphMap::Axis::Morph4);
    click(map, {at.getCentreX(), at.getY() + 1.0f});

    const auto& position = lfo->getCustomShapes().shapes[1].position;
    ASSERT_GE(position.size(), 4u);
    EXPECT_GT(position[3], 0.95f);
    EXPECT_EQ(findParameterByID(lfo, "morph4")->getValue(), ring)
        << "the dot's place, not the knob " << map.getSelected() << " " << at.toString();
    EXPECT_TRUE(rig.stop("morphStrip4")->getTitle().contains("Morph 4"));
}

TEST_F(ModuleComponentTest, RemovingADirectionFromItsBarsMenuKeepsTheShapesValues) {
    DirectionRig rig(5);
    rig.pressAdd();
    auto* lfo = static_cast<LFOModule*>(rig.module);
    auto shapes = lfo->getCustomShapes();
    shapes.shapes[0].position = {0.2f, 0.2f, 0.5f, 0.9f};
    lfo->setCustomShapes(shapes);
    rig.card->timerCallback();

    juce::PopupMenu captured;
    rig.card->setShowContextMenuHookForTest([&](juce::PopupMenu& m) { captured = m; });
    auto& map = rig.map();
    map.mouseDown(
        press(map, map.getStripBounds(MorphMap::Axis::Morph4).getCentre(), juce::ModifierKeys::rightButtonModifier));
    const int serial = rig.undo.getEditSerial();
    ASSERT_TRUE(runItem(captured, "Remove this direction"));
    rig.settle();

    EXPECT_FALSE(rig.on("morph4d"));
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    EXPECT_FALSE(rig.knobShown("Morph 4"));
    EXPECT_EQ(lfo->getCustomShapes().shapes[0].position[3], 0.9f);
    EXPECT_EQ(rig.addButton()->getTitle(), "Add Morph 4");
}

TEST_F(ModuleComponentTest, ADirectionWithTooFewShapesLeftIsGreyedWithTheReason) {
    DirectionRig rig(5);
    rig.pressAdd();
    auto* lfo = static_cast<LFOModule*>(rig.module);
    auto& graph = rig.engine.getGraph();
    const auto source = graph.addNode(std::make_unique<LFOModule>());
    const juce::AudioProcessorGraph::Connection cable{{source->nodeID, 0},
                                                      {rig.node->nodeID, LFOModule::kMorph4Channel}};
    ASSERT_TRUE(graph.addConnection(cable));
    auto shapes = lfo->getCustomShapes();
    shapes.shapes.resize(4);
    lfo->setCustomShapes(shapes);
    rig.settle();

    EXPECT_TRUE(rig.on("morph4d")) << "removing a shape never switches the direction off";
    EXPECT_TRUE(graph.isConnected(cable)) << "nor unplugs its cable";
    ASSERT_TRUE(rig.knobShown("Morph 4"));
    EXPECT_FALSE(rig.knob("Morph 4")->isEnabled());
    EXPECT_TRUE(rig.knob("Morph 4")->getTooltip().contains("needs 5 shapes"));
    EXPECT_EQ(rig.map().getActiveDirections(), 0u);
    ASSERT_NE(rig.stop("morphStrip4"), nullptr);
    EXPECT_TRUE(rig.stop("morphStrip4")->getTitle().contains("needs 5 shapes"));
}

TEST_F(ModuleComponentTest, TheSelectionHaloSitsOnTheSelectedDotElseOnTheRing) {
    DirectionRig rig(5);
    auto& map = rig.map();
    // 9 px right of a centre is on the selection halo and off the dot or ring inside it.
    const auto haloPixel = [&map](juce::Point<float> centre) {
        const auto image = map.createComponentSnapshot(map.getLocalBounds(), true, 4.0f);
        return image.getPixelAt(juce::roundToInt((centre.x + 9.0f) * 4.0f), juce::roundToInt(centre.y * 4.0f));
    };

    click(map, map.getDotCentre(1));
    const auto dotWithHalo = haloPixel(map.getDotCentre(1));
    const auto ringWithout = haloPixel(map.getCursorCentre());
    click(map, map.getCursorCentre());
    ASSERT_TRUE(map.isCursorSelected());
    EXPECT_NE(haloPixel(map.getDotCentre(1)), dotWithHalo);
    EXPECT_NE(haloPixel(map.getCursorCentre()), ringWithout);

    // Flat, the selection still decides what the curve shows, so the halo marks it there too.
    *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(rig.module, "morph3d")) = false;
    rig.settle();
    click(map, map.getDotCentre(1));
    const auto flatDotWithHalo = haloPixel(map.getDotCentre(1));
    const auto flatRingWithout = haloPixel(map.getCursorCentre());
    click(map, map.getCursorCentre());
    ASSERT_TRUE(map.isCursorSelected());
    EXPECT_NE(haloPixel(map.getDotCentre(1)), flatDotWithHalo);
    EXPECT_NE(haloPixel(map.getCursorCentre()), flatRingWithout);
}

// The Filter card gains a knob column with Morph 6. Its edge travels with the neighbour it pushes, never over it.
TEST_F(ModuleComponentTest, ACardWidenedByADirectionNeverOverlapsTheNeighbourItPushes) {
    FadeAnimateGuard animate;
    // The knob swap motion runs too, as on screen: it must not fight the ride.
    synth::CardBody::setAnimateSwapOffScreenForTest(true);
    const juce::ScopeGuard swapOff{[] { synth::CardBody::setAnimateSwapOffScreenForTest(false); }};
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    undo.setGraphEditor(&editor);
    editor.setSize(3200, 2400);
    editor.getCardGlideForTest().setForceAnimateForTest(true);

    auto owned = std::make_unique<FilterModule>();
    auto* filter = owned.get();
    auto shapes = synth::CustomFilterShapes::defaultShapes();
    while (shapes.shapes.size() < 7)
        shapes.shapes.push_back(shapes.shapes.front());
    spread(shapes.shapes);
    filter->setCustomShapes(shapes);
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) =
        FilterModule::kCustomTypeIndex;
    auto set = [&](const char* id, bool on) {
        auto* param = findParameterByID(filter, id);
        param->beginChangeGesture();
        param->setValueNotifyingHost(on ? 1.0f : 0.0f);
        param->endChangeGesture();
        synth::test::flushMessageQueue();
    };
    for (const char* id : {"morph3d", "morph4d", "morph5d"})
        *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(filter, id)) = true;
    const auto filterId = addModuleAt(editor, engine, std::move(owned), 200, 200);
    auto* card = findComponent(editor, filterId);
    const int narrow = card->getWidth();
    const auto nextId = addModuleAt(editor, engine, std::make_unique<LFOModule>(), card->getRight() + 16, card->getY());
    card = findComponent(editor, filterId);
    auto* next = findComponent(editor, nextId);
    card->timerCallback();
    synth::test::flushMessageQueue();
    card->heightGlideForTest().finish();
    editor.finishCardGlideForTest();
    ASSERT_GE(next->getX(), card->getRight());

    // What stands at the right end (the mode row's pills and the Out lane) keeps its distance from the drawn edge.
    std::vector<juce::Component*> anchored;
    for (auto* child : card->getChildren()) {
        auto* toggle = dynamic_cast<juce::ToggleButton*>(child);
        if (child->getComponentID() == "Mix" || child->getComponentID() == "Pan" ||
            child->getComponentID() == "Level" || child->getComponentID() == "Filter Type" ||
            (toggle != nullptr && toggle->getButtonText() == "Poly"))
            anchored.push_back(child);
    }
    ASSERT_EQ(anchored.size(), 5u);
    const auto fromRight = [&] {
        std::vector<int> distances;
        for (auto* part : anchored)
            distances.push_back(card->getWidth() - part->getX());
        return distances;
    };
    const auto resting = fromRight();

    for (const auto& [id, on] :
         {std::pair<const char*, bool>{"morph6d", true}, {"morph6d", false}, {"morph3d", false}, {"morph3d", true}}) {
        SCOPED_TRACE(juce::String(id) + (on ? " on" : " off"));
        const int from = card->getWidth();
        set(id, on);
        for (auto* part : anchored) // it only rides the edge: the swap motion must not hide it and grow it back in
            EXPECT_FALSE(card->getCardBody()->isHeldBySwap(*part)) << part->getComponentID();
        for (const auto& ghost : card->getCardBody()->swapGhostRectsForTest())
            for (auto* part : anchored)
                EXPECT_FALSE(ghost.toNearestInt().intersects(part->getBounds()))
                    << "a swap picture over " << part->getComponentID();
        const double ms = synth::CardHeightGlide::durationMs();
        for (const double at : {0.0, 0.2, 0.5, 0.8}) {
            card->heightGlideForTest().stepForTest(at * ms);
            editor.getCardGlide().applyTweenAt(synth::ui::easeOutCubic(static_cast<float>(at)));
            auto drawn = editor.getCardGlide().currentRectFor(next);
            if (drawn.isEmpty())
                drawn = next->getBounds();
            EXPECT_LE(card->getRight(), drawn.getX()) << "at " << at << " of the glide";
            EXPECT_EQ(fromRight(), resting) << "the right end rides the edge, at " << at << " of the glide";
            for (auto* part : card->getChildren()) { // a knob the lane still stands on is not seen through it
                auto* knob = dynamic_cast<juce::Slider*>(part);
                if (knob == nullptr || !knob->isVisible() || knob->getAlpha() <= 0.0f)
                    continue;
                for (auto* lane : anchored)
                    if (lane->getComponentID() == "Mix" || lane->getComponentID() == "Level") {
                        if (knob != lane) {
                            EXPECT_LT(knob->getBounds().getIntersection(lane->getBounds()).getWidth(),
                                      knob->getWidth() / 2)
                                << knob->getComponentID() << " shows under " << lane->getComponentID();
                        }
                    }
            }
            if (at == 0.0)
                EXPECT_EQ(card->getWidth(), from) << "the first frame is still the old width";
        }
        card->heightGlideForTest().stepForTest(1000.0);
        editor.finishCardGlideForTest();
        EXPECT_NE(card->getWidth(), from);
        if (juce::String(id) == "morph6d")
            EXPECT_EQ(card->getWidth() > narrow, on);
        card->getCardBody()->stepSwapMotionForTest(1.0e6); // so the next change's pictures are its own
        EXPECT_EQ(fromRight(), resting) << "landed";
        for (auto* part : card->getChildren())
            if (auto* knob = dynamic_cast<juce::Slider*>(part); knob != nullptr && knob->isVisible())
                EXPECT_EQ(knob->getAlpha(), 1.0f) << knob->getComponentID();
        EXPECT_LE(card->getRight(), next->getX());
    }
}

// Removing a direction moves the whole response at once: the picture eases there, and back again.
TEST_F(ModuleComponentTest, SwitchingADirectionEasesTheFilterResponseInsteadOfSnapping) {
    FadeAnimateGuard animate;
    FilterModule filter;
    auto shapes = synth::CustomFilterShapes::defaultShapes();
    while (shapes.shapes.size() < 5)
        shapes.shapes.push_back(shapes.shapes.front());
    spread(shapes.shapes);
    for (size_t i = 0; i < shapes.shapes.size(); ++i)
        shapes.shapes[i].position = {shapes.shapes[i].position[0], shapes.shapes[i].position[1], 0.5f,
                                     i % 2 == 0 ? 1.0f : 0.0f};
    filter.setCustomShapes(shapes);
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&filter, "filterType")) =
        FilterModule::kCustomTypeIndex;
    auto set = [&](const char* id, float value) { findParameterByID(&filter, id)->setValueNotifyingHost(value); };
    set("morph3d", 1.0f);
    set("morph4d", 1.0f);
    set("morph4", 1.0f);

    FrequencyResponseComponent view(filter);
    view.setSize(300, 150);
    view.tick();
    const auto plot = [&] {
        std::vector<float> db;
        for (int i = 0; i < 1024; ++i)
            db.push_back(view.getMagnitudeDbForTest(i));
        return db;
    };
    auto& ease = view.getDirectionEaseForTest();
    EXPECT_FALSE(ease.isRunning()) << "the first picture is not a change";

    for (const float on : {0.0f, 1.0f}) {
        SCOPED_TRACE(on > 0.5f ? "brought back" : "removed");
        const auto before = plot();
        set("morph4d", on);
        view.tick();
        ASSERT_TRUE(ease.isRunning());
        const auto first = plot();
        ease.stepForTest(80.0);
        const auto mid = plot();
        ease.stepForTest(1000.0);
        const auto after = plot();
        size_t far = 0;
        for (size_t i = 1; i < before.size(); ++i)
            if (std::abs(after[i] - before[i]) > std::abs(after[far] - before[far]))
                far = i;
        ASSERT_GT(std::abs(after[far] - before[far]), 1.0f) << "the removal must change the curve";
        EXPECT_FLOAT_EQ(first[far], before[far]) << "the first frame is what was drawn";
        EXPECT_GT(mid[far], std::min(before[far], after[far]));
        EXPECT_LT(mid[far], std::max(before[far], after[far]));
    }
}

// Keyboard focus and the selection halo stay on one dot when an undo brings a deleted one back.
TEST_F(ModuleComponentTest, FocusOnADotFollowsTheSelectionToADotAnUndoBringsBack) {
    MorphMap map;
    map.setSize(240, 200);
    map.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
    map.setVisible(true);
    const std::vector<MorphMap::Dot> all{{"A", 0.2f, 0.2f}, {"B", 0.8f, 0.2f}, {"C", 0.5f, 0.8f}};
    map.setDots({all[0], all[1]});
    map.getDotStop(1)->grabKeyboardFocus();
    if (!map.getDotStop(1)->hasKeyboardFocus(false))
        GTEST_SKIP() << "no keyboard focus on this machine";

    map.setDots(all, true);
    EXPECT_EQ(map.getSelected(), 2);
    EXPECT_TRUE(map.getDotStop(2)->hasKeyboardFocus(false)) << "the ring is on the dot that has the halo";

    // Deleting the selected dot leaves the ring selected with the keys on it; the undo takes both back to the dot.
    map.setDots({all[0], all[1]});
    ASSERT_TRUE(map.isCursorSelected());
    map.getCursorStop()->grabKeyboardFocus();
    map.setDots(all, true);
    EXPECT_EQ(map.getSelected(), 2);
    EXPECT_TRUE(map.getDotStop(2)->hasKeyboardFocus(false)) << "an arrow key now moves the dot that is selected";

    // Focus that is not on a dot is not taken.
    map.setDots({all[0], all[1]});
    map.grabKeyboardFocus();
    map.setDots(all, true);
    EXPECT_TRUE(map.hasKeyboardFocus(false));
    map.removeFromDesktop();
}
