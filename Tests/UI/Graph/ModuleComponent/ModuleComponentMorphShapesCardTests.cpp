// ModuleComponentMorphShapesCard tests: the Filter card's Custom section -- what shows in each type, the morph map
// and its sliders driven by real mouse events, the Show Morph Map pill and its remembered choice, where a cable for
// Morph X / Y lands, the editor window opening, the response view and the fades through the shared animation path.
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/PartsMoveSurface.h"
#include "../../ModuleViews/CurveEditor/CurveEditorTestHelpers.h"
#include "../../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "../CardBody/CardCanvas.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "CardPopOutRoutes.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/CardViewState.h"
#include "Modules/Filter/CustomFilterCutoff.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "MorphMapFitHelpers.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"
#include "UI/ModuleViews/ShapeEditor/ShapeEditorWindow.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

struct CardRig {
    AudioEngine engine;
    FilterModule* filter = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    explicit CardRig(bool custom = true, bool oneShape = false) {
        filter = new FilterModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(filter));
        if (oneShape) {
            auto shapes = synth::CustomFilterShapes::defaultShapes();
            shapes.shapes.resize(1);
            filter->setCustomShapes(shapes);
        }
        if (custom)
            setType(FilterModule::kCustomTypeIndex);
        card = std::make_unique<ModuleComponent>(filter, node->nodeID, editor, &undo);
    }

    void setType(int index) {
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) = index;
        if (card != nullptr)
            card->timerCallback(); // the card reads the type on its gated tick
    }
    MorphShapesCard& custom() { return *card->getMorphCard(); }
    MorphMap& map() { return custom().getMap(); }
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
    juce::Point<int> mapOrigin() { return map().getPosition(); }
};

juce::MouseEvent mouseOn(juce::Component& c, juce::Point<float> p, bool dragged = false, juce::Point<float> down = {}) {
    return makeCurveMouseEvent(c, p, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), dragged,
                               dragged ? down : p);
}

/** Runs enough audio blocks for the module's smoothed Cutoff and Resonance to land on the knobs, so the
    response view (which draws the modulated values) reads them. */
void processBlocks(FilterModule& filter) {
    filter.prepareToPlay(44100.0, 512);
    juce::AudioBuffer<float> buf(FilterModule::kNumChannels, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 4; ++i) {
        buf.clear();
        filter.processBlock(buf, midi);
    }
}

} // namespace

TEST_F(ModuleComponentTest, FilterCustomSectionIsAbsentInTheLadderTypesAndKeepsTheirHeight) {
    CardRig rig(false);
    const int ladderHeight = rig.card->getHeight();
    EXPECT_FALSE(rig.custom().getMap().isVisible());
    EXPECT_FALSE(rig.custom().getEditButton().isVisible());
    EXPECT_FALSE(rig.custom().getToggle().isVisible());
    EXPECT_TRUE(rig.knobShown("Cutoff"));
    EXPECT_TRUE(rig.knobShown("Resonance"));
    EXPECT_FALSE(rig.knobShown("Shift"));
    EXPECT_FALSE(rig.knobShown("Depth"));

    rig.setType(FilterModule::kCustomTypeIndex);
    EXPECT_TRUE(rig.custom().getMap().isVisible());
    EXPECT_NE(rig.card->getHeight(), ladderHeight);
    rig.setType(0);
    EXPECT_FALSE(rig.custom().getMap().isVisible());
    EXPECT_EQ(rig.card->getHeight(), ladderHeight) << "back to a ladder type: exactly the old card";
}

// Regression test for FRO964: Custom uses Cutoff and Resonance, so the card shows all four knobs.
TEST_F(ModuleComponentTest, CustomTypeShowsCutoffResonanceShiftAndDepthAndKeepsDrive) {
    CardRig rig;
    for (const char* name : {"Cutoff", "Resonance", "Shift", "Depth", "Drive", "Key Track"})
        EXPECT_TRUE(rig.knobShown(name)) << name;
    EXPECT_NE(rig.knob("Shift")->getBounds(), rig.knob("Cutoff")->getBounds());
    EXPECT_FALSE(rig.knob("Shift")->getBounds().intersects(rig.knob("Cutoff")->getBounds()));
    EXPECT_FALSE(rig.knob("Depth")->getBounds().intersects(rig.knob("Resonance")->getBounds()));
}

TEST_F(ModuleComponentTest, MorphMapIsShownByDefaultWithSeveralShapesBesideTheMorphKnobs) {
    CardRig rig;
    EXPECT_TRUE(rig.map().isVisible());
    EXPECT_TRUE(rig.custom().getToggle().getToggleState());
    EXPECT_TRUE(rig.knobShown("Morph X")) << "the knobs show with the map: its sliders never stand in for them";
    EXPECT_TRUE(rig.knobShown("Morph Y"));
    EXPECT_TRUE(rig.card->getLocalBounds().contains(rig.map().getBounds()));
    EXPECT_GT(rig.map().getWidth(), 252) << "the map takes the card's whole content width, not a fixed 252";
    EXPECT_EQ(rig.map().getHeight(), MorphShapesCard::defaultMapHeight());
}

