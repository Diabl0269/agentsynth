#include "ModCurveEditorView.h"
#include "ModCurveGlyphMorph.h"

#include "UI/Layout/ContextMenuPlacement.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"

namespace synth::ui {

ModCurveEditorView::ModCurveEditorView(std::shared_ptr<ModCurveEditTarget> target)
    : target_(std::move(target))
    , editor_(std::make_unique<CurveEditorComponent>()) {
    editor_->setTitle("Curve editor");
    // The wave spans the whole width, with no headroom to the right of its last point.
    editor_->setVisibleRangeOverride(1.0);
    // Two dots on one x (snap puts them there) draw as a straight step, never a plateau: a plateau's fixed width would
    // take room from every other cell, so the grid would shrink and the dots would drift off its lines.
    editor_->setZeroSegmentPx(0.0f);
    // The x axis is the source's level, not time.
    editor_->setTimeLabelFormatter([](double) { return juce::String(); });
    addAndMakeVisible(*editor_);
    if (auto curve = target_->read()) {
        shown_ = *curve;
        editor_->setModel(curveModelFromWave(shown_.shape));
    }

    editor_->onGestureStart = [this] {
        dragging_ = true;
        target_->beginGesture();
    };
    editor_->onGestureEnd = [this] {
        endLiveDrag();
        target_->commitGesture();
        dragging_ = false;
    };
    // The change callbacks fire inside the gesture, so each lands in the same undo step.
    editor_->onNodeChanged = [this](int) { pushToTarget(); };
    editor_->onBendChanged = [this](int) { pushToTarget(); };
    editor_->onPointsChanged = [this] { pushToTarget(); };
    editor_->onContextMenu = [this](const juce::MouseEvent& e, CurveHitResult hit) { showPointMenu(e, hit); };

    restoreHandle_ = target_->watchRestore([this] { refreshFromTarget(true); });
    changeHandle_ = target_->watchChanges([this] { refreshFromTarget(true); });
}

void ModCurveEditorView::showPointMenu(const juce::MouseEvent& e, CurveHitResult hit) {
    if (hit.kind != CurveHitKind::Node)
        return;
    const int index = hit.index;
    juce::Component::SafePointer<ModCurveEditorView> safeThis(this);
    juce::PopupMenu menu;
    const auto deletePoint = [safeThis, index] {
        if (safeThis != nullptr)
            safeThis->editor_->removeNode(index);
    };
    synth::ui::addDestructiveItem(menu, "Delete Point", deletePoint, editor_->getModel().canRemovePoint(index));
    const auto at = e.getScreenPosition();
    const juce::Rectangle<int> area(at.x, at.y, 1, 1);
    if (showMenu)
        showMenu(menu, area);
    else
        menu.showMenuAsync(contextMenuOptionsAtPoint(at));
}

void ModCurveEditorView::pushToTarget() {
    auto curve = target_->read();
    if (!curve)
        return;
    curve->shape = waveFromCurveModel(editor_->getModel());
    shown_ = *curve;
    // Before the write, so every glyph that hears of it follows the pointer instead of trailing it.
    if (editor_->isPointerEditInProgress())
        glyph_morph::setLiveDrag(target_->identity(), true);
    target_->apply(*curve);
}

// The glyphs that read the curve later (a cable chip's paint, a Macros card's poll) see the dragged curve as the drag's
// own last step, landed, before the drag mark goes.
void ModCurveEditorView::endLiveDrag() {
    const auto key = target_->identity();
    if (!glyph_morph::isLiveDrag(key))
        return;
    if (const auto curve = target_->read())
        glyph_morph::observe(key, *curve);
    glyph_morph::setLiveDrag(key, false);
}

void ModCurveEditorView::refreshFromTarget(bool glide) {
    if (dragging_)
        return;
    const auto curve = target_->read();
    if (!curve) {
        if (!goneReported_ && onTargetGone) {
            goneReported_ = true;
            onTargetGone();
        }
        return;
    }
    // A range-only change (the box's handles) leaves the drawn shape alone.
    auto previous = shown_;
    previous.rangeMin = curve->rangeMin;
    previous.rangeMax = curve->rangeMax;
    shown_ = *curve;
    if (previous == *curve)
        return;
    editor_->setModel(curveModelFromWave(curve->shape), glide);
}

ModCurveEditorView::~ModCurveEditorView() = default;

void ModCurveEditorView::resized() { editor_->setBounds(getLocalBounds()); }

} // namespace synth::ui
