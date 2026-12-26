// LfoShapesWindowTests.cpp -- the shared shape list editor window, opened for an LFO: title, the list it shows, and
// edits (add, duplicate, rename, draw, delete, the cursor) reaching the module, each undoable.
#include "../../Graph/ModuleComponent/ModuleComponentTestFixture.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/ShapeEditor/LfoShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/ShapeEditorWindow.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeFlyout.h"

using namespace synth::ui;

namespace {

struct LfoWindowRig {
    AudioEngine engine;
    LFOModule* lfo = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;
    std::unique_ptr<ShapeListEditor> window;

    LfoWindowRig() {
        lfo = new LFOModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
        card = std::make_unique<ModuleComponent>(lfo, node->nodeID, editor, &undo);
    }

    /** Opens the window through the card's entry point; a headless runner cannot show a real one. */
    ShapeListEditor& open(int shape = 0) {
        test_hooks::shapeEditorWindowHookForTest() = [this](std::unique_ptr<ShapeListEditor> e) {
            window = std::move(e);
        };
        card->openShapesWindow(shape);
        test_hooks::shapeEditorWindowHookForTest() = nullptr;
        return *window;
    }
};

void click(juce::Button& button) { button.onClick(); }

const std::vector<float> kCorners[] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};

/** Runs the menu's "Four corners" item; false when it has none. */
bool runFourCorners(juce::PopupMenu& menu) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == "Four corners" && it.getItem().action != nullptr) {
            it.getItem().action();
            return true;
        }
    return false;
}

/** Opens the card's shape window, picks Four corners from its map menu and ticks once. */
void expectWindowFourCorners(ModuleComponent& card) {
    std::unique_ptr<ShapeListEditor> window;
    test_hooks::shapeEditorWindowHookForTest() = [&window](std::unique_ptr<ShapeListEditor> e) {
        window = std::move(e);
    };
    card.getMorphCard()->getEditButton().onClick();
    test_hooks::shapeEditorWindowHookForTest() = nullptr;
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->getMap().extendMenu != nullptr);
    juce::PopupMenu menu;
    window->getMap().extendMenu(menu);
    ASSERT_TRUE(runFourCorners(menu));
    EXPECT_EQ(window->getMap().getDots().size(), 4u);
    EXPECT_FLOAT_EQ(window->getMap().getCursor().x, 0.5f);
}

std::vector<MorphMap::Dot> dots(std::initializer_list<std::pair<const char*, float>> list) {
    std::vector<MorphMap::Dot> out;
    for (const auto& [name, x] : list)
        out.push_back({name, x, x, {}, -1});
    return out;
}

constexpr float kRingDepth = 0.8f;

/** A card on a Custom Filter or LFO whose shapes have x, y, a depth and one further position value. */
template <class Module>
struct DepthRig {
    AudioEngine engine;
    Module* module = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    DepthRig(int count, bool threeD) {
        module = new Module();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        auto list = module->getCustomShapes();
        const auto seed = list.shapes.front();
        list.shapes.clear();
        for (int i = 0; i < count; ++i) {
            auto shape = seed;
            const float t = 0.1f + 0.1f * (float)i;
            shape.name = "s" + juce::String(i);
            shape.position = {t, t, t + 0.05f, t + 0.15f};
            shape.colourIndex = i;
            list.shapes.push_back(shape);
        }
        module->setCustomShapes(list);
        set("morph3d", threeD ? 1.0f : 0.0f);
        set("morphZ", kRingDepth);
        card = std::make_unique<ModuleComponent>(module, node->nodeID, editor, &undo);
        if constexpr (std::is_same_v<Module, LFOModule>)
            set("shape", (float)LFOModule::kCustomShapeIndex);
        else
            set("filterType", (float)FilterModule::kCustomTypeIndex);
        card->timerCallback();
    }

    juce::RangedAudioParameter& parameter(const char* id) {
        return *dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(module, id));
    }
    void set(const char* id, float plain) { parameter(id).setValueNotifyingHost(parameter(id).convertTo0to1(plain)); }
    float get(const char* id) { return parameter(id).convertFrom0to1(parameter(id).getValue()); }
    MorphShapesCard& morph() { return *card->getMorphCard(); }
    auto shapes() { return module->getCustomShapes().shapes; }
};

/** Everything after x and y. */
std::vector<float> pastXY(const std::vector<float>& position) {
    return position.size() > 2 ? std::vector<float>(position.begin() + 2, position.end()) : std::vector<float>{};
}

