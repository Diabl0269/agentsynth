// StackOrderSurfacesTests.cpp -- the guard of the stack-order-by-index kind: on every surface whose dots can overlap,
// the dot touched last is painted on top and is the one a press on the overlap grabs, whatever its place in the list.
// Real mouse and key events; the painted pixels say which dot is on top. The EQ graph's own cases are in
// UI/ModuleViews/EQCurveStackOrderTests.cpp; its row here keeps the list of surfaces in one place.
#include "../ModuleViews/CurveEditor/CurveEditorTestHelpers.h"
#include "../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/FilterModule.h"
#include "UI/Graph/CardOrder.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <memory>

using namespace synth::ui;
using namespace synth::ui::test;

namespace stack_order_surfaces {

constexpr float kScale = 8.0f; // sample thin rings well clear of anti-aliasing

juce::Image render(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, (int)((float)c.getWidth() * kScale), (int)((float)c.getHeight() * kScale),
                      true, juce::SoftwareImageType());
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(kScale));
    c.paintEntireComponent(g, true);
    return image;
}
juce::Colour pixel(const juce::Image& image, juce::Point<float> at) {
    return image.getPixelAt((int)(at.x * kScale), (int)(at.y * kScale));
}
float distance(juce::Colour a, juce::Colour b) {
    return std::abs(a.getFloatRed() - b.getFloatRed()) + std::abs(a.getFloatGreen() - b.getFloatGreen()) +
           std::abs(a.getFloatBlue() - b.getFloatBlue());
}
// Two same-coloured ringed dots `a` (left) and `b` of ring radius `r`, overlapping: each ring crosses the other dot's
// inside, and the one whose crossing still shows the ring colour is on top.
int topByRing(juce::Component& c, juce::Point<float> a, juce::Point<float> b, float r) {
    const auto image = render(c);
    const auto ring = pixel(image, a.translated(-r, 0.0f));
    return distance(pixel(image, b.translated(-r, 0.0f)), ring) < distance(pixel(image, a.translated(r, 0.0f)), ring)
               ? 1
               : 0;
}

// Item 0 is the earlier one in the surface's list, item 1 the later; they start overlapping.
struct Surface {
    virtual ~Surface() = default;
    virtual void dragAwayAndBack(int item) = 0; // pressed on a part of `item` the other one does not cover
    virtual void deselect() = 0;
    virtual int pressOverlap() = 0; // which item a press where both are drawn takes
    virtual int topPainted() = 0;
    virtual void keySelect(int item) = 0;
};

struct MorphSurface : Surface {
    MorphSurface() {
        map.setSize(252, 150);
        map.setCursor(0.9f, 0.9f);
        const auto a = map.toMap(map.toPixels(0.3f, 0.3f));
        const auto b = map.toMap(map.toPixels(0.3f, 0.3f).translated(6.0f, 0.0f));
        map.setDots({{"first", a.x, a.y, 0xffff0000u}, {"second", b.x, b.y, 0xff0000ffu}});
        map.onDotMoved = [](int, float, float) {};
    }
    juce::Point<float> dot(int i) const { return map.getDotCentre(i); }
    void dragAwayAndBack(int i) override {
        const auto from = dot(i).translated(i == 0 ? -5.0f : 5.0f, 0.0f);
        for (const float dy : {30.0f, -30.0f}) {
            const auto start = dy > 0.0f ? from : from.translated(0.0f, 30.0f);
            map.mouseDown(curveLeftClick(map, start));
            map.mouseDrag(curveLeftDrag(map, start.translated(0.0f, dy), start));
            map.mouseUp(curveLeftDrag(map, start.translated(0.0f, dy), start));
        }
    }
    void deselect() override { map.setSelected(-1); }
    int pressOverlap() override {
        const auto at = (dot(0) + dot(1)) * 0.5f;
        map.mouseDown(curveLeftClick(map, at));
        map.mouseUp(curveLeftClick(map, at));
        return map.getSelected();
    }
    int topPainted() override {
        const int selected = map.getSelected();
        map.setSelected(selected); // a repaint only
        const auto seen = pixel(render(map), (dot(0) + dot(1)) * 0.5f);
        return distance(seen, juce::Colour(0xff0000ffu)) < distance(seen, juce::Colour(0xffff0000u)) ? 1 : 0;
    }
    // Focus needs a window, so the stop is told it has it: the same call the Tab walk ends in.
    void keySelect(int i) override { map.getDotStop(i)->focusGained(juce::Component::focusChangedByTabKey); }

