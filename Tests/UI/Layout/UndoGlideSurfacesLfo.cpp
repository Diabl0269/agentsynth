// UndoGlideSurfacesLfo.cpp -- the registry fixtures for the LFO card's Custom-wave curve editor and the mod curve box's
// added dot and presets (docs/layout/undo-glide.md).
#include "../ModuleViews/ModCurve/ModCurveTestRig.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/LFOModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/ModCurve/ModCurvePresetStore.h"
#include "UndoGlideSurfaces.h"
#include <algorithm>
#include <juce_audio_processors/juce_audio_processors.h>

namespace undo_glide_test {

namespace {

using synth::ui::CurveEditorComponent;

constexpr int kNode = 1; // the Triangle default's peak

CurveEditorComponent* findCurveEditor(ModuleComponent& card) {
    for (auto* child : card.getChildren())
        if (auto* curve = dynamic_cast<CurveEditorComponent*>(child))
            return curve;
    return nullptr;
}

juce::MouseEvent mouseEvent(juce::Component& comp, juce::Point<float> pos, bool dragged, juce::Point<float> downPos) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &comp, &comp, juce::Time::getCurrentTime(), downPos, juce::Time::getCurrentTime(), 1,
                            dragged);
}

/** A point of the card's Custom wave, dragged with the mouse; the card picks the undo up on its next poll. With
 *  `several`, the wave is that of the second of two shapes, chosen on the map while the ring stands between them. */
class LfoCardSurface : public Surface {
public:
    explicit LfoCardSurface(bool several = false) {
        auto* lfo = new LFOModule();
        if (several) {
            synth::LfoCustomShapes list;
            const auto triangle = synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle);
            list.shapes.push_back({"one", triangle, {0.1f, 0.1f}});
            list.shapes.push_back({"two", triangle, {0.9f, 0.9f}});
            lfo->setCustomShapes(list);
        }
        node_ = engine_.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
        editor_ = std::make_unique<GraphEditor>(engine_);
        card_ = std::make_unique<ModuleComponent>(lfo, node_->nodeID, *editor_, &undo_);
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(lfo, "shape")) = LFOModule::kCustomShapeIndex;
        curve_ = findCurveEditor(*card_);
        if (several)
            card_->getMorphCard()->getMap().select(1);
        forceCurveGlides(*curve_);
    }

    void move() override {
        const auto from = geometry().nodePosition(kNode);
        const auto to = from + juce::Point<float>(0.0f, 20.0f);
        curve_->mouseDown(mouseEvent(*curve_, from, false, from));
        curve_->mouseDrag(mouseEvent(*curve_, to, true, from));
        curve_->mouseUp(mouseEvent(*curve_, to, true, from));
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override {
        return geometry().nodePosition(kNode).y + curve_->getPointTweenForTest().offsetFor(kNode).y;
    }
    bool gliding() const override { return curve_->getPointTweenForTest().isAnimating(); }
    void stepTo(double elapsedMs) override { stepCurveGlides(*curve_, elapsedMs); }
    float alpha() const override { return curve_->getPointTweenForTest().alphaFor(kNode); }
    std::vector<DrawnDot> dots() const override { return curveEditorDots(*curve_); }
    std::vector<DrawnDot> handles() const override { return curveEditorHandles(*curve_); }
    juce::Component* paintedComponent() override { return curve_; }

private:
    synth::ui::CurveEditorGeometry geometry() const {
        synth::ui::CurveGeometryConfig config;
        config.explicitVisibleRange = 1.0;
        config.zeroSegmentPx = 0.0f;
        return synth::ui::CurveEditorGeometry(curve_->getModel(), curve_->plotBounds(), config);
    }
    bool restore(bool forward) {
        const bool did = forward ? undo_.redo() : undo_.undo();
        card_->timerCallback(); // the card's generation poll re-syncs the curve
        return did;
    }

    AudioEngine engine_;
    AppUndoManager undo_;
    juce::AudioProcessorGraph::Node::Ptr node_;
    std::unique_ptr<GraphEditor> editor_;
    std::unique_ptr<ModuleComponent> card_;
    CurveEditorComponent* curve_ = nullptr;
};

