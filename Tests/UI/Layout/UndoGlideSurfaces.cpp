// UndoGlideSurfaces.cpp -- the registry of undoable move surfaces and the fixtures of the ones that need little setup.
#include "UndoGlideSurfaces.h"
#include "../ModuleViews/CurveEditor/CurveEditorTestHelpers.h"
#include "../ModuleViews/ShapeEditor/ShapeEditorTestHelpers.h"
#include "../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "../Timeline/TimelineClipLane/TimelineClipLaneTestFixture.h"
#include "DrawCountGlideSurfaces.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"
#include "UI/Timeline/AutomationLanes/PointSelection/LaneKeyStep.h"
#include "UndoGlideSliderSurface.h"

namespace undo_glide_test {

namespace {

using synth::ui::MorphMap;
using synth::ui::ShapeListEditor;
using synth::ui::ShapeMapController;

constexpr double kForever = 1000.0;

/** The morph map's dot or cursor, dragged with the mouse and restored by the card's refresh after the undo. */
class MorphMapSurface : public Surface {
public:
    explicit MorphMapSurface(bool cursor)
        : cursor_(cursor) {
        MorphMap::setAnimateOffScreenForTest(true);
        map_.setSize(252, 150);
        controller_.refresh();
    }
    ~MorphMapSurface() override { MorphMap::setAnimateOffScreenForTest(false); }

    void move() override {
        const auto from = cursor_ ? map_.getCursorCentre() : map_.getDotCentre(0);
        const auto to = map_.toPixels(0.4f, 0.55f);
        map_.mouseDown(synth::ui::test::curveLeftClick(map_, from));
        map_.mouseDrag(synth::ui::test::curveLeftDrag(map_, to, from));
        map_.mouseUp(synth::ui::test::curveLeftDrag(map_, to, from));
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override {
        const auto at = cursor_ ? map_.getDrawnCursor() : map_.getDrawnDot(0);
        return map_.toPixels(at.x, at.y).x;
    }
    bool gliding() const override { return map_.isMoveGliding(); }
    void stepTo(double elapsedMs) override { map_.stepMoveGlideForTest(elapsedMs); }
    float alpha() const override { return map_.getMoveAlphaForTest(cursor_, 0); }
    juce::Component* paintedComponent() override { return &map_; }

private:
    bool restore(bool forward) {
        const bool did = forward ? rig_.undo.redo() : rig_.undo.undo();
        controller_.refresh(); // what the card's poll runs when the shape list or the morph cursor changed
        return did;
    }

    synth::ui::test::ShapeRig rig_;
    MorphMap map_;
    ShapeMapController controller_{map_, *rig_.adapter};
    bool cursor_;
};

/** The curve editor's geometry as the shape window configures it. */
synth::ui::CurveEditorGeometry shapeWindowGeometry(const synth::ui::CurveEditorComponent& curve) {
    synth::ui::CurveGeometryConfig config;
    config.explicitVisibleRange = 1.0;
    config.zeroSegmentPx = 0.0f;
    return synth::ui::CurveEditorGeometry(curve.getModel(), curve.plotBounds(), config);
}

/** A curve point of the shape window, dragged with the mouse; the window picks the restore up when it refreshes. */
class CurveSurface : public Surface {
public:
    CurveSurface()
        : editor_(rig_.adapter, 0) {
        editor_.getCurveEditor().getPointTweenForTest().forceAnimateForTest(true);
        editor_.getCurveEditor().getHandleTweenForTest().forceAnimateForTest(true);
    }

