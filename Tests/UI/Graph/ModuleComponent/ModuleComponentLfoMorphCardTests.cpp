// ModuleComponentLfoMorphCard tests: the LFO card's Custom shape with several shapes -- the morph map appearing from
// two shapes up, its sliders and cursor driven by real mouse events, Morph X / Y cables landing on the knobs, the Edit
// shapes button and the double-clicks opening the shape editor, the curve editor following the shape nearest the
// cursor, and the shared fade path. The Filter's card is covered in ModuleComponentMorphShapesCardTests.cpp. The Custom
// Filter card's layout (and the LFO's Custom morph section) is here too, below the LFO tests.
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../ModuleViews/CurveEditor/CurveEditorTestHelpers.h"
#include "../../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLanes.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeEditorWindow.h"
#include "UI/ModuleViews/ShapeEditor/ShapePicker.h"
#include <algorithm>
#include <functional>
#include <map>
#include <set>

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

struct LfoCardRig {
    AudioEngine engine;
    LFOModule* lfo = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    /** `shapes` shapes laid on the diagonal (the first at the corner), the card on the Custom shape. */
    explicit LfoCardRig(int shapes = 3, bool custom = true) {
        lfo = new LFOModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
        synth::LfoCustomShapes list;
        for (int i = 0; i < shapes; ++i) {
            const float t = shapes > 1 ? (float)i / (float)(shapes - 1) : 0.5f;
            list.shapes.push_back({"s" + juce::String(i),
                                   synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                                   {t * 0.8f + 0.1f, t * 0.8f + 0.1f}});
        }
        lfo->setCustomShapes(list);
        card = std::make_unique<ModuleComponent>(lfo, node->nodeID, editor, &undo);
        if (custom)
            setShape(LFOModule::kCustomShapeIndex);
    }

    void setShape(int index) {
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(lfo, "shape")) = index;
        card->timerCallback(); // the card reads the shape on its gated tick
        card->getCardBody()->flushPendingConditionUpdate();
    }
    void setMorph(float x, float y) {
        *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(lfo, "morphX")) = x;
        *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(lfo, "morphY")) = y;
        card->timerCallback();
    }
    MorphShapesCard& morph() { return *card->getMorphCard(); }
    MorphMap& map() { return morph().getMap(); }
    juce::Slider* knob(const juce::String& name) {
        for (auto* child : card->getChildren())
            if (auto* s = dynamic_cast<juce::Slider*>(child))
                if (s->getComponentID() == name)
                    return s;
        return nullptr;
    }
    bool knobShown(const juce::String& name) {
        auto* s = knob(name);
        return s != nullptr && s->isVisible();
    }
    CurveEditorComponent* curve() {
        for (auto* child : card->getChildren())
            if (auto* c = dynamic_cast<CurveEditorComponent*>(child))
                return c;
        return nullptr;
    }
};

juce::MouseEvent mouseOn(juce::Component& c, juce::Point<float> p, bool dragged = false, juce::Point<float> down = {}) {
    return makeCurveMouseEvent(c, p, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), dragged,
                               dragged ? down : p);
}

/** Captures the editors the card opens instead of showing real windows. */
struct WindowCapture {
    std::vector<std::unique_ptr<ShapeListEditor>> opened;
    WindowCapture() {
        test_hooks::shapeEditorWindowHookForTest() = [this](std::unique_ptr<ShapeListEditor> e) {
            opened.push_back(std::move(e));
        };
    }
    ~WindowCapture() { test_hooks::shapeEditorWindowHookForTest() = nullptr; }
};

} // namespace

// Regression test for FRO943: the toggle is drawn as a pill, not a tick box.
TEST_F(ModuleComponentTest, LfoShowMorphMapToggleHasThePillStyle) {
    LfoCardRig rig;
    EXPECT_TRUE((bool)rig.morph().getToggle().getProperties()[synth::theme::AppLookAndFeel::kTogglePillProperty]);
}

TEST_F(ModuleComponentTest, LfoMorphMapAppearsWithSeveralShapesAndNotWithOne) {
    LfoCardRig several(3);
    EXPECT_TRUE(several.map().isVisible());
    EXPECT_TRUE(several.morph().getToggle().getToggleState());
    EXPECT_TRUE(several.morph().getEditButton().isVisible());
    EXPECT_TRUE(several.knobShown("Morph X")) << "the knobs show beside the map";
    EXPECT_TRUE(several.knobShown("Morph Y"));
    EXPECT_TRUE(several.card->getLocalBounds().contains(several.map().getBounds()));
    EXPECT_GT(several.map().getY(), several.curve()->getBottom()) << "the map sits under the curve editor";

    LfoCardRig single(1);
    EXPECT_FALSE(single.map().isVisible());
    EXPECT_FALSE(single.morph().getToggle().getToggleState());
    EXPECT_TRUE(single.morph().getEditButton().isVisible()) << "Edit shapes is there with one shape too";
    EXPECT_TRUE(single.knobShown("Morph X"));
    EXPECT_TRUE(single.knobShown("Morph Y"));
}

TEST_F(ModuleComponentTest, LfoMorphPartsAreAbsentOutsideCustomAndTheCardKeepsItsHeight) {
    LfoCardRig rig(3, false);
    const int sineHeight = rig.card->getHeight();
    EXPECT_FALSE(rig.map().isVisible());
    EXPECT_FALSE(rig.morph().getEditButton().isVisible());
    EXPECT_FALSE(rig.morph().getToggle().isVisible());
    EXPECT_FALSE(rig.knobShown("Morph X"));

    rig.setShape(LFOModule::kCustomShapeIndex);
    EXPECT_TRUE(rig.map().isVisible());
    EXPECT_GT(rig.card->getHeight(), sineHeight);
    rig.setShape(0);
    EXPECT_FALSE(rig.map().isVisible());
    EXPECT_FALSE(rig.morph().getToggle().isVisible());
    EXPECT_EQ(rig.card->getHeight(), sineHeight) << "back to a built-in shape: exactly the old card";
}