    MorphMap map;
};

struct CurveSurface : Surface {
    CurveSurface() {
        editor.setBounds(0, 0, 400, 160);
        CurveModel model(CurveMode::Free);
        model.setNodes({CurveNode{0.0, 0.5f, false, false}, CurveNode{0.5, 0.5f, true, true},
                        CurveNode{0.5 + 7.0 / 384.0, 0.5f, true, true}, CurveNode{1.0, 0.5f, false, false}});
        editor.setModel(std::move(model));
    }
    juce::Point<float> dot(int i) const {
        return CurveEditorGeometry(editor.getModel(), editor.plotBounds()).nodePosition(i + 1);
    }
    // The dot follows the pointer itself, so the drag back ends on its home, not on the side it was pressed.
    void dragAwayAndBack(int i) override {
        const auto home = dot(i);
        const auto side = juce::Point<float>(i == 0 ? -5.0f : 5.0f, 0.0f);
        const auto drag = [this](juce::Point<float> from, juce::Point<float> to) {
            editor.mouseDown(curveLeftClick(editor, from));
            editor.mouseDrag(curveLeftDragShift(editor, to, from)); // Shift: no snap
            editor.mouseUp(curveLeftDrag(editor, to, from));
        };
        drag(home + side, home.translated(0.0f, -30.0f));
        drag(dot(i) + side, home);
    }
    void click(juce::Point<float> at) {
        editor.mouseDown(curveLeftClick(editor, at));
        editor.mouseUp(curveLeftClick(editor, at));
    }
    void deselect() override { click({40.0f, 8.0f}); } // empty space
    int pressOverlap() override {
        const auto at = (dot(0) + dot(1)) * 0.5f;
        editor.mouseDown(curveLeftClick(editor, at));
        editor.mouseUp(curveLeftClick(editor, at));
        return editor.getSelectedIndex() - 1;
    }
    int topPainted() override { return topByRing(editor, dot(0), dot(1), 5.0f); }
    void keySelect(int i) override {
        const int other = 1 - i; // stand on the other, then arrow across
        click(dot(other).translated(other == 0 ? -5.0f : 5.0f, 0.0f));
        editor.keyPressed(juce::KeyPress(i == 0 ? juce::KeyPress::leftKey : juce::KeyPress::rightKey));
    }

    CurveEditorComponent editor;
};

struct LaneSurface
    : Surface
    , automation_lanes_test::LanesPanel {
    LaneSurface() {
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane = addLane(track, "cutoff");
        panel.setTrackAutomationExpanded(track, true);
        editor = panel.laneEditorForTest(lane);
        editor->setTool(AutomationLaneEditor::Tool::Pointer);
        panel.getViewState().snap = TimelineViewState::Snap::Off;
        doc.addBreakpoint(lane, 2.0, 50.0);
        doc.addBreakpoint(lane, 2.0 + 6.0 / panel.getViewState().pixelsPerBeat, 50.0);
    }
    juce::Point<float> dot(int i) {
        const auto& p = doc.getLane(lane)->points[(size_t)i];
        return {(float)panel.getViewState().beatToX(p.beat), (float)editor->valueToY(p.value)};
    }
    void settle() { editor->mouseExit(makeClickEvent(*editor, {0.0f, 0.0f})); }
    // The point follows the pointer itself, so the drag back ends on its home, not on the side it was pressed.
    void dragAwayAndBack(int i) override {
        const auto home = dot(i);
        const auto side = juce::Point<float>(i == 0 ? -3.0f : 3.0f, 0.0f);
        automation_lanes_test::dragAcross(*editor, home + side, home.translated(0.0f, -8.0f));
        automation_lanes_test::dragAcross(*editor, dot(i) + side, home);
        settle();
    }
    void deselect() override {
        editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        settle();
    }
    int pressOverlap() override {
        const auto at = (dot(0) + dot(1)) * 0.5f;
        editor->mouseDown(makeClickEvent(*editor, at, automation_lanes_test::leftButton()));
        editor->mouseUp(makeClickEvent(*editor, at, automation_lanes_test::leftButton()));
        settle();
        const auto& selected = editor->getPointSelection().getSelected();
        if (selected.size() != 1)
            return -1;
        return selected.front() == doc.getLane(lane)->points[0].beat ? 0 : 1;
    }
    int topPainted() override { return topByRing(*editor, dot(0), dot(1), 5.0f); }
    void keySelect(int i) override {
        const auto& points = doc.getLane(lane)->points;
        editor->getPointSelection().setSelection({points[(size_t)(1 - i)].beat});
        editor->getPointSelection().setCursor(points[(size_t)(1 - i)].beat);
        editor->keyPressed(juce::KeyPress(i == 0 ? juce::KeyPress::leftKey : juce::KeyPress::rightKey));
    }

    synth::LaneId lane;
    AutomationLaneEditor* editor = nullptr;
};