/** A dot added to the curve box's line through the editor's real double-click; drawn() is the line's height at the
 *  x of the new dot, where the added dot lifts the line well above the straight one it replaced. */
class ModCurveAddedDotSurface : public Surface {
public:
    /** `deleting`: the dot is added first (settled), and the move is the double-click that deletes it again, so the
     *  undo adds a dot back and the redo deletes it. */
    explicit ModCurveAddedDotSurface(bool deleting = false)
        : deleting_(deleting) {
        rig_.box->setSize(320, 260);
        auto& ed = rig_.editor();
        forceCurveGlides(ed);
        const auto onLine = rig_.onLine(0.5);
        at_ = {onLine.x, onLine.y - 60.0f};
        if (deleting_) {
            rig_.doubleClick(at_); // the dot the move deletes
            stepTo(1000.0);
            dotAt_ = ed.getGeometryForTest().nodePosition(1);
        }
    }

    void move() override { rig_.doubleClick(deleting_ ? dotAt_ : at_); }
    bool undo() override { return rig_.f.undo.undo(); }
    bool redo() override { return rig_.f.undo.redo(); }
    double drawn() const override {
        const auto points = const_cast<ModCurveAddedDotSurface*>(this)->rig_.editor().getDrawnCurvePointsForTest();
        for (size_t i = 1; i < points.size(); ++i)
            if (points[i].x >= at_.x && points[i].x > points[i - 1].x)
                return points[i - 1].y +
                       (points[i].y - points[i - 1].y) * (at_.x - points[i - 1].x) / (points[i].x - points[i - 1].x);
        return points.empty() ? 0.0 : points.back().y;
    }
    bool gliding() const override {
        return const_cast<ModCurveAddedDotSurface*>(this)->rig_.editor().getMorphTweenForTest().isAnimating();
    }
    void stepTo(double elapsedMs) override { stepCurveGlides(rig_.editor(), elapsedMs); }
    float alpha() const override {
        return const_cast<ModCurveAddedDotSurface*>(this)->rig_.editor().getMorphTweenForTest().alphaFor(0);
    }
    juce::Component* paintedComponent() override { return &rig_.editor(); }
    std::vector<DrawnDot> dots() const override { return curveEditorDots(const_cast<BoxRig&>(rig_).editor()); }
    std::vector<DrawnDot> handles() const override { return curveEditorHandles(const_cast<BoxRig&>(rig_).editor()); }

private:
    BoxRig rig_;
    juce::Point<float> at_, dotAt_;
    bool deleting_;
};

/** A built-in preset applied over another through the target's one-step write (what the box's preset chip does); the
 *  view eases into it. drawn() is the line's height at a probe x where the two presets differ. */
class ModCurvePresetSurface : public Surface {
public:
    ModCurvePresetSurface(const char* from, const char* to, double probeX)
        : to_(preset(to))
        , probeX_(probeX) {
        rig_.box->setSize(320, 260);
        forceCurveGlides(rig_.editor());
        rig_.target->setOnce(preset(from));
        stepTo(1000.0);
    }

    void move() override { rig_.target->setOnce(to_); }
    bool undo() override { return rig_.f.undo.undo(); }
    bool redo() override { return rig_.f.undo.redo(); }
    double drawn() const override {
        auto& ed = const_cast<BoxRig&>(rig_).editor();
        const auto points = ed.getDrawnCurvePointsForTest();
        const float x = ed.getGeometryForTest().xForTime(probeX_);
        for (size_t i = 1; i < points.size(); ++i)
            if (points[i].x >= x && points[i].x > points[i - 1].x)
                return points[i - 1].y +
                       (points[i].y - points[i - 1].y) * (x - points[i - 1].x) / (points[i].x - points[i - 1].x);
        return points.empty() ? 0.0 : points.back().y;
    }
    bool gliding() const override {
        auto& ed = const_cast<BoxRig&>(rig_).editor();
        return ed.getMorphTweenForTest().isAnimating() || ed.getPointTweenForTest().isAnimating() ||
               ed.getBendTweenForTest().isAnimating();
    }
    void stepTo(double elapsedMs) override { stepCurveGlides(rig_.editor(), elapsedMs); }
    float alpha() const override {
        auto& ed = const_cast<BoxRig&>(rig_).editor();
        return std::min(ed.getMorphTweenForTest().alphaFor(0), ed.getPointTweenForTest().alphaFor(1));
    }
    juce::Component* paintedComponent() override { return &rig_.editor(); }
    std::vector<DrawnDot> handles() const override { return curveEditorHandles(const_cast<BoxRig&>(rig_).editor()); }

private:
    static synth::ModCurve preset(const char* name) {
        for (const auto& entry : synth::ui::ModCurvePresetStore::builtIns())
            if (entry.name == name)
                return entry.curve;
        return synth::ModCurve::linear();
    }