    void move() override {
        auto& curve = editor_.getCurveEditor();
        const auto from = shapeWindowGeometry(curve).nodePosition(kNode);
        const auto to = from + juce::Point<float>(0.0f, -30.0f);
        curve.mouseDown(synth::ui::test::curveLeftClick(curve, from));
        curve.mouseDrag(synth::ui::test::curveLeftDrag(curve, to, from));
        curve.mouseUp(synth::ui::test::curveLeftDrag(curve, to, from));
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override {
        auto& curve = const_cast<ShapeListEditor&>(editor_).getCurveEditor();
        return shapeWindowGeometry(curve).nodePosition(kNode).y + curve.getPointTweenForTest().offsetFor(kNode).y;
    }
    bool gliding() const override {
        return const_cast<ShapeListEditor&>(editor_).getCurveEditor().getPointTweenForTest().isAnimating();
    }
    void stepTo(double elapsedMs) override {
        editor_.getCurveEditor().getPointTweenForTest().stepForTest(elapsedMs);
        editor_.getCurveEditor().getHandleTweenForTest().stepForTest(elapsedMs);
    }
    float alpha() const override {
        return const_cast<ShapeListEditor&>(editor_).getCurveEditor().getPointTweenForTest().alphaFor(kNode);
    }
    juce::Component* paintedComponent() override { return &editor_.getCurveEditor(); }
    std::vector<DrawnDot> dots() const override {
        return curveEditorDots(const_cast<ShapeListEditor&>(editor_).getCurveEditor());
    }
    std::vector<DrawnDot> handles() const override {
        return curveEditorHandles(const_cast<ShapeListEditor&>(editor_).getCurveEditor());
    }

private:
    static constexpr int kNode = 3;
    bool restore(bool forward) {
        const bool did = forward ? rig_.undo.redo() : rig_.undo.undo();
        editor_.refresh();
        return did;
    }

    synth::ui::test::ShapeRig rig_;
    ShapeListEditor editor_;
};

/** A stretch of the shape window's curve drawn with the Square pen: the undo and redo change the number of points, so
 *  the line morphs (the morph tween) instead of its nodes gliding. drawn() is the line's height at a probe x inside the
 *  stretch, where the square's top stands well above the curve it replaced. */
class CurveDrawnStretchSurface : public Surface {
public:
    CurveDrawnStretchSurface()
        : editor_(rig_.adapter, 0) {
        auto& curve = editor_.getCurveEditor();
        curve.getMorphTweenForTest().forceAnimateForTest(true);
        curve.getHandleTweenForTest().forceAnimateForTest(true);
        const double cell = curve.drawCellWidth() > 0.0 ? curve.drawCellWidth() : 1.0 / 3.0;
        probeX_ = curve.pixelForDrawPoint({kStart + cell * 0.25, 0.0}).x;
    }

    void move() override {
        auto& curve = editor_.getCurveEditor();
        editor_.setPen(synth::ui::DrawShape::Square);
        const auto from = curve.pixelForDrawPoint({kStart, 0.5});
        const auto to = curve.pixelForDrawPoint({kEnd, 0.95});
        curve.mouseDown(synth::ui::test::curveLeftClick(curve, from));
        curve.mouseDrag(synth::ui::test::curveLeftDrag(curve, (from + to) * 0.5f, from));
        curve.mouseDrag(synth::ui::test::curveLeftDrag(curve, to, from));
        curve.mouseUp(synth::ui::test::curveLeftDrag(curve, to, from));
        editor_.setPen(std::nullopt);
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override {
        const auto points = const_cast<ShapeListEditor&>(editor_).getCurveEditor().getDrawnCurvePointsForTest();
        for (size_t i = 1; i < points.size(); ++i)
            if (points[i].x >= probeX_ && points[i].x > points[i - 1].x)
                return points[i - 1].y +
                       (points[i].y - points[i - 1].y) * (probeX_ - points[i - 1].x) / (points[i].x - points[i - 1].x);
        return points.empty() ? 0.0 : points.back().y;
    }
    bool gliding() const override {
        return const_cast<ShapeListEditor&>(editor_).getCurveEditor().getMorphTweenForTest().isAnimating();
    }
    void stepTo(double elapsedMs) override {
        editor_.getCurveEditor().getMorphTweenForTest().stepForTest(elapsedMs);
        editor_.getCurveEditor().getHandleTweenForTest().stepForTest(elapsedMs);
    }
    float alpha() const override {
        return const_cast<ShapeListEditor&>(editor_).getCurveEditor().getMorphTweenForTest().alphaFor(0);
    }
    juce::Component* paintedComponent() override { return &editor_.getCurveEditor(); }
    std::vector<DrawnDot> handles() const override {
        return curveEditorHandles(const_cast<ShapeListEditor&>(editor_).getCurveEditor());
    }

private:
    static constexpr double kStart = 0.25;
    static constexpr double kEnd = 0.75;
    bool restore(bool forward) {
        const bool did = forward ? rig_.undo.redo() : rig_.undo.undo();
        editor_.refresh();
        return did;
    }

    synth::ui::test::ShapeRig rig_;
    ShapeListEditor editor_;
    float probeX_ = 0.0f;
};

/** An automation point dragged to a new value; the lane editor follows the doc notification the undo sends. */
class LanePointSurface : public Surface {
public:
    LanePointSurface() {
        bass_ = panel_.doc.addTrack(synth::TrackKind::Midi, "Bass");
        lane_ = panel_.addLane(bass_, "cutoff");
        panel_.panel.setTrackAutomationExpanded(bass_, true);
        editor_ = panel_.panel.laneEditorForTest(lane_);
        editor_->setTool(synth::ui::AutomationLaneEditor::Tool::Pointer);
        for (const auto& [beat, value] : {std::pair{1.0, 20.0}, {2.0, 60.0}, {3.0, 40.0}})
            panel_.doc.addBreakpoint(lane_, beat, value);
        editor_->getPointTweenForTest().forceAnimateForTest(true);
    }