TEST_F(ModuleComponentTest, LfoShowMorphMapToggleShowsAndHidesOnlyTheMapAndIsRemembered) {
    LfoCardRig rig;
    auto& toggle = rig.morph().getToggle();
    toggle.setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(rig.map().isVisible());
    EXPECT_TRUE(rig.knobShown("Morph X"));
    EXPECT_TRUE(rig.knobShown("Morph Y"));
    ASSERT_TRUE(rig.lfo->getCardViewState().showMorphMap.has_value());
    EXPECT_FALSE(*rig.lfo->getCardViewState().showMorphMap);

    toggle.setToggleState(true, juce::sendNotificationSync);
    EXPECT_TRUE(rig.map().isVisible());
    EXPECT_TRUE(rig.knobShown("Morph X"));

    toggle.setToggleState(false, juce::sendNotificationSync);
    ModuleComponent rebuilt(rig.lfo, rig.node->nodeID, rig.editor, &rig.undo);
    EXPECT_FALSE(rebuilt.getMorphCard()->getMap().isVisible()) << "a rebuilt card keeps the choice";
}

TEST_F(ModuleComponentTest, LfoMapSlidersSetMorphXAndYWithOneGestureEach) {
    LfoCardRig rig;
    auto& map = rig.map();
    for (const auto axis : {MorphMap::Axis::X, MorphMap::Axis::Y}) {
        const int serial = rig.undo.getEditSerial();
        const auto from = map.getStripBounds(axis).getCentre();
        const auto to =
            axis == MorphMap::Axis::X ? from + juce::Point<float>(60.0f, 0.0f) : from - juce::Point<float>(0.0f, 40.0f);
        map.mouseDown(mouseOn(map, from));
        map.mouseDrag(mouseOn(map, to, true, from));
        map.mouseUp(mouseOn(map, to, true, from));
        EXPECT_EQ(rig.undo.getEditSerial(), serial + 1) << "one drag is one undo step";
    }
    EXPECT_GT(rig.lfo->getCurrentMorphX(), 0.5f);
    EXPECT_LT(rig.lfo->getCurrentMorphY(), 0.5f) << "the map's y runs downwards, so dragging up lowers Y";
}

TEST_F(ModuleComponentTest, LfoDraggingTheMapCursorSetsMorphWithOneGestureAndUndoStep) {
    LfoCardRig rig;
    auto& map = rig.map();
    const int serial = rig.undo.getEditSerial();
    const auto from = map.getCursorCentre();
    const auto to = map.toPixels(0.8f, 0.2f);
    map.mouseDown(mouseOn(map, from));
    map.mouseDrag(mouseOn(map, to, true, from));
    map.mouseUp(mouseOn(map, to, true, from));
    EXPECT_NEAR(rig.lfo->getCurrentMorphX(), 0.8f, 0.02f);
    EXPECT_NEAR(rig.lfo->getCurrentMorphY(), 0.2f, 0.02f);
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    rig.undo.undo();
    EXPECT_NEAR(rig.lfo->getCurrentMorphX(), 0.5f, 0.02f);
}

TEST_F(ModuleComponentTest, LfoMorphCablesLandOnTheKnobsWhetherTheMapShowsOrNot) {
    LfoCardRig rig;
    for (const bool mapShown : {true, false}) {
        rig.morph().getToggle().setToggleState(mapShown, juce::sendNotificationSync);
        for (const auto& [axis, channel, name] :
             {std::tuple{MorphMap::Axis::X, LFOModule::kMorphXChannel, "Morph X"},
              std::tuple{MorphMap::Axis::Y, LFOModule::kMorphYChannel, "Morph Y"}}) {
            SCOPED_TRACE(juce::String(name) + (mapShown ? ", map shown" : ", map hidden"));
            const auto onStrip =
                (rig.map().getStripBounds(axis).getCentre() + rig.map().getPosition().toFloat()).roundToInt();
            EXPECT_FALSE(rig.card->getModTargetPortForPoint(onStrip).has_value()) << "a slider takes no drop";
            auto* knob = rig.knob(name);
            ASSERT_TRUE(knob != nullptr && knob->isVisible());
            const auto port = rig.card->getModTargetPortForPoint(knob->getBounds().getCentre());
            ASSERT_TRUE(port.has_value());
            EXPECT_EQ(port->index, channel);
            const auto anchor = rig.card->getModTargetKnobAnchor(channel);
            ASSERT_TRUE(anchor.has_value());
            EXPECT_LT(anchor->getDistanceFrom(knob->getBounds().getCentre().toFloat()), (float)knob->getWidth());
        }
    }
}

TEST_F(ModuleComponentTest, LfoEditShapesButtonAndDoubleClicksOpenTheWindowOnTheNearestShape) {
    LfoCardRig rig;
    WindowCapture capture;
    auto& map = rig.map();

    ASSERT_TRUE(map.onEditDot);
    map.onEditDot(2); // the dot menu's Edit item
    ASSERT_EQ(capture.opened.size(), 1u);
    EXPECT_EQ(capture.opened.back()->getSelected(), 2);
    EXPECT_EQ(capture.opened.back()->getWindowTitle(), "LFO shapes: " + rig.card->cardTitle());

    rig.setMorph(0.85f, 0.88f);
    rig.morph().getEditButton().onClick();
    ASSERT_EQ(capture.opened.size(), 2u);
    EXPECT_EQ(capture.opened.back()->getSelected(), 2) << "the shape nearest the cursor";
    rig.setMorph(0.1f, 0.1f);
    rig.morph().getEditButton().onClick();
    ASSERT_EQ(capture.opened.size(), 3u);
    EXPECT_EQ(capture.opened.back()->getSelected(), 0);

    auto* curve = rig.curve();
    ASSERT_NE(curve, nullptr);
    const auto spot = curve->getLocalBounds().toFloat().getCentre() + juce::Point<float>(10.0f, -30.0f);
    const auto points = rig.lfo->getCustomShapes().shapes[0].curve.points.size();
    curve->mouseDoubleClick(mouseOn(*curve, spot));
    ASSERT_EQ(capture.opened.size(), 4u) << "a double-click on the curve view opens the window with several shapes";
    EXPECT_EQ(capture.opened.back()->getSelected(), 0);
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[0].curve.points.size(), points) << "and adds no point";
}