    BoxRig rig_;
    synth::ModCurve to_;
    double probeX_;
};

} // namespace

std::unique_ptr<Surface> makeLfoCardPoint() { return std::make_unique<LfoCardSurface>(); }

std::unique_ptr<Surface> makeLfoCardChosenShapePoint() { return std::make_unique<LfoCardSurface>(true); }

std::unique_ptr<Surface> makeModCurveAddedDot() { return std::make_unique<ModCurveAddedDotSurface>(); }

std::unique_ptr<Surface> makeModCurveDeletedDot() { return std::make_unique<ModCurveAddedDotSurface>(true); }

std::unique_ptr<Surface> makeModCurvePresetExpToS() {
    return std::make_unique<ModCurvePresetSurface>("Exp", "S-curve", 0.3);
}

std::unique_ptr<Surface> makeModCurvePresetSToLinear() {
    return std::make_unique<ModCurvePresetSurface>("S-curve", "Linear", 0.25);
}

std::vector<DrawnDot> curveEditorHandles(const CurveEditorComponent& curve) {
    std::vector<DrawnDot> handles;
    for (const auto& handle : curve.getDrawnBendHandlesForTest())
        handles.push_back({handle.at.x, handle.at.y, handle.alpha});
    return handles;
}

void forceCurveGlides(CurveEditorComponent& curve) {
    curve.getPointTweenForTest().forceAnimateForTest(true);
    curve.getBendTweenForTest().forceAnimateForTest(true);
    curve.getMorphTweenForTest().forceAnimateForTest(true);
    curve.getHandleTweenForTest().forceAnimateForTest(true);
}

void stepCurveGlides(CurveEditorComponent& curve, double elapsedMs) {
    curve.getMorphTweenForTest().stepForTest(elapsedMs);
    curve.getPointTweenForTest().stepForTest(elapsedMs);
    curve.getBendTweenForTest().stepForTest(elapsedMs);
    curve.getHandleTweenForTest().stepForTest(elapsedMs);
}

// Three free points at levels 0, 0.25 and 0.5 (exact in float): a nudge of 0.25 levels the middle one with an end,
// which flattens one segment, and the nudge back slopes it again. Snap is bypassed so the step is exact.
KeyNudgeFilm filmCurveKeyNudges(double frameMs) {
    CurveEditorComponent curve;
    curve.setSize(300, 200);
    curve.setVisibleRangeOverride(1.0);
    forceCurveGlides(curve);
    using synth::ui::CurveNode;
    synth::ui::CurveModel model(synth::ui::CurveMode::Free);
    model.setNodes(
        {CurveNode{0.0, 0.0f, false, true}, CurveNode{0.5, 0.25f, true, true}, CurveNode{1.0, 0.5f, false, true}});
    curve.setModel(std::move(model));
    curve.selectNodeRelative(1); // the middle point, the only movable one
    const auto film = [&](float dy) {
        std::vector<std::vector<DrawnDot>> frames{curveEditorHandles(curve)};
        if (!curve.nudgeSelectedNode(0.0, dy, true))
            return frames;
        for (double ms = 0.0; ms <= 1000.0; ms += frameMs) {
            stepCurveGlides(curve, ms);
            frames.push_back(curveEditorHandles(curve));
        }
        return frames;
    };
    KeyNudgeFilm result;
    result.flatten = film(0.25f);
    result.slope = film(-0.25f);
    return result;
}

std::vector<DrawnDot> curveEditorDots(const CurveEditorComponent& curve) {
    std::vector<DrawnDot> dots;
    for (const auto& dot : curve.getDrawnDotsForTest())
        dots.push_back({dot.pos.x, dot.pos.y, dot.alpha});
    return dots;
}

} // namespace undo_glide_test