template <class Module>
void expectFourCornersKeepsTheRestOfEachPosition(int count, bool threeD) {
    SCOPED_TRACE(juce::String(count) + (threeD ? " shapes, 3D on" : " shapes, 3D off"));
    DepthRig<Module> rig(count, threeD);
    const auto before = rig.shapes();
    rig.morph().fourCorners();
    const auto after = rig.shapes();
    ASSERT_EQ((int)after.size(), juce::jmax(4, count));
    for (int i = 0; i < count; ++i) {
        const auto& was = before[(size_t)i].position;
        const auto& now = after[(size_t)i].position;
        ASSERT_EQ(now.size(), was.size()) << i;
        EXPECT_EQ(pastXY(now), pastXY(was)) << i;
        if (i < 4) {
            EXPECT_EQ(now[0], kCorners[i][0]) << i;
            EXPECT_EQ(now[1], kCorners[i][1]) << i;
        } else {
            EXPECT_TRUE(after[(size_t)i] == before[(size_t)i]) << "past the fourth nothing changes: " << i;
        }
    }
    for (int i = count; i < 4; ++i) {
        const auto& added = after[(size_t)i].position;
        ASSERT_EQ(added.size(), threeD ? 3u : 2u) << i;
        if (threeD) {
            EXPECT_NEAR(added[2], kRingDepth, 1.0e-4f) << i;
        }
    }
    EXPECT_NEAR(rig.get("morphZ"), kRingDepth, 1.0e-4f);
}

template <class Module>
void expectOneUndoRestoresEverything(int count, bool threeD) {
    SCOPED_TRACE(juce::String(count) + (threeD ? " shapes, 3D on" : " shapes, 3D off"));
    DepthRig<Module> rig(count, threeD);
    rig.set("morphX", 0.2f);
    rig.set("morphY", 0.7f);
    const auto before = rig.module->getCustomShapes();
    const int serial = rig.undo.getEditSerial();
    rig.morph().fourCorners();
    ASSERT_EQ(rig.undo.getEditSerial(), serial + 1);
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.module->getCustomShapes() == before) << "shapes and whole positions";
    EXPECT_NEAR(rig.get("morphX"), 0.2f, 1.0e-4f);
    EXPECT_NEAR(rig.get("morphY"), 0.7f, 1.0e-4f);
    EXPECT_NEAR(rig.get("morphZ"), kRingDepth, 1.0e-4f);
}

template <class Module>
void expectDeletingBelowFourLeavesTheRestInPlace(bool threeD) {
    SCOPED_TRACE(threeD ? "3D on" : "3D off");
    DepthRig<Module> rig(6, threeD);
    rig.morph().fourCorners();
    auto expected = rig.shapes();
    while (expected.size() > 1) {
        rig.morph().getMap().onDeleteDot(1);
        expected.erase(expected.begin() + 1);
        const auto now = rig.shapes();
        ASSERT_EQ(now.size(), expected.size());
        for (size_t i = 0; i < now.size(); ++i)
            EXPECT_EQ(now[i].position, expected[i].position) << now.size() << " shapes left, " << i;
    }
}

/** The curve view a card shows under the morph cursor: the LFO's custom wave editor or the Filter's curve view. */
template <class Module>
CurveEditorComponent& cardCurve(DepthRig<Module>& rig) {
    if constexpr (std::is_same_v<Module, LFOModule>) {
        for (auto* child : rig.card->getChildren())
            if (child->getTitle() == "LFO custom wave")
                return *dynamic_cast<CurveEditorComponent*>(child);
        jassertfalse;
    }
    return rig.morph().getCurveView();
}

/** Animations on and no Reduce Motion, whatever the machine running the test is set to. */
struct FullMotion {
    FullMotion() {
        setAnimationMode(AnimationMode::full);
        setReducedMotionForTest(false);
    }
    ~FullMotion() {
        setAnimationMode(AnimationMode::followSystem);
        setReducedMotionForTest(std::nullopt);
    }
};

/** How far the drawn line is from `from`, at its furthest column. */
float lineDistance(const CurveEditorComponent& curve, const std::vector<juce::Point<float>>& from) {
    const auto now = curve.getDrawnCurvePointsForTest();
    float furthest = 0.0f;
    for (float x = from.front().x; x <= from.back().x; x += 4.0f)
        furthest = juce::jmax(furthest, std::abs(line_morph::lineYAt(now, x) - line_morph::lineYAt(from, x)));
    return furthest;
}

