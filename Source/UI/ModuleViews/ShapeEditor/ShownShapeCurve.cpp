// ShownShapeCurve.cpp -- see ShownShapeCurve.h.
#include "ShownShapeCurve.h"
#include "ShapeMapController.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/MorphMap/MorphMapPalette.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr const char* kBlendHint = "This is the blend. Click a dot to edit its shape.";

/** The dot's colour, looked up in the theme at each paint; one shape has no dots to tell apart and keeps the accent. */
std::function<juce::Colour()> colourOf(const CurveEditorComponent& editor, const ShapeItem& shape, int index) {
    return [&editor, slot = morphColourSlot(shape.colourIndex, index), chosen = shape.colour] {
        return morphShapeColour(synth::theme::themeOf(editor).colors, slot, chosen);
    };
}
} // namespace

ShownShapeCurve::ShownShapeCurve(CurveEditorComponent& editor, ShapeMapController& controller,
                                 ShapeListAdapter& adapter)
    : editor_(editor)
    , controller_(controller)
    , adapter_(adapter)
    , watch_(adapter.restoreSerial()) {
    editor_.onNodeChanged = [this](int) { write(); };
    editor_.onBendChanged = [this](int) { write(); };
    editor_.onPointsChanged = [this] { write(); };
    editor_.onGestureStart = [this] {
        if (isBlend())
            return;
        if (onGesture)
            onGesture(true);
        gestureOpen_ = true;
        adapter_.beginEdit();
    };
    editor_.onGestureEnd = [this] {
        if (!gestureOpen_)
            return;
        write();
        adapter_.endEdit();
        gestureOpen_ = false;
        sync(); // whatever moved while the gesture held the curve still
        if (onGesture)
            onGesture(false);
    };
}

ShownShapeCurve::~ShownShapeCurve() {
    editor_.onNodeChanged = nullptr;
    editor_.onBendChanged = nullptr;
    editor_.onPointsChanged = nullptr;
    editor_.onGestureStart = nullptr;
    editor_.onGestureEnd = nullptr;
}

ShownShapeCurve::Read ShownShapeCurve::read() const {
    Read now;
    now.shown = controller_.shownShape();
    now.generation = adapter_.getGeneration();
    if (adapter_.hasCursor())
        now.cursor = controller_.getBlendCursor();
    return now;
}

// Only what moved is read again, so a caller may ask on every frame and a glide in flight is never restarted. While a
// gesture holds the curve nothing replaces it; what plays (the marker, the dashed line) still follows. A hidden editor
// skips the cursor: the blend is computed once it shows.
void ShownShapeCurve::sync() {
    controller_.refreshIfStale();
    const Read now = read();
    if (gestureOpen_) {
        syncMarker(now);
        return;
    }
    const bool listMoved = !last_.has_value() || last_->generation != now.generation || last_->shown != now.shown;
    if (listMoved || (editor_.isVisible() && now.shown < 0 && !(*last_ == now)))
        load(now);
    syncMarker(now);
}

void ShownShapeCurve::load(const Read& now) {
    const auto shapes = adapter_.getShapes();
    if (shapes.empty() || now.shown >= (int)shapes.size())
        return;
    const bool first = !last_.has_value();
    const bool listMoved = first || last_->generation != now.generation;
    const bool switched = !first && now.shown != shown_;
    const bool restored = watch_.take(adapter_.isRestoring(), adapter_.restoreSerial());
    // 3D or one of Morph 4..6 on or off moves the blend in one step, so it eases there, whoever switched it.
    const bool directionSwitched = !first && now.shown < 0 &&
                                   (last_->cursor.depth.has_value() != now.cursor.depth.has_value() ||
                                    last_->cursor.extra.mask != now.cursor.extra.mask);

    CurveEditorComponent::Shown shown;
    LfoCustomWave curve;
    if (now.shown >= 0) {
        const auto& shape = shapes[(size_t)now.shown];
        curve = shape.curve;
        if (shapes.size() > 1)
            shown.colour = colourOf(editor_, shape, now.shown);
        name_ = shape.name;
    } else {
        curve = adapter_.blendCurveAt(now.cursor);
        shown.colour = [&editor = editor_] { return synth::theme::themeOf(editor).colors.textPrimary; };
        shown.readOnly = true;
        shown.readOnlyHint = kBlendHint;
        name_ = {};
    }
    shown.model = curveModelFromWave(curve);

    using How = CurveEditorComponent::ShowHow;
    How how = How::land;
    if (first || !editor_.isVisible())
        how = How::land;
    else if (switched && (now.shown < 0 || shown_ < 0 || !(curve == lastCurve_)))
        how = How::switchShape;
    else if (restored || directionSwitched)
        how = How::restore;
    else if (now.shown < 0)
        how = How::follow;
    shown_ = now.shown;
    count_ = (int)shapes.size();
    last_ = now;
    lastCurve_ = curve;
    editor_.show(std::move(shown), how);
    if (switched && how != How::switchShape)
        editor_.clearSelection(); // a restore selects the points it brought back, not another shape's
    if (listMoved || switched) {
        describe();
        if (onShownChanged)
            onShownChanged();
    }
}

