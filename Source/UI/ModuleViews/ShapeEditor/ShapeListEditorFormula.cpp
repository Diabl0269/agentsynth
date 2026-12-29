// ShapeListEditorFormula.cpp -- the LFO shape window's formula: the selected curve as maths, in the bottom bar. Drawing
// writes it, typing in it reshapes the curve, heard at once; one run of typing is one undo step.
#include "Formula/ShapeFormulaRow.h"
#include "ShapeListEditor.h"
#include "ShapeListEditorInternal.h"
#include "ShownShapeCurve.h"

namespace synth::ui {

void ShapeListEditor::buildFormulaRow(int focusOrder) {
    formula_ = std::make_unique<ShapeFormulaRow>();
    formula_->getField().setExplicitFocusOrder(focusOrder);
    formula_->setExplicitFocusOrder(focusOrder);
    formula_->onStart = [this] { shownCurve_->beginRun(); };
    formula_->onWave = [this](const LfoCustomWave& wave) { shownCurve_->setRunCurve(wave); };
    formula_->onEnd = [this] {
        shownCurve_->endRun();
        shapes_ = adapter_->getShapes();
        lastGeneration_ = adapter_->getGeneration();
        chips_->setShapes(shapes_, false);
        controller_.refresh();
    };
    formula_->onProblem = [this](const juce::String& problem) { showStatus(problem); };
    addAndMakeVisible(*formula_);
}

// The blend is no shape of the list, so it has no formula to read or type.
void ShapeListEditor::showFormula() {
    if (formula_ == nullptr || shownCurve_->isGestureOpen())
        return;
    if (selected_ >= 0 && selected_ < (int)shapes_.size())
        formula_->setWave(shapes_[(size_t)selected_].curve);
    else
        formula_->showNone(kPickADotFirst);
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