TEST_F(ModuleComponentTest, MorphMapIsHiddenByDefaultWithOneShapeAndTheKnobsShow) {
    CardRig rig(true, true);
    EXPECT_FALSE(rig.map().isVisible());
    EXPECT_FALSE(rig.custom().getToggle().getToggleState());
    EXPECT_TRUE(rig.knobShown("Morph X"));
    EXPECT_TRUE(rig.knobShown("Morph Y"));
    EXPECT_TRUE(rig.custom().getEditButton().isVisible()) << "Edit shapes is there with one shape too";
}

TEST_F(ModuleComponentTest, ShowMorphMapToggleShowsAndHidesOnlyTheMapAndIsRemembered) {
    CardRig rig;
    auto& toggle = rig.custom().getToggle();
    toggle.setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(rig.map().isVisible());
    EXPECT_TRUE(rig.knobShown("Morph X"));
    EXPECT_TRUE(rig.knobShown("Morph Y"));
    ASSERT_TRUE(rig.filter->getCardViewState().showMorphMap.has_value());
    EXPECT_FALSE(*rig.filter->getCardViewState().showMorphMap);

    toggle.setToggleState(true, juce::sendNotificationSync);
    EXPECT_TRUE(rig.map().isVisible());
    EXPECT_TRUE(rig.knobShown("Morph X"));

    toggle.setToggleState(false, juce::sendNotificationSync);
    ModuleComponent rebuilt(rig.filter, rig.node->nodeID, rig.editor, &rig.undo);
    EXPECT_FALSE(rebuilt.getMorphCard()->getMap().isVisible()) << "a rebuilt card keeps the choice";
}

// Regression test for FRO943: the toggle is drawn as a pill, not a tick box.
TEST_F(ModuleComponentTest, ShowMorphMapToggleHasThePillStyle) {
    CardRig rig;
    EXPECT_TRUE((bool)rig.custom().getToggle().getProperties()[synth::theme::AppLookAndFeel::kTogglePillProperty]);
}

// Regression test for FRO954: a drop on Shift or Depth lands on that visible knob.
TEST_F(ModuleComponentTest, CableOverCustomShiftAndDepthLandsOnThem) {
    CardRig rig;
    ASSERT_TRUE(rig.knobShown("Shift"));
    for (const auto& [name, channel] : {std::pair<const char*, int>{"Shift", FilterModule::kShiftCVChannel},
                                        std::pair<const char*, int>{"Depth", FilterModule::kDepthCVChannel}}) {
        auto* knob = rig.knob(name);
        ASSERT_TRUE(knob != nullptr && knob->isVisible());
        const auto port = rig.card->getModTargetPortForPoint(knob->getBounds().getCentre());
        ASSERT_TRUE(port.has_value()) << name;
        EXPECT_EQ(port->index, channel) << name;
    }
}

TEST_F(ModuleComponentTest, MorphMapPillIsUnderEditShapesOnlyInCustom) {
    CardRig rig(false);
    EXPECT_FALSE(rig.custom().getToggle().isVisible());
    rig.setType(FilterModule::kCustomTypeIndex);
    EXPECT_TRUE(rig.custom().getToggle().isVisible());
    EXPECT_EQ(rig.custom().getToggle().getButtonText(), "Show Morph Map");
    EXPECT_FALSE(rig.custom().getToggle().getBounds().isEmpty());
    EXPECT_TRUE(rig.custom().getToggle().getTooltip().contains("under Edit shapes, above the curve"));
}

TEST_F(ModuleComponentTest, DraggingTheCardsCursorSetsMorphWithOneGestureAndUndoStep) {
    CardRig rig;
    auto& map = rig.map();
    const int serial = rig.undo.getEditSerial();
    const auto from = map.getCursorCentre();
    const auto to = map.toPixels(0.8f, 0.2f);

    map.mouseDown(mouseOn(map, from));
    map.mouseDrag(mouseOn(map, to, true, from));
    map.mouseUp(mouseOn(map, to, true, from));

    EXPECT_NEAR(rig.filter->getCurrentMorphX(), 0.8f, 0.02f);
    EXPECT_NEAR(rig.filter->getCurrentMorphY(), 0.2f, 0.02f);
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
}

TEST_F(ModuleComponentTest, TheCardsMapFollowsTheKnobsAndUndoOnTheNextTick) {
    CardRig rig;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.filter, "morphX")) = 0.9f;
    rig.card->timerCallback();
    EXPECT_NEAR(rig.map().getCursor().x, 0.9f, 1e-4);

    rig.custom().getController().addShapeAt(0.1f, 0.9f);
    EXPECT_EQ(rig.map().getNumDots(), 4);
    rig.undo.undo();
    rig.card->timerCallback();
    EXPECT_EQ(rig.map().getNumDots(), 3) << "the generation poll follows an undo";
}

TEST_F(ModuleComponentTest, DoubleClickingEmptyMapSpaceAddsAShapeFromTheCard) {
    CardRig rig;
    auto& map = rig.map();
    const auto at = map.toPixels(0.95f, 0.95f);
    map.mouseDown(mouseOn(map, at));
    map.mouseUp(mouseOn(map, at));
    EXPECT_EQ(rig.filter->getCustomShapes().shapes.size(), 3u) << "a single click adds nothing";
    map.mouseDown(mouseOn(map, at));
    map.mouseDoubleClick(mouseOn(map, at));
    map.mouseUp(mouseOn(map, at));
    EXPECT_EQ(rig.filter->getCustomShapes().shapes.size(), 4u);
}