void ShownShapeCurve::setDescription(const juce::String& text) {
    description_ = text;
    describe();
}

void ShownShapeCurve::describe() {
    if (count_ > 1)
        editor_.setDescription(description_ +
                               (isBlend() ? ", the blend at the morph cursor, read only" : ", editing " + name_));
    else
        editor_.setDescription(description_);
}

// The marker's dot belongs to the curve that plays: the blend, an only shape, a shape the cursor sits on, or the dashed
// line when that is there for it to ride.
void ShownShapeCurve::syncMarker(const Read& now) {
    const bool several = count_ > 1;
    const bool reference = blendLine_ && several && shown_ >= 0 && adapter_.hasCursor();
    if (!reference) {
        lastReference_.reset();
        editor_.setReferenceLine(std::nullopt);
    } else if (editor_.isVisible() && !(lastReference_.has_value() && *lastReference_ == now)) {
        lastReference_ = now;
        editor_.setReferenceLine(curveModelFromWave(adapter_.blendCurveAt(now.cursor)));
    }
    editor_.setMarkerDotAllowed(shown_ < 0 || !several || reference || controller_.ringSitsOn(shown_));
}

void ShownShapeCurve::setBlendLineShown(bool shown) {
    if (blendLine_ == shown)
        return;
    blendLine_ = shown;
    sync();
}

// A list that changed under the editor since the last load (an undo, another view) could put the edit on another shape.
bool ShownShapeCurve::listUnchangedFor(const std::vector<ShapeItem>& shapes) const {
    return shown_ >= 0 && shown_ < (int)shapes.size() && (int)shapes.size() == count_ &&
           shapes[(size_t)shown_].name == name_;
}

void ShownShapeCurve::write() { writeCurve(waveFromCurveModel(editor_.getModel())); }

void ShownShapeCurve::writeCurve(const LfoCustomWave& curve) {
    auto shapes = adapter_.getShapes();
    if (!listUnchangedFor(shapes)) {
        last_.reset(); // put back what the list says
        if (!gestureOpen_)
            sync();
        return;
    }
    lastCurve_ = curve;
    shapes[(size_t)shown_].curve = lastCurve_;
    adapter_.setShapes(shapes);
    if (last_.has_value())
        last_->generation = adapter_.getGeneration();
    syncMarker(read());
    if (onEdited)
        onEdited();
}

void ShownShapeCurve::beginRun() {
    if (isBlend() || gestureOpen_)
        return;
    gestureOpen_ = true;
    adapter_.beginEdit();
}

void ShownShapeCurve::setRunCurve(const LfoCustomWave& curve) {
    if (!gestureOpen_)
        return;
    editor_.setModel(curveModelFromWave(curve));
    writeCurve(curve);
}

void ShownShapeCurve::endRun() {
    if (!gestureOpen_)
        return;
    adapter_.endEdit();
    gestureOpen_ = false;
    sync();
}

bool ShownShapeCurve::edit(const std::function<void(LfoCustomWave&)>& change) {
    sync();
    if (isBlend()) {
        editor_.showReadOnlyHint();
        return false;
    }
    auto shapes = adapter_.getShapes();
    if (gestureOpen_ || !listUnchangedFor(shapes))
        return false;
    adapter_.beginEdit();
    change(shapes[(size_t)shown_].curve);
    adapter_.setShapes(shapes);
    adapter_.endEdit();
    sync();
    return true;
}

} // namespace synth::ui