/** Four corners changes which curve the card shows; frame by frame the line eases there, through a card tick too. */
template <class Module>
void expectFourCornersMorphsTheCardCurve() {
    SCOPED_TRACE((std::is_same_v<Module, LFOModule> ? "LFO" : "Filter"));
    const FullMotion motion;
    DepthRig<Module> rig(4, false);
    auto list = rig.module->getCustomShapes();
    for (size_t i = 0; i < list.shapes.size(); ++i) {
        list.shapes[i].curve.points = {{0.0f, 0.1f, 0.0f}, {0.5f, 0.3f * (float)i, 0.0f}, {1.0f, 0.1f, 0.0f}};
        list.shapes[i].curve.sanitise();
    }
    rig.module->setCustomShapes(list);
    rig.set("morphX", 0.4f); // on the last dot, whose curve peaks highest
    rig.set("morphY", 0.4f);
    rig.card->timerCallback();
    auto& curve = cardCurve(rig);
    if (curve.getWidth() == 0)
        curve.setSize(200, 80);
    curve.getMorphTweenForTest().forceAnimateForTest(true);
    curve.getPointTweenForTest().forceAnimateForTest(true);
    const auto before = curve.getDrawnCurvePointsForTest();

    rig.morph().fourCorners();
    rig.card->timerCallback();
    std::vector<float> frames{lineDistance(curve, before)};
    juce::String state;
    const auto note = [&curve, &state, &frames] {
        auto& point = curve.getPointTweenForTest();
        auto& morph = curve.getMorphTweenForTest();
        state << " [" << juce::String(frames.back(), 1) << " p" << (int)point.isAnimating() << " "
              << juce::String(point.offsetFor(1).y, 1) << " m" << (int)morph.isAnimating() << " "
              << juce::String(morph.offsetFor(0).y, 2) << "]";
    };
    note();
    for (int i = 1; i <= 20; ++i) {
        // Time since the glide began, not since the last step.
        curve.getMorphTweenForTest().stepForTest(16.0 * i);
        curve.getPointTweenForTest().stepForTest(16.0 * i);
        if (i == 3)
            rig.card->timerCallback();
        frames.push_back(lineDistance(curve, before));
        if (i <= 4)
            note();
    }
    SCOPED_TRACE(state + " reduced " + juce::String((int)prefersReducedMotion()) + " off " +
                 juce::String((int)animationsOff()));
    const float travelled = frames.back();
    ASSERT_GT(travelled, 5.0f) << "the card shows another curve";
    EXPECT_LT(frames.front(), 1.0f) << "the old line is still drawn when the choice is made";
    for (size_t i = 1; i < frames.size(); ++i)
        EXPECT_LT(std::abs(frames[i] - frames[i - 1]), travelled * 0.5f) << "no jump at frame " << i;
    EXPECT_NEAR(rig.morph().getMap().getCursor().x, 0.5f, 1.0e-4f) << "the ring stays in the middle";
}

} // namespace

TEST_F(ModuleComponentTest, FourCornersMorphsTheLfoAndFilterCardCurves) {
    expectFourCornersMorphsTheCardCurve<LFOModule>();
    expectFourCornersMorphsTheCardCurve<FilterModule>();
}

TEST_F(ModuleComponentTest, TheCardOpensTheShapesWindowForAnLfoWithItsTitleAndOneShape) {
    LfoWindowRig rig;
    auto& editor = rig.open(0);
    EXPECT_EQ(editor.getNumShapes(), 1);
    EXPECT_EQ(editor.getSelected(), 0);
    EXPECT_TRUE(editor.getWindowTitle().startsWith("LFO shapes: "));
    EXPECT_EQ(editor.getCurveEditor().getModel().getNumNodes(), (int)rig.lfo->getCustomWave().points.size());
}

TEST_F(ModuleComponentTest, NoShapesWindowOpensForAModuleThatIsNotAnLfo) {
    AudioEngine engine;
    GraphEditor editor{engine};
    auto* gain = new AttenuverterModule();
    auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(gain));
    ModuleComponent card(gain, node->nodeID, editor, nullptr);
    EXPECT_EQ(card.openShapesWindow(0), nullptr);
}