TEST_F(ModuleComponentTest, LfoDoubleClickOnTheCurveStillAddsAPointWithOneShape) {
    LfoCardRig rig(1);
    WindowCapture capture;
    auto* curve = rig.curve();
    ASSERT_NE(curve, nullptr);
    const auto spot = curve->getLocalBounds().toFloat().getCentre() + juce::Point<float>(10.0f, -30.0f);
    const auto points = rig.lfo->getCustomWave().points.size();
    curve->mouseDoubleClick(mouseOn(*curve, spot));
    EXPECT_TRUE(capture.opened.empty());
    EXPECT_EQ(rig.lfo->getCustomWave().points.size(), points + 1);
}

TEST_F(ModuleComponentTest, LfoCurveEditorFollowsTheShapeNearestTheCursorAndEditsIt) {
    LfoCardRig rig;
    rig.lfo->setCustomShapeCurve(2, synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Square));
    rig.card->timerCallback();
    rig.setMorph(0.1f, 0.1f);
    EXPECT_EQ(rig.curve()->getModel().getNumNodes(), (int)rig.lfo->getCustomShapes().shapes[0].curve.points.size());

    rig.setMorph(0.9f, 0.9f);
    EXPECT_EQ(rig.curve()->getModel().getNumNodes(), (int)rig.lfo->getCustomShapes().shapes[2].curve.points.size())
        << "the small editor now shows the Square shape";
    EXPECT_NE(rig.curve()->getDescription().indexOfIgnoreCase("s2"), -1);

    const auto first = rig.lfo->getCustomShapes().shapes[0].curve;
    rig.card->applyLfoWaveTool(0); // Invert: edits the shape under the cursor only
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[0].curve, first);
    EXPECT_NE(rig.lfo->getCustomShapes().shapes[2].curve,
              synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Square));
}

TEST_F(ModuleComponentTest, LfoShowingAndHidingTheMapGoesThroughTheSharedFadePathAndEasesTheHeight) {
    LfoCardRig rig;
    FadeAnimateGuard guard;
    auto& toggle = rig.morph().getToggle();
    const int shown = rig.card->getHeight();

    toggle.setToggleState(false, juce::sendNotificationSync);
    EXPECT_TRUE(rig.map().isVisible()) << "the map stays while it fades out";
    const int atStart = rig.card->getHeight();
    FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(rig.map().getAlpha(), 0.5f, 0.05f);
    const int mid = rig.card->getHeight();
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(rig.map().isVisible());
    const int hidden = rig.card->getHeight();
    EXPECT_NE(hidden, shown);
    EXPECT_NE(mid, hidden) << "the height eases through the fade, it does not jump to its end";
    EXPECT_NE(mid, atStart);
    EXPECT_TRUE(rig.knobShown("Morph X"));

    toggle.setToggleState(true, juce::sendNotificationSync);
    EXPECT_NEAR(rig.map().getAlpha(), 0.0f, 0.05f) << "frame 0 is the first fade frame";
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(rig.card->getHeight(), shown);
    EXPECT_TRUE(rig.knobShown("Morph X"));
}

// A right-click on a map slider, on the card or in its window, opens the
// Morph knob's usual menu for that slider's parameter, and the card's own dot menu still has Edit.
TEST_F(ModuleComponentTest, LfoSliderRightClickOnTheCardAndInTheWindowOpenTheSameKnobMenuAndTheCardDotMenuKeepsEdit) {
    LfoCardRig rig;
    CapturedMenu captured;
    rig.card->setShowContextMenuHookForTest([&](juce::PopupMenu& m) { captured.capture(m); });
    juce::String automated;
    rig.editor.onAutomateParameterRequested = [&](juce::AudioProcessorGraph::NodeID, const juce::String& id) {
        automated = id;
    };
    std::vector<std::unique_ptr<ShapeListEditor>> opened;
    test_hooks::shapeEditorWindowHookForTest() = [&](std::unique_ptr<ShapeListEditor> e) {
        opened.push_back(std::move(e));
    };
    rig.morph().openEditor(0);
    test_hooks::shapeEditorWindowHookForTest() = nullptr;
    ASSERT_EQ(opened.size(), 1u);
    MorphMap& windowMap = opened.back()->getMap();
    const auto rightClick = [](juce::Component& c, juce::Point<float> p) { return curveRightClick(c, p); };

    for (const auto& [axis, id] : {std::pair{MorphMap::Axis::X, "morphX"}, std::pair{MorphMap::Axis::Y, "morphY"}}) {
        const auto expected = "Automate '" + findParameterByID(rig.lfo, id)->getName(100) + "'";
        for (MorphMap* map : {&rig.map(), &windowMap}) {
            captured.items.clear();
            automated.clear();
            map->mouseDown(rightClick(*map, map->getStripBounds(axis).getCentre()));
            ASSERT_GE(captured.items.size(), 2u) << id;
            EXPECT_EQ(captured.items[1], expected.toStdString()) << "after the Modulate item";
            ASSERT_TRUE(captured.run(expected));
            EXPECT_EQ(automated, id) << (map == &windowMap ? "window" : "card");
        }
    }

    captured.items.clear();
    rig.map().mouseDown(rightClick(rig.map(), rig.map().getDotCentre(0)));
    ASSERT_FALSE(captured.items.empty());
    EXPECT_EQ(captured.items.front(), "Edit") << "the card's dot menu keeps Edit";
}

using namespace synth::ui;
using namespace synth::ui::test;
using synth::shapes::ShapeKind;
using synth::shapes::ShapeLibrary;

namespace {

struct TempLibrary {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("shape-picker-" + juce::Uuid().toDashedString());
    TempLibrary() { ShapeLibrary::shared().setRootForTest(dir); }
    ~TempLibrary() {
        ShapeLibrary::shared().setRootForTest({});
        dir.deleteRecursively();
    }
};

struct PickerRig {
    AudioEngine engine;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;
    CapturedMenu captured;

    MorphShapesCard& morph() { return *card->getMorphCard(); }