    void move() override {
        const auto& view = panel_.panel.getViewState();
        const juce::Point<float> from{(float)view.beatToX(2.0), (float)editor_->valueToY(60.0)};
        const juce::Point<float> to{from.x, (float)editor_->valueToY(15.0)};
        automation_lanes_test::dragAcross(*editor_, from, to, 6);
    }
    bool undo() override { return panel_.undo.undo(); }
    bool redo() override { return panel_.undo.redo(); }
    double drawn() const override {
        const auto* lane = panel_.doc.getLane(lane_);
        if (lane == nullptr || lane->points.size() < 2)
            return 0.0;
        const auto& point = lane->points[1];
        return editor_->valueToY(point.value) +
               editor_->getPointTweenForTest().offsetFor(synth::ui::lane_key::tweenKey(point.beat)).y;
    }
    bool gliding() const override { return editor_->getPointTweenForTest().isAnimating(); }
    void stepTo(double elapsedMs) override { editor_->getPointTweenForTest().stepForTest(elapsedMs); }
    float alpha() const override {
        const auto* lane = panel_.doc.getLane(lane_);
        if (lane == nullptr || lane->points.size() < 2)
            return 1.0f;
        return editor_->getPointTweenForTest().alphaFor(synth::ui::lane_key::tweenKey(lane->points[1].beat));
    }
    juce::Component* paintedComponent() override { return editor_; }

private:
    automation_lanes_test::LanesPanel panel_;
    synth::TrackId bass_;
    synth::LaneId lane_;
    synth::ui::AutomationLaneEditor* editor_ = nullptr;
};

/** The left edge of a clip with notes, dragged with the mouse; the lane refreshes from the doc after the undo. */
class ClipTrimSurface : public Surface {
public:
    ClipTrimSurface() {
        const auto track = f_.doc.addTrack(synth::TrackKind::Midi, "Track 1");
        clip_ = f_.doc.addClip(track, 2.0, 4.0, "Clip");
        f_.doc.addNote(clip_, makeNote(0.0, 60, 1.0));
        f_.doc.addNote(clip_, makeNote(3.0, 64, 1.0));
        f_.lane.refreshFromDoc();
        f_.lane.getClipGlideForTest().forceAnimateForTest(true);
    }

    void move() override {
        const auto rect = f_.lane.getClipRect(clip_);
        const juce::Point<float> edge((float)rect.getX() + 3.0f, (float)rect.getCentreY());
        const juce::Point<float> dragged(edge.x + 52.0f, edge.y);
        f_.lane.mouseDown(leftClick(f_.lane, edge));
        f_.lane.mouseDrag(leftDrag(f_.lane, dragged, edge));
        f_.lane.mouseUp(leftDrag(f_.lane, dragged, edge));
        f_.lane.refreshFromDoc();
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    double drawn() const override { return f_.lane.getDrawnClipRectForTest(clip_).getX(); }
    bool gliding() const override { return f_.lane.getClipGlideForTest().isAnimating(); }
    void stepTo(double elapsedMs) override { f_.lane.getClipGlideForTest().stepForTest(elapsedMs); }
    float alpha() const override { return f_.lane.getClipGlideForTest().alphaFor(clip_.value); }
    juce::Component* paintedComponent() override { return &f_.lane; }

private:
    bool restore(bool forward) {
        const bool did = forward ? f_.undo.redo() : f_.undo.undo();
        f_.lane.refreshFromDoc(); // the panel's doc listener
        return did;
    }

    mutable ClipLaneFixture f_;
    synth::ClipId clip_;
};

} // namespace

namespace {

/** The shape editor's Smoothness bar, which otherwise follows an undo on the editor's next tick. */
class PerNoteSurface : public SliderSurface {
public:
    PerNoteSurface() {
        bar_.setSize(600, synth::ui::PerNoteBar::kHeight);
        bar_.refresh({}); // as the window does when it opens
        start_ = bar_.getSmoothness().getValue();
    }
    bool undo() override { return rig_.undo.undo(); }
    bool redo() override { return rig_.undo.redo(); }
    void move() override { bar_.getSmoothness().setValue(start_ < 0.5 ? 0.9 : 0.1, juce::sendNotificationSync); }

private:
    juce::Slider& slider() const override { return const_cast<synth::ui::PerNoteBar&>(bar_).getSmoothness(); }