TEST_F(ModuleComponentTest, EditsInTheShapesWindowReachTheLfoAndUndo) {
    LfoWindowRig rig;
    auto& editor = rig.open(0);
    const int serial = rig.undo.getEditSerial();

    click(editor.getAddButton());
    ASSERT_EQ(rig.lfo->getCustomShapes().shapes.size(), 2u);
    EXPECT_EQ(editor.getSelected(), 1);
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);

    click(editor.getDuplicateButton());
    ASSERT_EQ(rig.lfo->getCustomShapes().shapes.size(), 3u);
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[2].curve, rig.lfo->getCustomShapes().shapes[1].curve);

    click(editor.getRenameButton());
    editor.getMap().onRenameDot(2, "wobble");
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes[2].name, "wobble");

    editor.setSelected(0);
    editor.applyDrawShape(DrawShape::Square);
    int steps = 0;
    const auto& drawn = rig.lfo->getCustomShapes().shapes[0].curve;
    for (size_t i = 1; i < drawn.points.size(); ++i)
        steps += drawn.points[i].x == drawn.points[i - 1].x ? 1 : 0;
    EXPECT_GE(steps, 2) << "the drawn square has vertical steps";

    editor.setSelected(2);
    click(editor.getDeleteButton());
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes.size(), 2u);

    for (int i = 0; i < 5; ++i)
        rig.undo.undo();
    EXPECT_TRUE(rig.lfo->getCustomShapes().isDefault());
}

TEST_F(ModuleComponentTest, TheShapesWindowCursorMovesTheLfoMorphKnobs) {
    LfoWindowRig rig;
    auto& editor = rig.open(0);
    (void)editor;
    auto adapter = LfoShapesAdapter(*rig.lfo, &rig.undo, rig.engine.getGraph(), rig.node->nodeID, "LFO");
    adapter.setCursor({0.25f, 0.75f});
    EXPECT_NEAR(rig.lfo->getCurrentMorphX(), 0.25f, 1e-4f);
    EXPECT_NEAR(rig.lfo->getCurrentMorphY(), 0.75f, 1e-4f);
    EXPECT_TRUE(adapter.hasCursor());
}

TEST_F(ModuleComponentTest, ANewShapeStartsAsACopyOfTheBlendAtTheCursor) {
    LfoWindowRig rig;
    auto adapter = LfoShapesAdapter(*rig.lfo, &rig.undo, rig.engine.getGraph(), rig.node->nodeID, "LFO");
    const auto item = adapter.makeShapeAt(0.2f, 0.3f);
    EXPECT_EQ(item.position, (std::vector<float>{0.2f, 0.3f}));
    ASSERT_GE(item.curve.points.size(), 2u);
    for (float x : {0.1f, 0.4f, 0.8f})
        EXPECT_NEAR(item.curve.evaluate(x), rig.lfo->getCustomWave().evaluate(x), 0.05f);
}

TEST_F(ModuleComponentTest, ACopiedBlendKeepsOnlyThePointsItNeeds) {
    LfoWindowRig rig;
    auto adapter = LfoShapesAdapter(*rig.lfo, &rig.undo, rig.engine.getGraph(), rig.node->nodeID, "LFO");
    synth::LfoCustomShapes list;
    list.shapes.push_back({"sine", synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::SoftSine), {0.5f, 0.5f}});
    rig.lfo->setCustomShapes(list);
    const auto item = adapter.makeShapeAt(0.2f, 0.3f);
    EXPECT_LT(item.curve.points.size(), (size_t)synth::LfoCustomWave::kMaxPoints);
    for (int i = 0; i <= 100; ++i)
        EXPECT_NEAR(item.curve.evaluate((float)i / 100.0f), list.shapes[0].curve.evaluate((float)i / 100.0f), 0.03f);
}

TEST_F(ModuleComponentTest, FourCornersWorksInTheLfoShapeWindow) {
    LfoWindowRig rig;
    *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(rig.lfo, "shape")) = LFOModule::kCustomShapeIndex;
    *dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(rig.lfo, "morphX")) = 0.2f;
    rig.card->timerCallback();
    expectWindowFourCorners(*rig.card);
    EXPECT_EQ(rig.lfo->getCustomShapes().shapes.size(), 4u);
}

TEST_F(ModuleComponentTest, FourCornersWorksOnTheFilterCardAndItsShapeWindow) {
    for (const bool throughWindow : {false, true}) {
        AudioEngine engine;
        auto* filter = new FilterModule();
        auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(filter));
        GraphEditor editor{engine};
        AppUndoManager undo;
        auto shapes = synth::CustomFilterShapes::defaultShapes();
        shapes.shapes.resize(1);
        filter->setCustomShapes(shapes);
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) =
            FilterModule::kCustomTypeIndex;
        ModuleComponent card(filter, node->nodeID, editor, &undo);
        if (throughWindow)
            expectWindowFourCorners(card);
        else
            card.getMorphCard()->fourCorners();
        const auto after = filter->getCustomShapes().shapes;
        ASSERT_EQ(after.size(), 4u) << throughWindow;
        for (size_t i = 0; i < 4; ++i)
            EXPECT_EQ(after[i].position, kCorners[i]) << throughWindow << " corner " << i;
    }
}