struct EQSurface : Surface {
    EQSurface() {
        for (int b = 0; b < 2; ++b) {
            eq.setBandFreq(b, b == 0 ? 1000.0f : 1060.0f);
            eq.setBandGain(b, 6.0f);
            eq.setBandEnabled(b, true);
        }
        eq.setBandType(1, synth::eq::BandType::Notch); // another ring colour
        curve = std::make_unique<EQCurveComponent>(eq);
        curve->setBounds(0, 0, 400, 200);
    }
    juce::Point<float> dot(int b) { return curve->bandPosition(eq.getBandSnapshots()[(size_t)b]); }
    void dragAwayAndBack(int b) override {
        const auto home = dot(b);
        const auto side = juce::Point<float>(b == 0 ? -9.0f : 9.0f, 0.0f);
        const auto drag = [this](juce::Point<float> from, juce::Point<float> to) {
            curve->mouseDown(curveLeftClick(*curve, from));
            curve->mouseDrag(curveLeftDrag(*curve, to, from));
            curve->mouseUp(curveLeftDrag(*curve, to, from));
        };
        drag(home + side, home.translated(0.0f, -30.0f));
        drag(dot(b) + side, home);
    }
    void deselect() override { curve->setSelectedBand(-1); }
    int pressOverlap() override {
        const auto at = (dot(0) + dot(1)) * 0.5f;
        curve->mouseDown(curveLeftClick(*curve, at));
        curve->mouseUp(curveLeftClick(*curve, at));
        return curve->getSelectedBand();
    }
    // Each ring is sampled where it crosses the other dot: the one still in its own colour is on top.
    int topPainted() override {
        const auto image = render(*curve);
        const float r = EQCurveComponent::kHandleRadius;
        const auto first = pixel(image, dot(0).translated(r, 0.0f));
        const auto second = pixel(image, dot(1).translated(-r, 0.0f));
        return distance(first, curve->getDotRingColourForTest(0)) < distance(second, curve->getDotRingColourForTest(1))
                   ? 0
                   : 1;
    }
    void keySelect(int b) override {
        curve->setSelectedBand(1 - b);
        curve->keyPressed(juce::KeyPress(b == 0 ? juce::KeyPress::leftKey : juce::KeyPress::rightKey));
    }

    ParametricEQModule eq;
    std::unique_ptr<EQCurveComponent> curve;
};

struct Row {
    const char* name;
    std::function<std::unique_ptr<Surface>()> make;
};
const Row kSurfaces[] = {{"morph map", [] { return std::make_unique<MorphSurface>(); }},
                         {"curve editor", [] { return std::make_unique<CurveSurface>(); }},
                         {"automation lane", [] { return std::make_unique<LaneSurface>(); }},
                         {"EQ graph", [] { return std::make_unique<EQSurface>(); }}};

} // namespace stack_order_surfaces

using namespace stack_order_surfaces;