TEST_F(ModuleComponentTest, DeletingDownToOneShapeHidesTheMapUnlessTheUserChose) {
    CardRig rig;
    rig.custom().getController().deleteShape(0);
    EXPECT_TRUE(rig.map().isVisible());
    rig.custom().getController().deleteShape(0);
    EXPECT_FALSE(rig.map().isVisible()) << "one shape: the default is hidden";
    EXPECT_TRUE(rig.knobShown("Morph X"));
}

TEST_F(ModuleComponentTest, EditButtonDoubleClickOnADotAndOnTheResponseViewOpenTheWindowOnAShape) {
    CardRig rig;
    std::vector<std::unique_ptr<ShapeListEditor>> opened;
    test_hooks::shapeEditorWindowHookForTest() = [&](std::unique_ptr<ShapeListEditor> e) {
        opened.push_back(std::move(e));
    };

    auto& map = rig.map();
    ASSERT_TRUE(map.onEditDot);
    map.onEditDot(1); // the dot menu's Edit item
    ASSERT_EQ(opened.size(), 1u);
    EXPECT_EQ(opened.back()->getSelected(), 1);
    EXPECT_EQ(opened.back()->getWindowTitle(), "Filter shapes: " + rig.card->cardTitle());

    // The cursor starts at the middle, nearest the third shape (0.5, 0.8)?  No: nearest is the one by distance.
    rig.custom().getEditButton().onClick();
    ASSERT_EQ(opened.size(), 2u);
    EXPECT_EQ(opened.back()->getSelected(), rig.custom().nearestShapeToCursor());

    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.filter, "morphX")) = 0.8f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.filter, "morphY")) = 0.25f;
    EXPECT_EQ(rig.custom().nearestShapeToCursor(), 1);
    test_hooks::shapeEditorWindowHookForTest() = nullptr;
}

TEST_F(ModuleComponentTest, ResponseViewDrawsTheCustomBlendAndFollowsTheCursor) {
    FilterModule filter;
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&filter, "filterType")) =
        FilterModule::kCustomTypeIndex;
    FrequencyResponseComponent view(filter);
    view.setSize(300, 120);
    processBlocks(filter);
    view.timerCallback();

    const int i = 500;
    // The default Cutoff (440 Hz), Resonance (0.1) and Resonance Mode (Whole Shape) are part of what is drawn.
    const auto expected = synth::customfilter::responseGridDb(filter.getCustomShapes(), 0.5f, 0.5f, 0.0f, 1.0f, 440.0f,
                                                              0.1f, synth::customfilter::ResonanceMode::WholeShape);
    EXPECT_NEAR(view.getMagnitudeDbForTest(i), expected[(size_t)i], 1e-3);
    EXPECT_NE(view.getMagnitudeDbForTest(i), 0.0f) << "not the flat 0 dB the view drew before";

    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "morphX")) = 0.2f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "morphY")) = 0.25f;
    processBlocks(filter);
    view.timerCallback();
    const auto onAh = synth::customfilter::responseGridDb(filter.getCustomShapes(), 0.2f, 0.25f, 0.0f, 1.0f, 440.0f,
                                                          0.1f, synth::customfilter::ResonanceMode::WholeShape);
    EXPECT_NEAR(view.getMagnitudeDbForTest(i), onAh[(size_t)i], 1e-3);

    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "depth")) = 0.0f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "resonance")) = 0.0f;
    processBlocks(filter);
    view.timerCallback();
    EXPECT_NEAR(view.getMagnitudeDbForTest(i), 0.0f, 1e-3);
}

// Regression test for FRO964: the view draws the cutoff move and the resonant bell.
TEST_F(ModuleComponentTest, ResponseViewDrawsTheCutoffMoveAndTheResonanceBell) {
    FilterModule filter;
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&filter, "filterType")) =
        FilterModule::kCustomTypeIndex;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "depth")) = 0.0f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "resonance")) = 1.0f;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&filter, "cutoff")) = 1760.0f;
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&filter, "resonanceMode")) = 0; // Peak: the bell
    FrequencyResponseComponent view(filter);
    view.setSize(300, 120);
    processBlocks(filter);
    view.timerCallback();
    const int atCutoff = (int)std::lround(synth::customfilter::cutoffX(1760.0f) * 1023.0f);
    EXPECT_NEAR(view.getMagnitudeDbForTest(atCutoff), synth::customfilter::kMaxResonancePeakDb, 0.5f);
    EXPECT_LT(view.getMagnitudeDbForTest(atCutoff - 300), 1.0f);
}

// ---- cables ------------------------------------------------------------------------------------------------