    void captureMenus() {
        card->setShowContextMenuHookForTest([this](juce::PopupMenu& m) { captured.capture(m); });
    }
    /** The menu item whose text is `title`, or null. */
    bool hasThumbnail(const juce::String& title) {
        juce::PopupMenu::MenuItemIterator it(captured.menu, false);
        while (it.next())
            if (it.getItem().text == title)
                return it.getItem().customComponent != nullptr;
        return false;
    }
};

struct FilterPickerRig : PickerRig {
    FilterModule* filter = nullptr;
    FilterPickerRig() {
        filter = new FilterModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(filter));
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) =
            FilterModule::kCustomTypeIndex;
        card = std::make_unique<ModuleComponent>(filter, node->nodeID, editor, &undo);
        card->timerCallback();
        captureMenus();
    }
};

struct LfoPickerRig : PickerRig {
    LFOModule* lfo = nullptr;
    LfoPickerRig() {
        lfo = new LFOModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
        synth::LfoCustomShapes list;
        for (int i = 0; i < 3; ++i) {
            const float t = (float)i / 2.0f;
            list.shapes.push_back({"s" + juce::String(i),
                                   synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                                   {t * 0.8f + 0.1f, t * 0.8f + 0.1f}});
        }
        lfo->setCustomShapes(list);
        card = std::make_unique<ModuleComponent>(lfo, node->nodeID, editor, &undo);
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(lfo, "shape")) = LFOModule::kCustomShapeIndex;
        card->timerCallback();
        card->getCardBody()->flushPendingConditionUpdate();
        captureMenus();
    }
};

} // namespace

TEST_F(ModuleComponentTest, PickShapeOnTheFilterCardListsEveryShapeWithAThumbnailAndStampsTheOneNearestTheCursor) {
    TempLibrary library;
    ASSERT_EQ(ShapeLibrary::shared().save(ShapeKind::Filter, "mine",
                                          synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::RampUp)),
              ShapeLibrary::SaveResult::Saved);
    FilterPickerRig rig;
    auto& pick = rig.morph().getPickButton();
    ASSERT_TRUE(pick.isVisible());
    EXPECT_EQ(pick.getTitle(), "Pick shape");
    EXPECT_FALSE(pick.getTooltip().isEmpty());
    EXPECT_TRUE(pick.getWantsKeyboardFocus());
    EXPECT_FALSE(pick.getBounds().intersects(rig.morph().getEditButton().getBounds()));

    pick.onClick();
    ASSERT_FALSE(rig.captured.items.empty());
    EXPECT_TRUE(rig.hasThumbnail("mine, Yours")) << "a saved shape is a thumbnail row badged Yours";
    EXPECT_TRUE(rig.hasThumbnail("low-pass ramp, Factory"));
    EXPECT_TRUE(rig.hasThumbnail("double peak, Factory"));

    const auto nearest = (size_t)rig.morph().nearestShapeToCursor();
    const auto before = rig.filter->getCustomShapes();
    const int serial = rig.undo.getEditSerial();
    ASSERT_TRUE(rig.captured.run("low-pass ramp, Factory"));
    const auto expected = ShapeLibrary::shared().find(ShapeKind::Filter, true, "low-pass ramp")->curve;
    EXPECT_EQ(rig.filter->getCustomShapes().shapes[nearest].curve, expected);
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1) << "one undo step";
    rig.undo.undo();
    EXPECT_EQ(rig.filter->getCustomShapes(), before);
}

namespace {
/** A real click on dot `index` of the card's map: it becomes the selected dot. Returns it. */
int clickDotAwayFromTheCursor(MorphShapesCard& morph) {
    auto& map = morph.getMap();
    const int index = (morph.nearestShapeToCursor() + 1) % morph.getNumShapes();
    const auto at = map.getDotCentre(index);
    map.mouseDown(mouseOn(map, at));
    map.mouseUp(mouseOn(map, at));
    return index;
}
} // namespace

// Regression test for FRO1585: Pick shape changed the dot nearest the cursor, not the dot the user had selected.
TEST_F(ModuleComponentTest, PickShapeOnTheFilterCardStampsTheSelectedDotNotTheOneNearestTheCursor) {
    TempLibrary library;
    FilterPickerRig rig;
    const int selected = clickDotAwayFromTheCursor(rig.morph());
    ASSERT_NE(selected, rig.morph().nearestShapeToCursor());
    ASSERT_EQ(rig.morph().getMap().getSelected(), selected);
    EXPECT_EQ(rig.morph().targetShapeIndex(), selected);

    const auto before = rig.filter->getCustomShapes();
    const int serial = rig.undo.getEditSerial();
    rig.morph().getPickButton().onClick();
    ASSERT_TRUE(rig.captured.run("low-pass ramp, Factory"));
    const auto expected = ShapeLibrary::shared().find(ShapeKind::Filter, true, "low-pass ramp")->curve;
    const auto after = rig.filter->getCustomShapes();
    for (size_t i = 0; i < after.shapes.size(); ++i) {
        if ((int)i == selected)
            EXPECT_EQ(after.shapes[i].curve, expected);
        else
            EXPECT_EQ(after.shapes[i].curve, before.shapes[i].curve) << "dot " << i << " is not the selected one";
    }
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1) << "one undo step";
    rig.undo.undo();
    EXPECT_EQ(rig.filter->getCustomShapes(), before);
}

TEST_F(ModuleComponentTest, PickShapeOnTheLfoCardStampsTheSelectedDotAndFallsBackToTheNearestOne) {
    TempLibrary library;
    LfoPickerRig rig;
    const auto triangle = synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle);
    const auto heartbeat = ShapeLibrary::shared().find(ShapeKind::Lfo, true, "heartbeat")->curve;

    // Nothing selected: the nearest dot, as before.
    ASSERT_EQ(rig.morph().getMap().getSelected(), -1);
    const auto nearest = (size_t)rig.morph().nearestShapeToCursor();
    EXPECT_EQ((size_t)rig.morph().targetShapeIndex(), nearest);

    const int selected = clickDotAwayFromTheCursor(rig.morph());
    const int serial = rig.undo.getEditSerial();
    rig.morph().getPickButton().onClick();
    ASSERT_TRUE(rig.captured.run("heartbeat, Factory"));
    const auto shapes = rig.lfo->getCustomShapes().shapes;
    for (size_t i = 0; i < shapes.size(); ++i)
        EXPECT_EQ(shapes[i].curve, (int)i == selected ? heartbeat : triangle) << "dot " << i;
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    rig.undo.undo();
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[(size_t)selected].curve, triangle);
}

