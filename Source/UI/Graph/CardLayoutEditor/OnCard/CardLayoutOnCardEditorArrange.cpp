// CardLayoutOnCardEditorArrange.cpp -- the bar's Rows / Columns switch on a macro's face: it shows how the face stands
// (neither side after a hand arrangement) and groups the controls already on it the other way.
// docs/macros/custom-module-design.md.
#include "CardLayoutOnCardEditor.h"

namespace synth::ui {

void CardLayoutOnCardEditor::refreshArrangement() {
    const bool offered = source_ != nullptr && source_->offersArrangements();
    editBar_.setArrangeShown(offered);
    if (offered)
        editBar_.setArrangement(source_->arrangement());
}

// The card keeps its width: the switch moves controls and the edge moves the card.
void CardLayoutOnCardEditor::arrangeAs(FaceArrangement wanted) {
    if (closed_ || source_ == nullptr)
        return;
    flushNudge();
    cancelDrag();
    const auto after = source_->arrangedAs(wanted);
    if (after != source_->currentLayout())
        writeLayout(after);
    refreshArrangement();
    announce(wanted == FaceArrangement::Rows ? "Controls in rows, one module to a row"
                                             : "Controls in columns, one module to a column");
}

} // namespace synth::ui