// The knobs own the cables in every state: a drop on a slider lands nowhere, and the cable ends on the knob whether the
// map shows or not.
TEST_F(ModuleComponentTest, MorphCablesLandOnTheKnobsWhetherTheMapShowsOrNot) {
    CardRig rig;
    for (const bool mapShown : {true, false}) {
        rig.custom().getToggle().setToggleState(mapShown, juce::sendNotificationSync);
        for (const auto& [axis, channel, name] :
             {std::tuple{MorphMap::Axis::X, FilterModule::kMorphXCVChannel, "Morph X"},
              std::tuple{MorphMap::Axis::Y, FilterModule::kMorphYCVChannel, "Morph Y"}}) {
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

// ---- motion ------------------------------------------------------------------------------------------------

TEST_F(ModuleComponentTest, ShowingAndHidingTheMapGoesThroughTheSharedFadePathAndEasesTheHeight) {
    CardRig rig;
    FadeAnimateGuard guard;
    auto& toggle = rig.custom().getToggle();
    const int shown = rig.card->getHeight();

    toggle.setToggleState(false, juce::sendNotificationSync);
    EXPECT_TRUE(rig.map().isVisible()) << "the map stays while it fades out";
    // The map gives its height back as it fades; the knobs never move.
    const int atStart = rig.card->getHeight();
    FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(rig.map().getAlpha(), 0.5f, 0.05f);
    const int mid = rig.card->getHeight();
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(rig.map().isVisible());
    EXPECT_NEAR(rig.map().getAlpha(), 1.0f, 0.01f);
    const int hidden = rig.card->getHeight();
    EXPECT_NE(hidden, shown);
    EXPECT_NE(mid, hidden) << "the height eases through the fade, it does not jump to its end";
    EXPECT_NE(mid, atStart) << "and it moves while the map fades";
    EXPECT_TRUE(rig.knobShown("Morph X"));

    toggle.setToggleState(true, juce::sendNotificationSync);
    EXPECT_NEAR(rig.map().getAlpha(), 0.0f, 0.05f) << "frame 0 is the first fade frame";
    FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NE(rig.card->getHeight(), shown);
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(rig.card->getHeight(), shown);
    EXPECT_TRUE(rig.map().isVisible());
    EXPECT_TRUE(rig.knobShown("Morph X"));
}

TEST_F(ModuleComponentTest, SwitchingToCustomFadesTheCardBodyPartsThroughTheSharedPathUnderFullMotion) {
    CardRig rig(false);
    FadeAnimateGuard guard;
    rig.setType(FilterModule::kCustomTypeIndex);
    rig.card->getCardBody()->flushPendingConditionUpdate();

    EXPECT_TRUE(rig.card->getCardBody()->isFadeRunning() || rig.custom().getEditButton().isVisible())
        << "the parts come in through the shared fade, not a pop";
    EXPECT_TRUE(rig.custom().getEditButton().isVisible());
    EXPECT_NEAR(rig.custom().getEditButton().getAlpha(), 0.0f, 0.05f);
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_NEAR(rig.custom().getEditButton().getAlpha(), 1.0f, 0.01f);
}

TEST_F(ModuleComponentTest, ReducedMotionAndOffLandTheMapAtOnce) {
    CardRig rig;
    FadeAnimateGuard guard(synth::ui::AnimationMode::off);
    rig.custom().getToggle().setToggleState(false, juce::sendNotificationSync);
    EXPECT_FALSE(rig.map().isVisible()) << "Animations: Off lands on the final state before the call returns";
}

// A right-click on a map slider, on the card or in its window, opens the
// Morph knob's usual menu for that slider's parameter, and the card's own dot menu still has Edit.
TEST_F(ModuleComponentTest, SliderRightClickOnTheCardAndInTheWindowOpenTheSameKnobMenuAndTheCardDotMenuKeepsEdit) {
    CardRig rig;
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
    rig.custom().openEditor(0);
    test_hooks::shapeEditorWindowHookForTest() = nullptr;
    ASSERT_EQ(opened.size(), 1u);
    MorphMap& windowMap = opened.back()->getMap();
    const auto rightClick = [](juce::Component& c, juce::Point<float> p) { return curveRightClick(c, p); };

    for (const auto& [axis, id] : {std::pair{MorphMap::Axis::X, "morphX"}, std::pair{MorphMap::Axis::Y, "morphY"}}) {
        const auto expected = "Automate '" + findParameterByID(rig.filter, id)->getName(100) + "'";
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

// Regression test for FRO1595: a menu a key opened on the card's map came up at the mouse, not beside the dot.
TEST_F(ModuleComponentTest, ADotMenuOpenedByReturnOnTheCardAnchorsToTheDotAndARightClickOpensAtThePointer) {
    CardRig rig;
    std::optional<juce::Rectangle<int>> anchor;
    int shown = 0;
    rig.card->setShowContextMenuHookForTest([&](juce::PopupMenu&) {
        anchor = rig.card->getMenuAnchorForTest();
        ++shown;
    });
    ASSERT_GE(rig.map().getNumDots(), 3);
    const juce::KeyPress ret(juce::KeyPress::returnKey);

    for (int dot = 0; dot < 3; ++dot) {
        anchor.reset();
        ASSERT_TRUE(rig.map().getDotStop(dot)->keyPressed(ret));
        ASSERT_EQ(shown, dot + 1);
        ASSERT_TRUE(anchor.has_value()) << "dot " << dot << ": Return opens the menu beside the focused dot";
        EXPECT_EQ(*anchor, rig.map().dotAnchorArea(dot));
        EXPECT_TRUE(anchor->contains(rig.map().getDotStop(dot)->getScreenBounds().getCentre()));
    }

    anchor = juce::Rectangle<int>(1, 1, 1, 1);
    rig.map().mouseDown(curveRightClick(rig.map(), rig.map().getDotCentre(1)));
    EXPECT_EQ(shown, 4);
    EXPECT_FALSE(anchor.has_value()) << "a right-click opens the menu at the pointer";
}

namespace parts_move_test {

namespace {

// curve view hold still ----

class MorphMapToggle : public parts_move_test::Surface {
public:
    MorphMapToggle(bool filter, bool show)
        : filter_(filter)
        , show_(show) {
        // A new card's own entrance (its Custom sections and blocks fading in) is not part of the change: land it
        // first.
        const auto landedCard = makeCard(show);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        finalHeight_ = landedCard->getHeight();
        card_ = makeCard(!show);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
    }

    void start() override {
        for (auto* part : steadyParts())
            held_.push_back({part, part->getBounds()});
        morph().getToggle().setToggleState(show_, juce::sendNotificationSync);
    }
    void stepTo(double ms) override {
        const float t = (float)(ms / containerMs());
        synth::ui::FadeVisibility::stepAllForTest(t >= 1.0f ? 1.0f : t);
    }
    double containerMs() const override {
        return show_ ? synth::ui::FadeVisibility::kFadeInMs : synth::ui::FadeVisibility::kFadeOutMs;
    }
    std::vector<parts_move_test::PartDrawn> parts() override {
        auto& map = morph().getMap();
        return {{"morph map", show_, map.isVisible() ? map.getAlpha() : 0.0f}};
    }
    bool landed() override {
        auto& map = morph().getMap();
        return map.isVisible() == show_ && map.getAlpha() == 1.0f && card_->getHeight() == finalHeight_;
    }
    std::vector<std::string> steadyPartsMoved() override {
        std::vector<std::string> moved;
        for (const auto& [part, bounds] : held_) {
            // The curve view under the map slides with it (its size holds); everything else holds its place.
            const bool slides = part == &morph().getCurveView();
            const bool same = slides ? part->getBounds().getWidth() == bounds.getWidth() &&
                                           part->getBounds().getHeight() == bounds.getHeight()
                                     : part->getBounds() == bounds;
            if (!same || !part->isVisible() || part->getAlpha() < 1.0f)
                moved.push_back(
                    (part->getTitle().isNotEmpty() ? part->getTitle() : part->getComponentID()).toStdString());
        }
        return moved;
    }

private:
    std::unique_ptr<ModuleComponent> makeCard(bool mapShown) {
        auto* module = filter_ ? static_cast<juce::AudioProcessor*>(new FilterModule())
                               : static_cast<juce::AudioProcessor*>(new LFOModule());
        if (!filter_) {
            synth::LfoCustomShapes list;
            for (int i = 0; i < 3; ++i)
                list.shapes.push_back({"s" + juce::String(i),
                                       synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                                       {0.1f + 0.4f * (float)i, 0.1f + 0.4f * (float)i}});
            static_cast<LFOModule*>(module)->setCustomShapes(list);
        }
        auto& choice =
            *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, filter_ ? "filterType" : "shape"));
        choice = filter_ ? FilterModule::kCustomTypeIndex : LFOModule::kCustomShapeIndex;
        synth::CardViewState state;
        state.showMorphMap = mapShown;
        dynamic_cast<ModuleBase*>(module)->setCardViewState(state);
        auto node = engine_.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        auto card = std::make_unique<ModuleComponent>(module, node->nodeID, editor_, &undo_);
        card->timerCallback();
        card->getCardBody()->flushPendingConditionUpdate();
        return card;
    }
    synth::ui::MorphShapesCard& morph() { return *card_->getMorphCard(); }
    // Every body control, the buttons and pills of the morph section, and the curve view.
    std::vector<juce::Component*> steadyParts() {
        std::vector<juce::Component*> parts;
        for (const auto& item : card_->getCardBody()->getPlan().items)
            if (item.widget != nullptr && item.widget->isVisible())
                parts.push_back(item.widget);
        for (juce::Component* part : {static_cast<juce::Component*>(&morph().getEditButton()),
                                      static_cast<juce::Component*>(&morph().getPickButton()),
                                      static_cast<juce::Component*>(&morph().getToggle())})
            parts.push_back(part);
        if (morph().hasCurveView()) {
            parts.push_back(&morph().getCurveToggle());
            parts.push_back(&morph().getCurveView());
        }
        return parts;
    }

    FadeAnimateGuard guard_;
    AudioEngine engine_;
    GraphEditor editor_{engine_};
    AppUndoManager undo_;
    bool filter_;
    bool show_;
    std::unique_ptr<ModuleComponent> card_;
    int finalHeight_ = 0;
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> held_;
};

} // namespace

std::unique_ptr<Surface> makeMorphMapToggleSurface(bool filter, bool show) {
    return std::make_unique<MorphMapToggle>(filter, show);
}

} // namespace parts_move_test

namespace {

// The LFO and Filter cases of the card editor route guard (CardPopOutRoutesTests.cpp): they need the shapes window.
void expectShapesWindowRoutes(std::unique_ptr<juce::AudioProcessor> processor, const char* paramId, int customIndex) {
    auto* choice = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(processor.get(), paramId));
    ASSERT_NE(choice, nullptr) << paramId;
    *choice = customIndex;
    cardbody_test::CardCanvas canvas;
    const auto id = canvas.add(std::move(processor), 0, 0);
    canvas.editor.updateComponents();

    juce::StringArray opened;
    std::unique_ptr<synth::ui::ShapeListEditor> shapes;
    synth::ui::test_hooks::shapeEditorWindowHookForTest() = [&](std::unique_ptr<synth::ui::ShapeListEditor> editor) {
        shapes = std::move(editor);
        opened.add("shapes");
    };
    card_routes_test::expectThreeRoutes(canvas, id, opened, [&shapes] { shapes.reset(); }, "shapes");
    synth::ui::test_hooks::shapeEditorWindowHookForTest() = nullptr;
}

} // namespace

TEST(CardPopOutRoutes, LfoOnTheCustomShape) {
    expectShapesWindowRoutes(std::make_unique<LFOModule>(), "shape", LFOModule::kCustomShapeIndex);
}

TEST(CardPopOutRoutes, FilterOnTheCustomType) {
    expectShapesWindowRoutes(std::make_unique<FilterModule>(), "filterType", FilterModule::kCustomTypeIndex);
}

namespace {

struct FitFilterRig {
    AudioEngine engine;
    FilterModule* filter = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    juce::ApplicationProperties props;
    std::unique_ptr<ModuleComponent> card;

    FitFilterRig() {
        juce::PropertiesFile::Options options;
        options.applicationName = "MorphMapFitTest";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        props.getUserSettings()->clear();
        editor.getModDot().host.appProperties = &props;
        filter = new FilterModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(filter));
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) =
            FilterModule::kCustomTypeIndex;
        card = std::make_unique<ModuleComponent>(filter, node->nodeID, editor, &undo);
        card->timerCallback();
    }
    ~FitFilterRig() { props.getUserSettings()->clear(); }
    MorphShapesCard& custom() { return *card->getMorphCard(); }
    MorphMap& map() { return custom().getMap(); }
};

} // namespace