// Regression test for FRO1585: the cursor being the selection has no dot, so Pick shape and a drop use the nearest.
TEST_F(ModuleComponentTest, PickShapeWithTheCursorSelectedUsesTheNearestDot) {
    LfoPickerRig rig;
    clickDotAwayFromTheCursor(rig.morph());
    auto& map = rig.morph().getMap();
    const auto at = map.getCursorCentre();
    map.mouseDown(mouseOn(map, at));
    map.mouseUp(mouseOn(map, at));
    ASSERT_TRUE(map.isCursorSelected());
    EXPECT_EQ(rig.morph().targetShapeIndex(), rig.morph().nearestShapeToCursor());
}

// A drop on the card keeps replacing the shape under the cursor, whatever dot is selected.
TEST_F(ModuleComponentTest, ADropOnTheCardStillReplacesTheShapeNearestTheCursorNotTheSelectedDot) {
    TempLibrary library;
    LfoPickerRig rig;
    const int selected = clickDotAwayFromTheCursor(rig.morph());
    const auto nearest = (size_t)rig.morph().nearestShapeToCursor();
    const auto shape = *ShapeLibrary::shared().find(ShapeKind::Lfo, true, "heartbeat");
    rig.morph().shapeDropped(shape);
    const auto shapes = rig.lfo->getCustomShapes().shapes;
    EXPECT_EQ(shapes[nearest].curve, shape.curve);
    EXPECT_NE(shapes[(size_t)selected].curve, shape.curve);
}

// Regression test for FRO1586: Edit shapes opened on the dot nearest the cursor, not the selected one.
TEST_F(ModuleComponentTest, EditShapesOpensTheWindowOnTheSelectedDotOnBothCards) {
    WindowCapture capture;
    {
        FilterPickerRig rig;
        const int selected = clickDotAwayFromTheCursor(rig.morph());
        rig.morph().getEditButton().onClick();
        ASSERT_EQ(capture.opened.size(), 1u);
        EXPECT_EQ(capture.opened.back()->getSelected(), selected);
    }
    {
        LfoPickerRig rig;
        const int selected = clickDotAwayFromTheCursor(rig.morph());
        rig.morph().getEditButton().onClick();
        ASSERT_EQ(capture.opened.size(), 2u);
        EXPECT_EQ(capture.opened.back()->getSelected(), selected);
    }
}

TEST_F(ModuleComponentTest, EditShapesWithNothingSelectedOpensOnTheNearestDot) {
    WindowCapture capture;
    LfoPickerRig rig;
    ASSERT_EQ(rig.morph().getMap().getSelected(), -1);
    rig.morph().getEditButton().onClick();
    ASSERT_EQ(capture.opened.size(), 1u);
    EXPECT_EQ(capture.opened.back()->getSelected(), rig.morph().nearestShapeToCursor());
}

TEST_F(ModuleComponentTest, PickShapeOpensFromTheKeyboardWithReturn) {
    TempLibrary library;
    FilterPickerRig rig;
    auto& pick = rig.morph().getPickButton();
    EXPECT_TRUE(pick.getWantsKeyboardFocus()) << "a Tab stop";
    EXPECT_TRUE(static_cast<juce::Component&>(pick).keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(synth::test::waitUntil([&] { return !rig.captured.items.empty(); }, 2000))
        << "Return on the focused button opens the picker";
}

TEST_F(ModuleComponentTest, PickShapeOnTheLfoCardOffersTheLfoShapesNotTheFilterOnes) {
    TempLibrary library;
    LfoPickerRig rig;
    rig.morph().getPickButton().onClick();
    ASSERT_FALSE(rig.captured.items.empty());
    EXPECT_TRUE(rig.hasThumbnail("heartbeat, Factory"));
    EXPECT_TRUE(rig.hasThumbnail("ramp up, Factory"));
    EXPECT_FALSE(rig.hasThumbnail("low-pass ramp, Factory"));

    const int serial = rig.undo.getEditSerial();
    const auto nearest = (size_t)rig.morph().nearestShapeToCursor();
    ASSERT_TRUE(rig.captured.run("heartbeat, Factory"));
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[nearest].curve,
              ShapeLibrary::shared().find(ShapeKind::Lfo, true, "heartbeat")->curve);
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    rig.undo.undo();
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[nearest].curve,
              synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle));
}

// ---- The Custom Filter card's layout (moved from FilterCustomCardLayoutTests.cpp) ----

namespace {

template <typename Module>
struct Rig {
    AudioEngine engine;
    Module* module = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    explicit Rig(const char* choiceParam, int index, std::function<void(Module&)> prepare = {}) {
        module = new Module();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        if (prepare)
            prepare(*module);
        setChoice(choiceParam, index);
        card = std::make_unique<ModuleComponent>(module, node->nodeID, editor, &undo);
    }

    void setChoice(const char* paramId, int index) {
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, paramId)) = index;
        if (card != nullptr) {
            card->timerCallback(); // the card reads the type on its gated tick
            card->getCardBody()->flushPendingConditionUpdate();
        }
    }
    MorphShapesCard& morph() { return *card->getMorphCard(); }
    // The widget the card body built for `paramId` (a knob, a choice), or null.
    juce::Component* widget(const juce::String& paramId) {
        const auto& plan = card->getCardBody()->getPlan();
        const int index = plan.findParam(paramId);
        return index >= 0 ? plan.items[(size_t)index].widget : nullptr;
    }
    // The caption over `paramId`'s widget, which spans its lane cell.
    juce::Rectangle<int> caption(const juce::String& paramId) {
        const auto& plan = card->getCardBody()->getPlan();
        const int index = plan.findParam(paramId);
        auto* label = index >= 0 ? plan.items[(size_t)index].label : nullptr;
        return label != nullptr ? label->getBounds() : juce::Rectangle<int>();
    }
    juce::Rectangle<int> bounds(const juce::String& paramId) {
        auto* w = widget(paramId);
        return w != nullptr ? w->getBounds() : juce::Rectangle<int>();
    }
    juce::ToggleButton* toggleNamed(const juce::String& text) {
        for (auto* child : card->getChildren())
            if (auto* toggle = dynamic_cast<juce::ToggleButton*>(child))
                if (toggle->getButtonText() == text || toggle->getTitle() == text)
                    return toggle;
        return nullptr;
    }
};

