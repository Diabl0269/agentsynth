// ShapeListEditorFormula.cpp -- the LFO shape window's formula: the selected curve as maths, in the bottom bar. Drawing
// writes it, typing in it reshapes the curve, heard at once; one run of typing is one undo step.
#include "Formula/ShapeFormulaRow.h"
#include "ShapeListEditor.h"
#include "ShapeListEditorInternal.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"

namespace synth::ui {

void ShapeListEditor::buildFormulaRow(int focusOrder) {
    formula_ = std::make_unique<ShapeFormulaRow>();
    formula_->getField().setExplicitFocusOrder(focusOrder);
    formula_->setExplicitFocusOrder(focusOrder);
    formula_->onStart = [this] {
        curveGestureOpen_ = true;
        adapter_->beginEdit();
    };
    formula_->onWave = [this](const LfoCustomWave& wave) {
        if (shapes_.empty())
            return;
        curve_.setModel(curveModelFromWave(wave));
        shapes_[(size_t)selected_].curve = wave;
        adapter_->setShapes(shapes_);
        lastGeneration_ = adapter_->getGeneration();
    };
    formula_->onEnd = [this] {
        adapter_->endEdit();
        curveGestureOpen_ = false;
        shapes_ = adapter_->getShapes();
        lastGeneration_ = adapter_->getGeneration();
        chips_->setShapes(shapes_, false);
        controller_.refresh();
    };
    formula_->onProblem = [this](const juce::String& problem) { showStatus(problem); };
    addAndMakeVisible(*formula_);
}

void ShapeListEditor::showFormula() {
    if (formula_ != nullptr && !shapes_.empty() && !curveGestureOpen_)
        formula_->setWave(shapes_[(size_t)selected_].curve);
}

void ShapeListEditor::finishTyping() {
    if (formula_ != nullptr)
        formula_->finish();
}

int ShapeListEditor::bottomBarHeight() const {
    if (perNote_ != nullptr)
        return PerNoteBar::kHeight;
    return formula_ != nullptr ? juce::jmax(PerNoteBar::kRowHeight, formula_->getWantedHeight())
                               : PerNoteBar::kRowHeight;
}

} // namespace synth::ui
