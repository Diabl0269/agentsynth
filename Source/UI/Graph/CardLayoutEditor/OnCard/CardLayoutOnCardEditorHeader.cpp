// CardLayoutOnCardEditorHeader.cpp -- the bar's Header button on a macro's face: the panel of the title strip's
// choices, each written at once as one undo step with the card gliding to it.
// docs/macros/custom-module-design.md#the-header.
#include "CardLayoutHeaderPanel.h"
#include "CardLayoutOnCardEditor.h"

namespace synth::ui {

void CardLayoutOnCardEditor::openHeaderPanel() {
    if (closed_ || source_ == nullptr || !source_->offersHeader())
        return;
    if (headerPanel_ != nullptr)
        return dismissPanel();
    flushNudge();
    endDrag();
    closePanel();
    auto panel = std::make_unique<CardLayoutHeaderPanel>();
    juce::Component::SafePointer<CardLayoutOnCardEditor> self(this);
    panel->onChange = [self](const MacroFaceHeader& wanted) {
        if (auto* e = self.getComponent())
            e->chooseHeader(wanted);
    };
    panel->onColour = [self] {
        auto* e = self.getComponent();
        if (e == nullptr || e->source_ == nullptr)
            return;
        e->dismissPanel(); // the picker takes its place, at the same button
        e->source_->pickColour(e->editBar_.getHeaderButton().getScreenBounds());
    };
    panel->onRequestClose = [self] {
        if (auto* e = self.getComponent())
            e->dismissPanel();
    };
    headerPanel_ = panel.get();
    refreshHeader();
    launchPanel(std::move(panel), editBar_.getHeaderButton().getScreenBounds());
}

// After every write, undo and redo: the button is there for a face, and an open panel shows what the face has now.
void CardLayoutOnCardEditor::refreshHeader() {
    const bool offered = source_ != nullptr && source_->offersHeader();
    editBar_.setHeaderShown(offered);
    if (auto* panel = headerPanel_.getComponent(); panel != nullptr && offered)
        panel->setChoices(source_->header(), source_->headerKnobsAvailable(), source_->headerWaveAvailable());
}

void CardLayoutOnCardEditor::chooseHeader(const MacroFaceHeader& wanted) {
    if (closed_ || source_ == nullptr || source_->header() == wanted)
        return;
    flushNudge();
    cancelDrag();
    writeThrough([this, &wanted] { source_->setHeader(wanted); });
}

} // namespace synth::ui