struct FilterRig : Rig<FilterModule> {
    explicit FilterRig(int type = FilterModule::kCustomTypeIndex)
        : Rig("filterType", type) {}
    void setType(int index) { setChoice("filterType", index); }
};

// Three shapes on the diagonal, so the map shows by default.
void threeShapes(LFOModule& lfo) {
    synth::LfoCustomShapes list;
    for (int i = 0; i < 3; ++i) {
        const float t = (float)i / 2.0f;
        list.shapes.push_back({"s" + juce::String(i),
                               synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                               {t * 0.8f + 0.1f, t * 0.8f + 0.1f}});
    }
    lfo.setCustomShapes(list);
}

struct LfoRig : Rig<LFOModule> {
    LfoRig()
        : Rig("shape", LFOModule::kCustomShapeIndex, threeShapes) {}
};

const juce::StringArray kBodyParams{"cutoff",   "resonance", "drive",  "shift", "depth", "resonanceMode",
                                    "keyTrack", "morphX",    "morphY", "mix",   "pan",   "outputLevel"};

} // namespace

TEST_F(ModuleComponentTest, CustomFilterMotionLaneStacksKeyTrackAndBothMorphKnobsInOneColumn) {
    FilterRig rig;
    const auto key = rig.bounds("keyTrack");
    const auto x = rig.bounds("morphX");
    const auto y = rig.bounds("morphY");
    for (const auto& id : {"keyTrack", "morphX", "morphY"})
        ASSERT_TRUE(rig.widget(id) != nullptr && rig.widget(id)->isVisible()) << id;
    EXPECT_EQ(x.getCentreX(), key.getCentreX()) << "one column";
    EXPECT_EQ(y.getCentreX(), key.getCentreX());
    EXPECT_GT(x.getY(), key.getBottom());
    EXPECT_GT(y.getY(), x.getBottom());
    EXPECT_EQ(key.getHeight(), rig.bounds("mix").getHeight()) << "drawn small, like the Out lane's knobs";

    int otherBottom = 0;
    for (const auto& id :
         {"cutoff", "resonance", "drive", "shift", "depth", "resonanceMode", "mix", "pan", "outputLevel"})
        otherBottom = std::max(otherBottom, rig.bounds(id).getBottom());
    EXPECT_LE(y.getBottom(), otherBottom) << "the Motion lane is no taller than the other lanes";
}

TEST_F(ModuleComponentTest, CustomFilterResonanceModeSitsUnderTheShapeColumnsBetweenThem) {
    FilterRig rig;
    const auto mode = rig.bounds("resonanceMode");
    ASSERT_FALSE(mode.isEmpty());
    EXPECT_GT(mode.getY(), rig.bounds("drive").getBottom()) << "under the first column";
    EXPECT_GT(mode.getY(), rig.bounds("depth").getBottom()) << "under the second column";
    EXPECT_GT(mode.getCentreX(), rig.bounds("resonance").getCentreX()) << "between the columns";
    EXPECT_LT(mode.getCentreX(), rig.bounds("shift").getCentreX());
    // The columns' cells are as wide as their captions, so the block runs from the first column's caption to the
    // second's.
    const int left = std::min(rig.caption("resonance").getX(), rig.caption("drive").getX());
    const int right = std::max(rig.caption("shift").getRight(), rig.caption("depth").getRight());
    EXPECT_NEAR(mode.getCentreX(), (left + right) / 2, 1) << "centred under both columns";
}

// Key Track and the whole lane grid stay put when the type changes: the band is the LP24 card's, and Key Track sits at
// the top of its lane in both.
TEST_F(ModuleComponentTest, CustomFilterLaneGridKeepsTheLadderBandAndKeyTrackStaysPut) {
    FilterRig rig(0);
    const auto keyLadder = rig.bounds("keyTrack");
    const auto outLadder = rig.bounds("outputLevel");
    // In LP24 the Morph knobs take no cell, so a Morph cable has no knob to land on (it goes to the gutter), never
    // the hidden knob's stale corner.
    EXPECT_FALSE(rig.card->getModTargetKnobAnchor(FilterModule::kMorphXCVChannel).has_value());
    rig.setType(FilterModule::kCustomTypeIndex);
    EXPECT_EQ(rig.bounds("keyTrack").getY(), keyLadder.getY()) << "Key Track does not jump on a type switch";
    const auto anchor = rig.card->getModTargetKnobAnchor(FilterModule::kMorphXCVChannel);
    ASSERT_TRUE(anchor.has_value());
    EXPECT_TRUE(rig.bounds("morphX").expanded(12).contains(anchor->roundToInt())) << "in Custom it lands on the knob";
    EXPECT_EQ(rig.bounds("outputLevel").getY(), outLadder.getY()) << "the band is the LP24 card's";
}

TEST_F(ModuleComponentTest, CustomFilterCardKeepsItsWidthAndItsKnobsWhenTheMapOrTheResponseToggles) {
    FilterRig rig;
    auto* response = rig.toggleNamed("Show Response");
    ASSERT_NE(response, nullptr);
    const int width = rig.card->getWidth();
    {
        FilterRig ladder(0);
        const int column = std::max(rig.caption("shift").getWidth(), rig.caption("depth").getWidth());
        EXPECT_LE(width - ladder.card->getWidth(), column + synth::cardbody::kLaneColumnGap + 4)
            << "Custom adds one Shape column and nothing else: Resonance Mode sits under the columns";
    }
    std::map<juce::String, int> knobX;
    for (const auto& id : kBodyParams)
        knobX[id] = rig.bounds(id).getX();
    for (const bool responseShown : {true, false})
        for (const bool mapShown : {false, true}) {
            SCOPED_TRACE(juce::String("response ") + (responseShown ? "on" : "off") + ", map " +
                         (mapShown ? "on" : "off"));
            response->setToggleState(responseShown, juce::sendNotificationSync);
            rig.morph().getToggle().setToggleState(mapShown, juce::sendNotificationSync);
            EXPECT_EQ(rig.card->getWidth(), width);
            EXPECT_TRUE(rig.widget("morphX")->isVisible());
            EXPECT_TRUE(rig.widget("morphY")->isVisible());
            for (const auto& id : kBodyParams)
                EXPECT_EQ(rig.bounds(id).getX(), knobX[id]) << id;
        }
}