TEST_F(ModuleComponentTest, FourCornersDotsGlideAndNewOnesGrowAndUndoGoesBack) {
    MorphMap::setAnimateOffScreenForTest(true);
    MorphMap map;
    map.setBounds(0, 0, 300, 200);
    map.setDots(dots({{"a", 0.5f}}));
    const auto four = dots({{"a", 0.0f}, {"b", 1.0f}, {"c", 0.0f}, {"d", 1.0f}});
    map.setDots(four, true);
    EXPECT_TRUE(map.isMoveGliding());
    EXPECT_TRUE(map.isMoving()) << "the three new dots grow in";
    map.setDots(four, false);
    EXPECT_TRUE(map.isMoveGliding()) << "the same dots again leave the glide running";
    EXPECT_FLOAT_EQ(map.getDrawnDot(0).x, 0.5f);

    map.stepMoveGlideForTest(1000.0);
    map.stepMotionForTest(1000.0);
    map.setDots(dots({{"a", 0.5f}}), true);
    EXPECT_TRUE(map.isMoveGliding());
    EXPECT_EQ(map.getNumLeavingDots(), 3);

    map.setDots(dots({{"x", 0.1f}, {"y", 0.9f}}), true);
    EXPECT_FALSE(map.isMoveGliding()) << "a different list lands at once";
    MorphMap::setAnimateOffScreenForTest(false);
}

TEST_F(ModuleComponentTest, ClosingTheShapesWindowMidDepthDragLeavesTheNextUndoStepAlone) {
    LfoWindowRig rig;
    auto& graph = rig.engine.getGraph();
    const auto depth = [&rig] { return findParameterByID(rig.lfo, "morphZ")->getValue(); };
    auto adapter = std::make_unique<LfoShapesAdapter>(*rig.lfo, &rig.undo, graph, rig.node->nodeID, "LFO");
    adapter->beginDepthGesture();
    adapter->setCursorDepth(0.9f);
    ASSERT_NEAR(depth(), 0.9f, 0.01f);
    adapter.reset(); // the window closed under the drag, so no end arrives

    LfoShapesAdapter reopened(*rig.lfo, &rig.undo, graph, rig.node->nodeID, "LFO");
    reopened.setCursorDepth(0.2f);
    ASSERT_NEAR(depth(), 0.2f, 0.01f);
    ASSERT_TRUE(rig.undo.canUndo());
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_NEAR(depth(), 0.9f, 0.01f);
}

TEST_F(ModuleComponentTest, ClosingTheShapesWindowMidCursorDragLeavesTheNextUndoStepAlone) {
    LfoWindowRig rig;
    auto& graph = rig.engine.getGraph();
    auto adapter = std::make_unique<LfoShapesAdapter>(*rig.lfo, &rig.undo, graph, rig.node->nodeID, "LFO");
    adapter->beginCursorGesture();
    adapter->setCursor({0.9f, 0.8f});
    adapter.reset(); // the window closed under the drag, so no end arrives

    LfoShapesAdapter reopened(*rig.lfo, &rig.undo, graph, rig.node->nodeID, "LFO");
    reopened.beginCursorGesture();
    reopened.setCursor({0.2f, 0.3f});
    reopened.endCursorGesture();
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_NEAR(rig.lfo->getCurrentMorphX(), 0.9f, 0.01f);
    EXPECT_NEAR(rig.lfo->getCurrentMorphY(), 0.8f, 0.01f);
}