TEST(MorphMapFitCard, SlidersSpanTheDotsTravelSoAThumbIsLevelWithItsDot) {
    MorphMap map;
    map.setSize(252, 176);
    map.setCursor(0.0f, 1.0f);
    const auto x = map.getStripBounds(MorphMap::Axis::X);
    const auto y = map.getStripBounds(MorphMap::Axis::Y);
    EXPECT_NEAR(x.getX(), map.toPixels(0.0f, 0.0f).x, 0.01f);
    EXPECT_NEAR(x.getRight(), map.toPixels(1.0f, 0.0f).x, 0.01f);
    EXPECT_NEAR(y.getY(), map.toPixels(0.0f, 0.0f).y, 0.01f);
    EXPECT_NEAR(y.getBottom(), map.toPixels(0.0f, 1.0f).y, 0.01f);
}

TEST(MorphMapFitCard, AMapAsTallAsItIsWideHasAnExactlySquarePlot) {
    for (const int side : {252, 300, 320}) {
        MorphMap map;
        map.setSize(side, MorphMap::squareHeightFor(side));
        EXPECT_EQ(map.getPlotArea().getWidth(), map.getPlotArea().getHeight()) << side;
    }
}

TEST_F(ModuleComponentTest, FilterCardMapUsesTheCardsWholeContentWidthAndKeepsDotsInside) {
    ScopedFocusRings rings;
    FitFilterRig rig;
    ASSERT_TRUE(rig.map().isVisible());
    EXPECT_EQ(rig.map().getX() * 2 + rig.map().getWidth(), rig.card->getWidth())
        << "the map is centred and takes the card's whole content width";
    EXPECT_EQ(rig.map().getHeight(), MorphShapesCard::defaultMapHeight());
    expectCornersInsideTheBorder(rig.map(), synth::theme::Theme{}, "filter card");
    expectNoEmptySideBand(rig.map(), "filter card");
}