TEST_F(ModuleComponentTest, CustomFilterPillsSitUnderEditShapesThenTheMapThenTheCurve) {
    FilterRig rig;
    auto& morph = rig.morph();
    const auto edit = morph.getEditButton().getBounds();
    const auto mapPill = morph.getToggle().getBounds();
    const auto curvePill = morph.getCurveToggle().getBounds();
    ASSERT_TRUE(morph.getToggle().isVisible());
    ASSERT_TRUE(morph.getCurveToggle().isVisible());
    EXPECT_GT(mapPill.getY(), edit.getBottom()) << "under Edit shapes, not in the mode row";
    EXPECT_GT(mapPill.getY(), rig.bounds("filterType").getBottom());
    EXPECT_EQ(curvePill.getY(), mapPill.getY()) << "one row";
    EXPECT_LT(mapPill.getRight(), curvePill.getX());
    const int rowCentre = (mapPill.getX() + curvePill.getRight()) / 2;
    EXPECT_NEAR(rowCentre, edit.getX() + (morph.getPickButton().getRight() - edit.getX()) / 2, 2) << "centred";
    EXPECT_GT(morph.getMap().getY(), curvePill.getBottom());
    EXPECT_GT(morph.getCurveView().getY(), morph.getMap().getBottom()) << "the map first, then the curve";
    EXPECT_TRUE(morph.getToggle().getTooltip().contains("under Edit shapes, above the curve"));
}

TEST_F(ModuleComponentTest, CustomFilterTabWalksShapeMotionOutThenTheMorphSection) {
    FilterRig rig;
    auto& morph = rig.morph();
    std::vector<juce::Component*> expected;
    for (const auto& id : {"resonance", "drive", "shift", "depth", "resonanceMode", "keyTrack", "morphX", "morphY",
                           "mix", "pan", "outputLevel"})
        expected.push_back(rig.widget(id));
    for (juce::Component* c :
         {static_cast<juce::Component*>(&morph.getEditButton()), static_cast<juce::Component*>(&morph.getPickButton()),
          static_cast<juce::Component*>(&morph.getToggle()), static_cast<juce::Component*>(&morph.getCurveToggle()),
          static_cast<juce::Component*>(&morph.getMap())})
        expected.push_back(c);
    // The curve view is a stop while it can edit: put the cursor on the "ah" dot (X 0.20, Y 0.25).
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.module, "morphX")) = 0.20f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.module, "morphY")) = 0.25f;
    rig.card->timerCallback();
    ASSERT_TRUE(morph.getCurveView().getWantsKeyboardFocus()) << "on a dot the curve view edits";
    expected.push_back(&morph.getCurveView());
    const auto stops = rig.card->getKeyboardControls();
    int last = -1;
    for (auto* want : expected) {
        ASSERT_NE(want, nullptr);
        const auto at = std::find_if(stops.begin(), stops.end(), [want](juce::Component* stop) {
            return stop == want || stop->isParentOf(want) || want->isParentOf(stop);
        });
        ASSERT_NE(at, stops.end()) << want->getTitle() << " is a Tab stop";
        const int index = (int)(at - stops.begin());
        EXPECT_GT(index, last) << want->getTitle() << " comes after the stop before it";
        last = index;
    }
}

TEST_F(ModuleComponentTest, LfoCustomPillSitsUnderEditShapesAndTheKnobsStayWithTheMap) {
    LfoRig rig;
    auto& morph = rig.morph();
    ASSERT_TRUE(morph.getMap().isVisible());
    EXPECT_GT(morph.getToggle().getY(), morph.getEditButton().getBottom());
    EXPECT_GT(morph.getMap().getY(), morph.getToggle().getBottom());
    EXPECT_TRUE(morph.getToggle().getTooltip().contains("under Edit shapes"));
    const int width = rig.card->getWidth();
    const auto x = rig.bounds("morphX");
    for (const bool mapShown : {false, true}) {
        morph.getToggle().setToggleState(mapShown, juce::sendNotificationSync);
        EXPECT_EQ(rig.card->getWidth(), width);
        EXPECT_TRUE(rig.widget("morphX")->isVisible());
        EXPECT_EQ(rig.bounds("morphX"), x);
    }
}

// Four corners: the morph map's one-step setup, from the card.

namespace {

const std::vector<float> kCorners[] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};

/** Gives each shape its own curve, so no two shapes and no built-in match. */
void distinctShapes(LfoCardRig& rig) {
    auto list = rig.lfo->getCustomShapes();
    for (size_t i = 0; i < list.shapes.size(); ++i) {
        list.shapes[i].curve.points = {{0.0f, 0.05f * (float)i, 0.0f}, {0.5f, 0.9f, 0.0f}, {1.0f, 0.2f, 0.0f}};
        list.shapes[i].curve.sanitise();
    }
    rig.lfo->setCustomShapes(list);
}

float morphParam(LfoCardRig& rig, const char* id) {
    return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.lfo, id))->get();
}

/** Runs the menu's "Four corners" item; false when it has none. */
bool runFourCorners(juce::PopupMenu& menu) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == "Four corners" && it.getItem().action != nullptr) {
            it.getItem().action();
            return true;
        }
    return false;
}

} // namespace