TEST_F(ModuleComponentTest, TheLfoWindowsShapeListOpensTheFormulaBoxAndUseIsOneUndoStep) {
    LfoWindowRig rig;
    auto& editor = rig.open(0);
    const auto before = rig.lfo->getCustomWave();
    const int serial = rig.undo.getEditSerial();

    std::unique_ptr<DrawShapeFlyout> flyout;
    test_hooks::drawShapeFlyoutHookForTest() = [&](std::unique_ptr<DrawShapeFlyout> f) { flyout = std::move(f); };
    std::unique_ptr<juce::Component> opened;
    test_hooks::popoverLauncherForTest() = [&](std::unique_ptr<juce::Component> c, juce::Rectangle<int>) {
        opened = std::move(c);
        return nullptr;
    };
    editor.getDrawPenButton().onOpenMenu();
    ASSERT_NE(flyout, nullptr);
    ASSERT_NE(flyout->getRow(DrawShape::Formula), nullptr);
    EXPECT_TRUE(flyout->keyPressed(juce::KeyPress(juce::KeyPress::endKey)));
    EXPECT_EQ(flyout->getFocusedShape(), DrawShape::Formula) << "the last row";
    EXPECT_TRUE(flyout->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    test_hooks::drawShapeFlyoutHookForTest() = nullptr;
    test_hooks::popoverLauncherForTest() = nullptr;

    auto* box = dynamic_cast<FormulaPanel*>(opened.get());
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(rig.undo.getEditSerial(), serial) << "opening changes nothing";
    box->setText("sin(3*pi*x");
    box->use();
    EXPECT_TRUE(rig.lfo->getCustomWave() == before) << "nor does a mistake";

    box->setText("sin(3*pi*x)*x");
    box->use();
    const auto wave = rig.lfo->getCustomWave();
    EXPECT_FALSE(wave == before);
    EXPECT_NEAR(wave.evaluate(0.5f), 0.5f, 0.01f);
    EXPECT_NEAR(wave.evaluate(0.75f), 0.25f, 0.01f) << "sin(1.5 pi) * 0.5";
    EXPECT_EQ(rig.undo.getEditSerial(), serial + 1);
    rig.undo.undo();
    EXPECT_TRUE(rig.lfo->getCustomWave() == before);
}

// Four corners moves dots in x and y only, with 3D on and off.
TEST_F(ModuleComponentTest, FourCornersKeepsEveryDotsDepthAndLaterPositionValues) {
    for (const bool threeD : {false, true})
        for (const int count : {1, 3, 4, 6}) {
            expectFourCornersKeepsTheRestOfEachPosition<LFOModule>(count, threeD);
            expectFourCornersKeepsTheRestOfEachPosition<FilterModule>(count, threeD);
        }
}

TEST_F(ModuleComponentTest, FourCornersUndoRestoresWholePositionsAndTheCursor) {
    for (const bool threeD : {false, true})
        for (const int count : {1, 6}) {
            expectOneUndoRestoresEverything<LFOModule>(count, threeD);
            expectOneUndoRestoresEverything<FilterModule>(count, threeD);
        }
}

TEST_F(ModuleComponentTest, DeletingShapesAfterFourCornersLeavesTheOtherDotsWhereTheyAre) {
    for (const bool threeD : {false, true}) {
        expectDeletingBelowFourLeavesTheRestInPlace<LFOModule>(threeD);
        expectDeletingBelowFourLeavesTheRestInPlace<FilterModule>(threeD);
    }
}

TEST_F(ModuleComponentTest, FourCornersSelectsNoneOfTheDotsItAdds) {
    for (const int count : {1, 3})
        for (const int selected : {-1, 0}) {
            SCOPED_TRACE(juce::String(count) + " shapes, selected " + juce::String(selected));
            DepthRig<LFOModule> rig(count, true);
            auto& map = rig.morph().getMap();
            map.setSelected(selected);
            rig.morph().fourCorners();
            EXPECT_EQ(map.getSelected(), selected);
            if (selected < 0) {
                EXPECT_NEAR(map.getShownDepth(), kRingDepth, 1.0e-4f) << "the ring's depth, not an added dot's";
            }

            std::unique_ptr<ShapeListEditor> window;
            DepthRig<LFOModule> other(count, true);
            test_hooks::shapeEditorWindowHookForTest() = [&window](std::unique_ptr<ShapeListEditor> e) {
                window = std::move(e);
            };
            other.card->openShapesWindow(0);
            test_hooks::shapeEditorWindowHookForTest() = nullptr;
            ASSERT_NE(window, nullptr);
            // The window always has a shape selected: its own, which Four corners leaves alone.
            const int picked = selected < 0 ? count - 1 : selected;
            window->setSelected(picked);
            juce::PopupMenu menu;
            window->getMap().extendMenu(menu);
            ASSERT_TRUE(runFourCorners(menu));
            EXPECT_EQ(window->getSelected(), picked) << "window";
            EXPECT_EQ(window->getMap().getSelected(), picked) << "window map";
        }
}