TEST_F(ModuleComponentTest, LfoCardMapUsesTheWholeWidthAndKeepsDotsInside) {
    ScopedFocusRings rings;
    AudioEngine engine;
    GraphEditor editor(engine);
    AppUndoManager undo;
    auto* lfo = new LFOModule();
    auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
    synth::LfoCustomShapes list;
    for (int i = 0; i < 3; ++i)
        list.shapes.push_back({"s" + juce::String(i),
                               synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                               {0.2f * (float)i + 0.1f, 0.5f}});
    lfo->setCustomShapes(list);
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(lfo, "shape")) = LFOModule::kCustomShapeIndex;
    ModuleComponent card(lfo, node->nodeID, editor, &undo);
    card.timerCallback();
    card.getCardBody()->flushPendingConditionUpdate();
    auto& map = card.getMorphCard()->getMap();
    ASSERT_TRUE(map.isVisible());
    expectCornersInsideTheBorder(map, synth::theme::Theme{}, "lfo card");
    expectNoEmptySideBand(map, "lfo card");
}

TEST_F(ModuleComponentTest, ShapesWindowMapKeepsDotsInsideAndHasNoSideBand) {
    ScopedFocusRings rings;
    ShapeRig rig;
    ShapeListEditor editor(rig.adapter, 0);
    editor.setSize(720, 460);
    expectCornersInsideTheBorder(editor.getMap(), synth::theme::Theme{}, "shape window");
    expectNoEmptySideBand(editor.getMap(), "shape window");
}

TEST(MorphMapFitCard, SquareChoiceRoundTripsAndUnsetSavesNothing) {
    synth::CardViewState state;
    EXPECT_TRUE(state.isDefault());
    for (const bool value : {false, true}) {
        state.squareMap = value;
        EXPECT_FALSE(state.isDefault());
        const auto back = synth::CardViewState::fromVar(juce::JSON::parse(juce::JSON::toString(state.toVar())));
        EXPECT_EQ(back.squareMap, std::optional<bool>(value));
    }
    EXPECT_FALSE(synth::CardViewState::fromVar(juce::JSON::parse("{\"squareMap\": 3}")).squareMap.has_value());
}