TEST_F(ModuleComponentTest, FourCornersPlacesFourShapesFromAnyCount) {
    for (const int count : {1, 3, 4, 6}) {
        LfoCardRig rig(count);
        distinctShapes(rig);
        const auto start = rig.lfo->getCustomShapes().shapes;
        rig.morph().fourCorners();
        const auto shapes = rig.lfo->getCustomShapes().shapes;
        ASSERT_EQ((int)shapes.size(), juce::jmax(4, count)) << count;
        for (int i = 0; i < 4; ++i)
            EXPECT_EQ(shapes[(size_t)i].position, kCorners[i]) << count << " shapes, corner " << i;
        for (int i = 0; i < count; ++i) {
            EXPECT_EQ(shapes[(size_t)i].name, "s" + juce::String(i));
            if (i >= 4) {
                EXPECT_EQ(shapes[(size_t)i].position, start[(size_t)i].position);
            }
        }
        std::set<juce::String> names;
        for (const auto& shape : shapes)
            names.insert(shape.name);
        EXPECT_EQ(names.size(), shapes.size());
        EXPECT_FLOAT_EQ(morphParam(rig, "morphX"), 0.5f);
        EXPECT_FLOAT_EQ(morphParam(rig, "morphY"), 0.5f);
        EXPECT_TRUE(rig.morph().getMap().isVisible()) << count;
    }
}

TEST_F(ModuleComponentTest, FourCornersFillsWithPlainShapesNotAlreadyUsed) {
    LfoCardRig rig(1);
    auto list = rig.lfo->getCustomShapes();
    list.shapes[0].curve = synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle);
    rig.lfo->setCustomShapes(list);
    rig.morph().fourCorners();
    const auto shapes = rig.lfo->getCustomShapes().shapes;
    ASSERT_EQ(shapes.size(), 4u);
    EXPECT_EQ(shapes[1].name, "Soft Sine");
    EXPECT_EQ(shapes[2].name, "Ramp Up");
    EXPECT_EQ(shapes[3].name, "Square");
}

TEST_F(ModuleComponentTest, FourCornersCornerGivesThatShapeAlone) {
    LfoCardRig rig(3);
    distinctShapes(rig);
    rig.morph().fourCorners();
    const auto shapes = rig.lfo->getCustomShapes();
    for (int corner = 0; corner < 4; ++corner) {
        const auto blend = synth::LfoShapeBlender::blendedTable(shapes, kCorners[corner][0], kCorners[corner][1]);
        synth::LfoCustomShapes alone;
        alone.shapes = {shapes.shapes[(size_t)corner]};
        const auto only = synth::LfoShapeBlender::blendedTable(alone, 0.5f, 0.5f);
        for (size_t i = 0; i < blend.size(); ++i)
            ASSERT_NEAR(blend[i], only[i], 0.001f) << corner << " at " << i;
    }
}

TEST_F(ModuleComponentTest, FourCornersIsOneUndoStepForShapesPlacesAndCursor) {
    LfoCardRig rig(1);
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.lfo, "morphX")) = 0.2f;
    const auto before = rig.lfo->getCustomShapes();
    const int serial = rig.undo.getEditSerial();
    rig.morph().fourCorners();
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    rig.undo.undo();
    EXPECT_TRUE(rig.lfo->getCustomShapes() == before);
    EXPECT_NEAR(morphParam(rig, "morphX"), 0.2f, 1.0e-4f);
    EXPECT_NEAR(morphParam(rig, "morphY"), 0.5f, 1.0e-4f);
}

TEST_F(ModuleComponentTest, FourCornersTurnsAHiddenMapOn) {
    LfoCardRig rig(2);
    rig.morph().getToggle().setToggleState(false, juce::sendNotificationSync);
    rig.morph().fourCorners();
    EXPECT_TRUE(rig.morph().getMap().isVisible());
}

TEST_F(ModuleComponentTest, FourCornersFromTheUntouchedShapeAddsNoTwin) {
    LfoCardRig rig(1);
    rig.lfo->setCustomShapes(synth::LfoCustomShapes{});
    rig.morph().fourCorners();
    const auto shapes = rig.lfo->getCustomShapes().shapes;
    ASSERT_EQ(shapes.size(), 4u);
    for (size_t a = 0; a < shapes.size(); ++a)
        for (size_t b = a + 1; b < shapes.size(); ++b)
            EXPECT_FALSE(shapes[a].curve == shapes[b].curve) << a << " and " << b;
}

TEST_F(ModuleComponentTest, FourCornersRingStaysInTheMiddleWhileTheReadingIsStale) {
    LfoCardRig rig(3);
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.lfo, "morphX")) = 0.2f;
    rig.card->timerCallback();
    rig.morph().fourCorners();
    EXPECT_FLOAT_EQ(rig.morph().getMap().getCursor().x, 0.5f);
    rig.card->timerCallback();
    EXPECT_FLOAT_EQ(rig.morph().getMap().getCursor().x, 0.5f);
    rig.undo.undo();
    rig.card->timerCallback();
    EXPECT_NEAR(rig.morph().getMap().getCursor().x, 0.2f, 1.0e-3f);
}

TEST_F(ModuleComponentTest, FourCornersRightClickOnEditShapesOpensItsMenuNotTheEditor) {
    LfoCardRig rig(1);
    bool opened = false, offered = false;
    test_hooks::shapeEditorWindowHookForTest() = [&opened](std::unique_ptr<ShapeListEditor>) { opened = true; };
    rig.card->setShowContextMenuHookForTest([&offered](juce::PopupMenu& menu) { offered = runFourCorners(menu); });
    auto& button = rig.morph().getEditButton();
    const auto press = makeCurveMouseEvent(button, button.getLocalBounds().getCentre().toFloat(),
                                           juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), false,
                                           button.getLocalBounds().getCentre().toFloat());
    static_cast<juce::Component&>(button).mouseDown(press);
    static_cast<juce::Component&>(button).mouseUp(press);
    test_hooks::shapeEditorWindowHookForTest() = nullptr;
    EXPECT_TRUE(offered);
    EXPECT_FALSE(opened);
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes.size(), 4u);
}

TEST_F(ModuleComponentTest, FourCornersIsInTheEditShapesKeyboardMenu) {
    LfoCardRig rig(1);
    juce::StringArray items;
    rig.card->setShowContextMenuHookForTest([&items](juce::PopupMenu& menu) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            items.add(it.getItem().text);
    });
    auto* provider = dynamic_cast<KeyboardContextMenuProvider*>(&rig.morph().getEditButton());
    ASSERT_NE(provider, nullptr);
    EXPECT_TRUE(provider->showContextMenuForKeyboardFocus());
    EXPECT_TRUE(items.contains("Four corners"));
}