TEST(StackOrderSurfaces, UntouchedDotsGrabTheOnePaintedOnTop) {
    for (const auto& row : kSurfaces) {
        SCOPED_TRACE(row.name);
        auto surface = row.make();
        const int top = surface->topPainted();
        EXPECT_EQ(surface->pressOverlap(), top);
    }
}

TEST(StackOrderSurfaces, TheDraggedDotIsPaintedOnTopAndGrabsTheOverlap) {
    for (const auto& row : kSurfaces) {
        SCOPED_TRACE(row.name);
        auto surface = row.make();
        for (const int item : {0, 1, 0}) {
            SCOPED_TRACE("dragged item " + std::to_string(item));
            surface->dragAwayAndBack(item);
            surface->deselect(); // staying on top does not depend on being selected
            EXPECT_EQ(surface->topPainted(), item);
            EXPECT_EQ(surface->pressOverlap(), item);
        }
    }
}

TEST(StackOrderSurfaces, AKeyboardSelectionPutsTheDotOnTop) {
    for (const auto& row : kSurfaces) {
        SCOPED_TRACE(row.name);
        auto surface = row.make();
        for (const int item : {0, 1, 0}) {
            SCOPED_TRACE("picked item " + std::to_string(item));
            surface->keySelect(item);
            surface->deselect();
            EXPECT_EQ(surface->topPainted(), item);
            EXPECT_EQ(surface->pressOverlap(), item);
        }
    }
}

TEST(StackOrderSurfaces, DeletingAnEarlierCurvePointKeepsTheSamePointOnTop) {
    CurveEditorComponent editor;
    editor.setBounds(0, 0, 400, 160);
    CurveModel model(CurveMode::Free);
    model.setNodes({CurveNode{0.0, 0.5f, false, false}, CurveNode{0.25, 0.5f, true, true},
                    CurveNode{0.5, 0.5f, true, true}, CurveNode{0.75, 0.5f, true, true},
                    CurveNode{1.0, 0.5f, false, false}});
    editor.setModel(std::move(model));
    for (int step = 0; step < 5 && editor.getSelectedIndex() != 3; ++step)
        editor.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    editor.mouseDown(curveLeftClick(editor, {40.0f, 8.0f})); // empty space deselects
    editor.mouseUp(curveLeftClick(editor, {40.0f, 8.0f}));
    ASSERT_EQ(editor.getSelectedIndex(), -1);
    ASSERT_EQ(editor.stackOrder().back(), 3);
    ASSERT_TRUE(editor.removeNode(1));
    EXPECT_EQ(editor.stackOrder().back(), 2);
}

TEST(StackOrderSurfaces, TheCanvasCardTouchedLastIsOnTop) {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    undo.setGraphEditor(&editor);
    editor.setSize(1600, 1200);
    for (const int x : {100, 140}) {
        auto node = engine.getGraph().addNode(std::make_unique<FilterModule>());
        node->properties.set("x", x);
        node->properties.set("y", 100);
        editor.updateComponents();
    }
    auto* first = editor.getModuleComponents()[0];
    auto* second = editor.getModuleComponents()[1];
    auto* canvas = first->getParentComponent();
    const auto onTop = [canvas](juce::Component* a, juce::Component* b) {
        return canvas->getIndexOfChildComponent(a) > canvas->getIndexOfChildComponent(b);
    };
    ASSERT_TRUE(onTop(second, first));
    editor.selectModule(first->getNodeId(), false); // keyboard card navigation lands here too
    EXPECT_TRUE(onTop(first, second));
    editor.selectModule(second->getNodeId(), true);
    EXPECT_TRUE(onTop(second, first));
    // Walks that ask which card is under the pointer see the drawn order, not the order the cards were made in.
    EXPECT_EQ(cardsTopDown(editor.getModuleComponents()).front(), second);
    first->mouseDown(curveLeftClick(*first, {40.0f, 8.0f}));
    first->mouseUp(curveLeftClick(*first, {40.0f, 8.0f}));
    EXPECT_FALSE(undo.canUndo()); // which card is on top is view state
}
