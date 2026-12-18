// MorphMapFit tests: the morph map's plot uses the whole width its host gives it, a dot or the cursor at any corner
// (with its selected ring and its keyboard stop's ring) lies inside the plot's border in every theme, and the card's
// map can be an exact square by the module's own choice or the app-wide default.
#include "../../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/CardViewState.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

constexpr juce::Point<float> kCorners[] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};

/** Dots at the four corners and the cursor on each in turn: the drawn dot, its selected ring and the keyboard stops'
    rings are whole inside the plot, and the plot's own ring (a theme's thickness, in) stands outside all of them. */
void expectCornersInsideTheBorder(MorphMap& map, const synth::theme::Theme& theme, const juce::String& what) {
    const auto plot = map.getPlotArea();
    const auto border = plot.expanded(kFocusRingGap - focusRingThickness(theme));
    constexpr float kRing = MorphMap::kDotRadius + MorphMap::kDotRingGap + 1.0f;
    std::vector<MorphMap::Dot> dots;
    for (size_t i = 0; i < 4; ++i)
        dots.push_back({"d" + juce::String((int)i), kCorners[i].x, kCorners[i].y, std::nullopt, (int)i});
    map.setDots(dots);
    for (int i = 0; i < 4; ++i) {
        map.setSelected(i);
        const auto c = map.getDotCentre(i);
        EXPECT_TRUE(plot.contains(juce::Rectangle<float>(kRing * 2.0f, kRing * 2.0f).withCentre(c)))
            << what << " dot " << i << ": its selected ring crosses the border";
        ASSERT_NE(map.getDotStop(i), nullptr);
        EXPECT_TRUE(border.contains(map.getDotStop(i)->getBounds().toFloat()))
            << what << " dot " << i << ": its keyboard ring crosses the border";
    }
    for (const auto corner : kCorners) {
        map.setCursor(corner.x, corner.y);
        const auto c = map.getCursorCentre();
        EXPECT_TRUE(plot.contains(juce::Rectangle<float>(16.0f, 16.0f).withCentre(c)))
            << what << " cursor at " << corner.x << "," << corner.y;
        EXPECT_TRUE(border.contains(map.getCursorStop()->getBounds().toFloat())) << what << " cursor ring";
        // The pointer maps back to the same place, so a drag, a hit test and the keys agree with the drawing.
        const auto back = map.toMap(c);
        EXPECT_NEAR(back.x, corner.x, 1e-4f);
        EXPECT_NEAR(back.y, corner.y, 1e-4f);
    }
}

void expectNoEmptySideBand(MorphMap& map, const juce::String& what) {
    const auto plot = map.getPlotArea();
    EXPECT_NEAR((float)map.getWidth() - plot.getRight(), MorphMap::kPlotMargin, 0.01f)
        << what << ": an empty band stands right of the plot";
    EXPECT_GT(plot.getX(), MorphMap::kPlotMargin) << what << ": the left side keeps the sliders' room";
}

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

TEST(MorphMapFit, CornerDotsCursorAndRingsLieInsideTheBorderInEveryTheme) {
    setFocusRingsShownForTest(true);
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lf;
        lf.applyTheme(theme);
        MorphMap map;
        map.setLookAndFeel(&lf);
        map.setSize(252, 176);
        expectCornersInsideTheBorder(map, theme, "map " + theme.id);
        expectNoEmptySideBand(map, "map " + theme.id);
        map.setLookAndFeel(nullptr);
    }
}

TEST(MorphMapFit, SlidersSpanTheDotsTravelSoAThumbIsLevelWithItsDot) {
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

TEST(MorphMapFit, AMapAsTallAsItIsWideHasAnExactlySquarePlot) {
    for (const int side : {252, 300, 320}) {
        MorphMap map;
        map.setSize(side, MorphMap::squareHeightFor(side));
        EXPECT_EQ(map.getPlotArea().getWidth(), map.getPlotArea().getHeight()) << side;
    }
}

TEST_F(ModuleComponentTest, FilterCardMapUsesTheCardsWholeContentWidthAndKeepsDotsInside) {
    setFocusRingsShownForTest(true);
    FitFilterRig rig;
    ASSERT_TRUE(rig.map().isVisible());
    EXPECT_EQ(rig.map().getX() * 2 + rig.map().getWidth(), rig.card->getWidth())
        << "the map is centred and takes the card's whole content width";
    EXPECT_EQ(rig.map().getHeight(), MorphShapesCard::defaultMapHeight());
    expectCornersInsideTheBorder(rig.map(), synth::theme::builtInThemes().front(), "filter card");
    expectNoEmptySideBand(rig.map(), "filter card");
}

TEST_F(ModuleComponentTest, LfoCardMapUsesTheWholeWidthAndKeepsDotsInside) {
    setFocusRingsShownForTest(true);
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
    expectCornersInsideTheBorder(map, synth::theme::builtInThemes().front(), "lfo card");
    expectNoEmptySideBand(map, "lfo card");
}

TEST_F(ModuleComponentTest, ShapesWindowMapKeepsDotsInsideAndHasNoSideBand) {
    setFocusRingsShownForTest(true);
    ShapeRig rig;
    ShapeListEditor editor(rig.adapter, 0);
    editor.setSize(720, 460);
    expectCornersInsideTheBorder(editor.getMap(), synth::theme::builtInThemes().front(), "shape window");
    expectNoEmptySideBand(editor.getMap(), "shape window");
}

TEST(MorphMapFit, SquareChoiceRoundTripsAndUnsetSavesNothing) {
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

TEST(MorphMapFit, AModulesOwnChoiceBeatsTheAppDefault) {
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
    ASSERT_EQ(menu.items.size(), 2u);
    EXPECT_EQ(menu.items[0], "Square map");
    EXPECT_EQ(menu.items[1], "Square map for all");
    EXPECT_TRUE(menu.run("Square map"));
    EXPECT_TRUE(rig.custom().isSquareMap());
    EXPECT_TRUE(menu.run("Square map for all"));
    EXPECT_TRUE(rig.props.getUserSettings()->getBoolValue("squareMorphMaps", false));
}
