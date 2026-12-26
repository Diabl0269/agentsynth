#include "AI/KnowledgeStore.h"
#include "MainComponent.h"

// Concern: the AI Knowledge notes in the document -- each edit is one undo step, the project file keeps this song's
// notes and its switch, a new or opened project resets them (docs/ai/knowledge.md).

namespace {

// One edit of the notes. The store has already applied it when the step is recorded, so the first perform does nothing;
// undo puts the earlier state back and redo the later one.
class KnowledgeAction final : public juce::UndoableAction {
public:
    KnowledgeAction(synth::KnowledgeStore& store, synth::knowledge::State before, synth::knowledge::State after)
        : store_(store)
        , before_(std::move(before))
        , after_(std::move(after)) {}

    bool perform() override {
        if (std::exchange(firstPerform_, false))
            return true;
        store_.restoreState(after_);
        return true;
    }
    bool undo() override {
        store_.restoreState(before_);
        return true;
    }
    int getSizeInUnits() override {
        return (int)(sizeof(*this) + (before_.notes.size() + after_.notes.size()) * sizeof(synth::knowledge::Note));
    }

private:
    synth::KnowledgeStore& store_;
    synth::knowledge::State before_, after_;
    bool firstPerform_ = true;
};

} // namespace

void MainComponent::wireKnowledge() {
    aiChatComponent.getKnowledgeStore().setUndo([this] { undoManager.undo(); });
    aiChatComponent.getKnowledgeStore().setRecorder(
        [this](const synth::knowledge::State& before, const synth::knowledge::State& after, bool songScoped) {
            const bool wasClean = undoManager.getEditSerial() == savedEditSerial_;
            undoManager.beginNewTransaction();
            undoManager.recordUiAction(
                std::make_unique<KnowledgeAction>(aiChatComponent.getKnowledgeStore(), before, after));
            // A change that touches only this computer's notes is not a change to the project: a clean project stays
            // clean.
            if (!songScoped && wasClean)
                markDocumentClean();
        });
}