    ForceSliderGlides forced_;
    synth::ui::test::ShapeRig rig_;
    synth::ui::PerNoteBar bar_{*rig_.adapter};
    double start_ = 0.0;
};

} // namespace

std::unique_ptr<SliderSurface> makePerNoteSmoothness() { return std::make_unique<PerNoteSurface>(); }

const std::vector<Entry>& surfaces() {
    static const std::vector<Entry> list{
        {"Morph map dot", true, [] { return std::make_unique<MorphMapSurface>(false); }},
        {"Morph map cursor", true, [] { return std::make_unique<MorphMapSurface>(true); }},
        {"Curve editor point", true, [] { return std::make_unique<CurveSurface>(); }},
        {"Curve editor drawn stretch", true, [] { return std::make_unique<CurveDrawnStretchSurface>(); }},
        {"Mod curve box added dot", true, [] { return makeModCurveAddedDot(); }},
        {"Mod curve box deleted dot", true, [] { return makeModCurveDeletedDot(); }},
        {"Mod curve box preset Exp to S-curve", true, [] { return makeModCurvePresetExpToS(); }},
        {"Mod curve box preset S-curve to Linear", true, [] { return makeModCurvePresetSToLinear(); }},
        {"Automation lane point", true, [] { return std::make_unique<LanePointSurface>(); }},
        {"Automation lane add", true, [] { return makeLaneLineAdd(); }},
        {"Automation lane delete", true, [] { return makeLaneLineDelete(); }},
        // Regression test for FRO2411: a restored bend or Hold cross-faded and a restored move-and-bend landed its new
        // tension at once; the line now travels to the restored shape on the dots' clock.
        {"Automation lane bend", true, [] { return makeLaneBend(); }},
        {"Automation lane Hold", true, [] { return makeLaneHold(); }},
        {"Automation lane move and bend", true, [] { return makeLaneMoveAndBend(); }},
        {"Automation lane drag release", true, [] { return makeLaneDragRelease(); }},
        {"Tempo lane jump to ramp", true, [] { return makeTempoLaneRamp(); }},
        {"Tempo lane ramp added", true, [] { return makeTempoLaneRampAdded(); }},
        {"Tempo lane point moved off the grid", true, [] { return makeTempoLanePointMoved(); }},
        {"Timeline clip edge", true, [] { return std::make_unique<ClipTrimSurface>(); }},
        {"Section move: clips", true, [] { return makeSectionMoveClips(); }},
        {"Section strip block", false, [] { return makeSectionStripBlock(); }},
        {"LFO card curve point", true, [] { return makeLfoCardPoint(); }},
        {"LFO card curve point of a chosen shape", true, [] { return makeLfoCardChosenShapePoint(); }},
        {"EQ card curve band", true, [] { return makeEqCardCurve(); }},
        {"EQ window curve band", true, [] { return makeEqWindowCurve(); }},
        {"EQ mixer thumbnail curve", true, [] { return makeEqMixerThumbnail(); }},
        {"Drum Kit pad knob", true, [] { return makeDrumPadKnob(); }},
        {"Card knob", true, [] { return makeCardKnob(); }},
        {"Card fader", true, [] { return makeCardFader(); }},
        {"Mixer fader", true, [] { return makeMixerFader(); }},
        {"Mixer pan", true, [] { return makeMixerPan(); }},
        {"Mixer send level", true, [] { return makeMixerSendLevel(); }},
        {"Mod matrix amount", true, [] { return makeModMatrixAmount(); }},
        {"Mod dot amount bar", true, [] { return makeModDotAmountBar(); }},
        {"Threshold slider", true, [] { return makeThresholdSlider(); }},
        {"Hosted plugin knob", true, [] { return makeHostedPluginKnob(); }},
        {"Per-note smoothness", true, [] { return makePerNoteSmoothness(); }},
        {"Sample map field", true, [] { return makeSamplerMapField(); }},
        {"Modulator rate", true, [] { return makeModulatorRate(); }},
        {"Drum grid hit accent", true, [] { return makeDrumGridAccent(); }},
        {"Drum grid hit loudness", true, [] { return makeDrumGridLoudness(); }},
        {"Drum lane bar", true, [] { return makeDrumLaneBar(); }},
        {"Piano roll velocity stick", true, [] { return makePianoRollStick(); }},
        {"Piano roll note length", false, [] { return makePianoRollNote(); }},
        {"Sequencer key bars", false, [] { return makeSequencerKey(); }, true},
        {"Sequencer step bars", false, [] { return makeStepGridBars(); }, true},
        {"Dual I/O jack split", false, [] { return makeDualIOSplit(); }},
        {"Macro port stereo split", true, [] { return makeMacroPortSplit(); }},
        {"Timeline track row", false, [] { return makeTimelineTrackRows(); }},
        {"Automation lane row", false, [] { return makeAutomationLaneReorder(); }},
        {"Mixer insert row by key", true, [] { return makeMixerInsertRowKeyMove(); }},
        {"Mixer insert row", true, [] { return makeMixerInsertRowMove(); }},
        {"Mixer send row", true, [] { return makeMixerSendRowMove(); }},
        {"Mixer insert bypass dim", true, [] { return makeMixerInsertBypassDim(); }},
        {"Controller surface cell move", true, [] { return makeControllerSurfaceCellMove(); }},
    };
    static const std::vector<Entry> all = [] {
        auto withContents = list;
        appendClipContentsEntries(withContents);
        appendClipDragEntries(withContents);
        appendColourEntries(withContents);
        return withContents;
    }();
    return all;
}

} // namespace undo_glide_test

namespace draw_count_glide_test {

namespace {

class ShapeWindowPen : public draw_count_glide_test::DrawSurface {
public:
    ShapeWindowPen()
        : editor_(rig_.adapter, 0) {}
    void begin(synth::ui::DrawShape shape, int cycles) override {
        editor_.setPen(shape);
        const auto a = curve().pixelForDrawPoint({0.1, 0.5});
        const auto b = curve().pixelForDrawPoint({0.6, 0.6});
        // The box is always about 0.5 wide. The width is read back from the pixels the drag really spans, the way a
        // step sets it, so the box ends exactly on a cycle edge however a pixel rounds.
        const double span = curve().drawPointAt(b, true).x - curve().drawPointAt(a, true).x;
        curve().getDrawGesture().setCycleWidth(span / cycles);
        curve().mouseDown(synth::ui::test::curveLeftClick(curve(), a));
        curve().mouseDrag(synth::ui::test::curveLeftDrag(curve(), b, a));
        last_ = b;
        anchor_ = a;
        glide().tweenForTest().forceAnimateForTest(true);
    }
    void step(int delta) override { curve().keyPressed(juce::KeyPress(delta > 0 ? ']' : '[')); }
    draw_count_glide_test::Line drawn() override { return curve().getDrawGesture().drawnPreviewLine(); }
    std::string chip() override { return curve().getDrawGesture().chipText().toStdString(); }
    synth::ui::DrawCountGlide& glide() override { return curve().getDrawGesture().getCountGlideForTest(); }
    juce::Component& owner() override { return curve(); }
    draw_count_glide_test::Line release() override {
        curve().mouseUp(synth::ui::test::curveLeftDrag(curve(), last_, anchor_));
        return curve().getDrawnCurvePointsForTest();
    }
    bool byLength(synth::ui::DrawShape) const override {
        return true;
    } // the drawn curve has vertical joins at the box edges

private:
    synth::ui::CurveEditorComponent& curve() { return editor_.getCurveEditor(); }
    synth::ui::test::ShapeRig rig_;
    synth::ui::ShapeListEditor editor_;
    juce::Point<float> last_, anchor_;
};

} // namespace

std::unique_ptr<DrawSurface> makeShapeWindowPen() { return std::make_unique<ShapeWindowPen>(); }

} // namespace draw_count_glide_test