TEST(MorphMapFitCard, AModulesOwnChoiceBeatsTheAppDefault) {
    EXPECT_TRUE(MorphShapesCard::effectiveSquare(std::nullopt, true));
    EXPECT_FALSE(MorphShapesCard::effectiveSquare(std::nullopt, false));
    EXPECT_FALSE(MorphShapesCard::effectiveSquare(false, true));
    EXPECT_TRUE(MorphShapesCard::effectiveSquare(true, false));
}

TEST_F(ModuleComponentTest, SquareMapMakesAnExactSquarePlotAndTheCardGrowsAndReturns) {
    FitFilterRig rig;
    const int plain = rig.card->getHeight();
    EXPECT_FALSE(rig.custom().isSquareMap());
    rig.custom().setSquareMap(true);
    EXPECT_TRUE(rig.custom().isSquareMap());
    const auto plot = rig.map().getPlotArea();
    EXPECT_EQ(plot.getWidth(), plot.getHeight());
    EXPECT_GT(rig.card->getHeight(), plain);
    ASSERT_TRUE(rig.filter->getCardViewState().squareMap.has_value());

    rig.custom().setSquareMap(false);
    EXPECT_EQ(rig.card->getHeight(), plain) << "back to the default shape: exactly the old card";
}

TEST_F(ModuleComponentTest, SquareMapForAllSetsTheAppDefaultClearsTheOverrideAndCardsFollow) {
    FitFilterRig rig;
    rig.custom().setSquareMap(false);
    rig.custom().setSquareMapForAll(true);
    EXPECT_TRUE(rig.props.getUserSettings()->getBoolValue("squareMorphMaps", false));
    EXPECT_FALSE(rig.filter->getCardViewState().squareMap.has_value());
    EXPECT_TRUE(rig.custom().isSquareMap());
    EXPECT_EQ(rig.map().getPlotArea().getWidth(), rig.map().getPlotArea().getHeight());

    // A second module's card follows the default; its own choice would beat it.
    auto* second = new FilterModule();
    auto node = rig.engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(second));
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(second, "filterType")) =
        FilterModule::kCustomTypeIndex;
    ModuleComponent other(second, node->nodeID, rig.editor, &rig.undo);
    other.timerCallback();
    EXPECT_TRUE(other.getMorphCard()->isSquareMap());
    other.getMorphCard()->setSquareMap(false);
    EXPECT_FALSE(other.getMorphCard()->isSquareMap());
}

TEST_F(ModuleComponentTest, TheMapsRightClickMenuOffersSquareMapAndSquareMapForAll) {
    FitFilterRig rig;
    CapturedMenu menu;
    rig.map().showMenu = [&menu](juce::PopupMenu& m, juce::Rectangle<int>) { menu.capture(m); };
    const auto empty = rig.map().toPixels(0.97f, 0.03f);
    rig.map().mouseDown(makeCurveMouseEvent(rig.map(), empty,
                                            juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), false, empty));
    ASSERT_EQ(menu.items.size(), 3u);
    EXPECT_EQ(menu.items[0], "Four corners");
    EXPECT_EQ(menu.items[1], "Square map (this module)");
    EXPECT_EQ(menu.items[2], "Square map (all Filter and LFO modules)");
    EXPECT_TRUE(menu.run("Square map (this module)"));
    EXPECT_TRUE(rig.custom().isSquareMap());
    EXPECT_TRUE(menu.run("Square map (all Filter and LFO modules)"));
    EXPECT_TRUE(rig.props.getUserSettings()->getBoolValue("squareMorphMaps", false));
}

// --- 3D (Morph Z) ---
// the 3D pill on the Filter and LFO cards -- greyed under two shapes, one undo step,
// the Morph Z knob and the column it adds, the square map's height, and nothing changing outside Custom.

namespace {

struct DepthCardRig {
    static constexpr int kPressStepMs = 20;
    AudioEngine engine;
    juce::AudioProcessor* module = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    explicit DepthCardRig(bool lfo = false, bool custom = true, int shapeCount = 3) {
        if (lfo) {
            auto* m = new LFOModule();
            auto shapes = m->getCustomShapes();
            while ((int)shapes.shapes.size() < shapeCount)
                shapes.shapes.push_back(shapes.shapes.front());
            shapes.shapes.resize((size_t)shapeCount);
            m->setCustomShapes(shapes);
            module = m;
        } else {
            auto* m = new FilterModule();
            auto shapes = synth::CustomFilterShapes::defaultShapes();
            shapes.shapes.resize((size_t)shapeCount);
            m->setCustomShapes(shapes);
            module = m;
        }
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        if (custom)
            choose(lfo ? "shape" : "filterType", lfo ? LFOModule::kCustomShapeIndex : FilterModule::kCustomTypeIndex);
        card = std::make_unique<ModuleComponent>(module, node->nodeID, editor, &undo);
    }
    void choose(const juce::String& id, int index) {
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, id)) = index;
    }
    bool is3D() { return dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module, "morph3d"))->get(); }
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
    MorphShapesCard& custom() { return *card->getMorphCard(); }
    void press3D() {
        // The click and the card's new layout are two queued messages, one posting the other: wait for the layout
        // itself, a slow build (TSAN) does not reach it in one fixed wait.
        const bool on = !is3D();
        custom().get3DToggle().triggerClick();
        for (int i = 0; i < 100 && (is3D() != on || knobShown("Morph Z") != on); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(kPressStepMs);
        card->timerCallback();
    }
};

} // namespace

