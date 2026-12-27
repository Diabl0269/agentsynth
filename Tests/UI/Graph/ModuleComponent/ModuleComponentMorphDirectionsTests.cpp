// ModuleComponentMorphDirectionsTests.cpp -- Morph 4, 5 and 6 on the Filter and LFO cards: the + pill, its knob and
// bar, what the bars set (the selected shape, else the position), removing a direction, and greying without enough
// shapes.
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "ModuleComponentTestFixture.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodySwapTestSeam.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"

using namespace synth::ui;

namespace {

// The card's parts are found through its component tree: including the card section's own header would pull the
// curve editor into this file for nothing.
template <typename T>
T* findChild(juce::Component& parent, const std::function<bool(T&)>& wanted) {
    for (auto* child : parent.getChildren())
        if (auto* typed = dynamic_cast<T*>(child); typed != nullptr && wanted(*typed))
            return typed;
    return nullptr;
}

juce::MouseEvent press(juce::Component& c, juce::Point<float> at, int button) {
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            at,
            juce::ModifierKeys(button),
            juce::MouseInputSource::defaultPressure,
            juce::MouseInputSource::defaultOrientation,
            juce::MouseInputSource::defaultRotation,
            juce::MouseInputSource::defaultTiltX,
            juce::MouseInputSource::defaultTiltY,
            &c,
            &c,
            now,
            at,
            now,
            1,
            false};
}

void click(MorphMap& map, juce::Point<float> at) {
    map.mouseDown(press(map, at, juce::ModifierKeys::leftButtonModifier));
    map.mouseUp(press(map, at, juce::ModifierKeys::leftButtonModifier));
}

/** Runs the menu item called `text`; false when the menu has none. */
bool runItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu, false); it.next();)
        if (it.getItem().text == text && it.getItem().action) {
            it.getItem().action();
            return true;
        }
    return false;
}

/** Every dot on its own spot, away from the ring, so a click on a dot picks that dot. */
template <typename Shapes>
void spread(Shapes& shapes) {
    for (size_t i = 0; i < shapes.size(); ++i) {
        shapes[i].name = "Shape " + juce::String((int)i + 1);
        shapes[i].position = {0.1f + 0.2f * (float)(i % 4), i < 4 ? 0.15f : 0.85f};
    }
}

struct DirectionRig {
    AudioEngine engine;
    juce::AudioProcessor* module = nullptr;
    juce::AudioProcessorGraph::Node::Ptr node;
    GraphEditor editor{engine};
    AppUndoManager undo;
    std::unique_ptr<ModuleComponent> card;

    explicit DirectionRig(int shapeCount, bool lfo = true) {
        if (lfo) {
            auto* m = new LFOModule();
            auto shapes = m->getCustomShapes();
            while ((int)shapes.shapes.size() < shapeCount)
                shapes.shapes.push_back(shapes.shapes.front());
            shapes.shapes.resize((size_t)shapeCount);
            spread(shapes.shapes);
            m->setCustomShapes(shapes);
            module = m;
        } else {
            auto* m = new FilterModule();
            auto shapes = synth::CustomFilterShapes::defaultShapes();
            while ((int)shapes.shapes.size() < shapeCount)
                shapes.shapes.push_back(shapes.shapes.front());
            spread(shapes.shapes);
            m->setCustomShapes(shapes);
            module = m;
        }
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(module));
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(module, lfo ? "shape" : "filterType")) =
            lfo ? LFOModule::kCustomShapeIndex : FilterModule::kCustomTypeIndex;
        *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module, "morph3d")) = true;
        card = std::make_unique<ModuleComponent>(module, node->nodeID, editor, &undo);
    }

    MorphMap& map() {
        return *findChild<MorphMap>(*card, [](MorphMap&) { return true; });
    }
    juce::Button* addButton() {
        return findChild<juce::Button>(*card, [](juce::Button& b) { return b.getButtonText() == "+"; });
    }
    bool on(const juce::String& id) { return findParameterByID(module, id)->getValue() > 0.5f; }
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
    void settle() {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        card->timerCallback();
    }
    void pressAdd() {
        addButton()->triggerClick();
        settle();
    }
    juce::Component* stop(const juce::String& id) {
        for (auto* child : map().getChildren())
            if (child->getComponentID() == id)
                return child;
        return nullptr;
    }
};

} // namespace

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

// Regression test for FRO3204: a column re-rounded by a pixel made every Custom control blink on "+".
TEST_F(ModuleComponentTest, AddingADirectionSwapsOnlyTheControlsThatReallyMove) {
    synth::cardbody_test::setAnimateSwapOffScreen(true);
    DirectionRig rig(5, false);
    const std::vector<juce::String> names{"Shift", "Depth", "Morph X", "Morph Y", "Morph Z"};
    std::vector<juce::Rectangle<int>> before;
    for (const auto& name : names)
        before.push_back(rig.knob(name)->getBounds());

    rig.pressAdd();

    ASSERT_TRUE(synth::cardbody_test::isSwapRunning(*rig.card));
    int moved = 0, stayed = 0;
    for (size_t i = 0; i < names.size(); ++i) {
        const auto after = rig.knob(names[i])->getBounds();
        const auto shift = after.getPosition() - before[i].getPosition();
        const bool really = std::abs(shift.x) > 2 || std::abs(shift.y) > 2;
        std::cout << names[i] << ": " << before[i].toString() << " -> " << after.toString() << std::endl;
        (really ? moved : stayed)++;
        // A control that moved waits hidden while its old picture shrinks; one that did not stays on screen.
        EXPECT_EQ(rig.knobShown(names[i]), !really)
            << names[i] << ": " << before[i].toString() << " -> " << after.toString();
    }
    EXPECT_GT(moved, 0);
    EXPECT_GT(stayed, 0);
    synth::cardbody_test::setAnimateSwapOffScreen(false);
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

TEST_F(ModuleComponentTest, InThreeDTheSelectionHaloSitsOnWhatTheBarsSet) {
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

    // Flat, there are no bars for a place: the dot keeps its halo as it always has.
    *dynamic_cast<juce::AudioParameterBool*>(findParameterByID(rig.module, "morph3d")) = false;
    rig.settle();
    click(map, map.getDotCentre(1));
    const auto flatHalo = haloPixel(map.getDotCentre(1));
    click(map, map.getCursorCentre());
    EXPECT_EQ(haloPixel(map.getDotCentre(1)), flatHalo);
}