TEST_F(ModuleComponentTest, The3DPillIsGreyedWithAReasonUnderTwoShapes) {
    DepthCardRig rig(false, true, 1);
    auto& pill = rig.custom().get3DToggle();
    EXPECT_TRUE(pill.isVisible());
    EXPECT_FALSE(pill.isEnabled());
    EXPECT_TRUE(pill.getTooltip().contains("two or more shapes"));
}

TEST_F(ModuleComponentTest, The3DPillStaysPressableWhileOnWithOneShape) {
    DepthCardRig rig(false, true, 1);
    *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(rig.module, "morph3d")) = true;
    rig.card->timerCallback();
    EXPECT_TRUE(rig.custom().get3DToggle().isEnabled());
}

TEST_F(ModuleComponentTest, The3DPillWidensTheFilterCardByOneKnobColumnAsOneUndoStep) {
    DepthCardRig rig;
    const auto before = rig.card->getBounds();
    EXPECT_FALSE(rig.knobShown("Morph Z"));
    const int serial = rig.undo.getEditSerial();

    rig.press3D();
    EXPECT_TRUE(rig.is3D());
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    EXPECT_TRUE(rig.knobShown("Morph Z"));
    EXPECT_GT(rig.card->getWidth(), before.getWidth() + 30);
    EXPECT_LT(rig.card->getWidth(), before.getWidth() + 100);
    EXPECT_LE(rig.card->getHeight(), before.getHeight()) << "wider, never taller";
    EXPECT_NEAR(rig.knob("Morph Z")->getWidth(), rig.knob("Morph Y")->getWidth(), 1);

    rig.press3D();
    EXPECT_FALSE(rig.knobShown("Morph Z"));
    EXPECT_EQ(rig.card->getWidth(), before.getWidth());
    EXPECT_EQ(rig.card->getHeight(), before.getHeight());
}

TEST_F(ModuleComponentTest, The3DPillWidensTheLfoCardByOneKnobColumn) {
    DepthCardRig rig(true);
    const auto before = rig.card->getBounds();
    rig.press3D();
    EXPECT_TRUE(rig.knobShown("Morph Z"));
    EXPECT_GT(rig.card->getWidth(), before.getWidth() + 30);
    EXPECT_LE(rig.card->getHeight(), before.getHeight());
}

// The extra knob column moves controls sideways: they are at their new places at once (no shrink and regrow of the
// whole card's Custom controls), and a card beside this one is pushed clear of the wider card.
TEST_F(ModuleComponentTest, The3DPillsWiderCardKeepsItsControlsUpAndMakesRoomBesideIt) {
    cardbody_test::CardCanvas canvas;
    auto filter = std::make_unique<FilterModule>();
    filter->setCustomShapes(synth::CustomFilterShapes::defaultShapes());
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter.get(), "filterType")) =
        FilterModule::kCustomTypeIndex;
    const auto id = canvas.add(std::move(filter), 100, 100);
    canvas.editor.updateComponents();
    auto* card = canvas.card(id);
    ASSERT_NE(card, nullptr);
    const int beside = card->getRight() + 40; // clear of the card now, inside the wider one
    const auto neighbour = canvas.add(std::make_unique<LFOModule>(), beside, card->getY());
    canvas.editor.updateComponents();
    card = canvas.card(id);
    ASSERT_FALSE(card->getBounds().intersects(canvas.card(neighbour)->getBounds()));

    card->getCardBody()->setForceAnimateForTest(true);
    card->getMorphCard()->get3DToggle().triggerClick();
    // The click is a posted message.
    ASSERT_TRUE(
        synth::test::waitUntil([&] { return canvas.card(id)->getMorphCard()->get3DToggle().getToggleState(); }));
    synth::test::flushMessageQueue();
    card = canvas.card(id);

    EXPECT_FALSE(card->getCardBody()->isSwapMotionRunning());
    EXPECT_GT(card->getRight(), beside) << "the card did grow into the neighbour's place";
    EXPECT_FALSE(card->getBounds().intersects(canvas.card(neighbour)->getBounds()));
}

TEST_F(ModuleComponentTest, ALadderTypeIgnores3D) {
    DepthCardRig flat(false, false);
    DepthCardRig deep(false, false);
    *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(deep.module, "morph3d")) = true;
    deep.card = std::make_unique<ModuleComponent>(deep.module, deep.node->nodeID, deep.editor, &deep.undo);
    EXPECT_FALSE(deep.knobShown("Morph Z"));
    EXPECT_EQ(deep.card->getWidth(), flat.card->getWidth());
    EXPECT_EQ(deep.card->getHeight(), flat.card->getHeight());
}

TEST_F(ModuleComponentTest, ASquareMapStaysSquareIn3D) {
    DepthCardRig rig;
    rig.custom().setSquareMap(true);
    rig.press3D();
    const auto plot = rig.custom().getMap().getPlotArea();
    EXPECT_NEAR(plot.getWidth(), plot.getHeight(), 1.0f);
}
