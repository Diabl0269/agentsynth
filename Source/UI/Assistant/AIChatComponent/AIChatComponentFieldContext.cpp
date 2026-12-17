#include "AIChatComponentCardReply.h"
#include "AIChatComponentSelection.h"
#include "AddContextButton.h"
#include "ChatFieldDrop.h"
#include "TestMode/TestModeStateProvider.h"

namespace synth {

// Concern: what the request field itself takes -- the frame that holds it and the + button (drops of audio files,
// browser sounds and earlier AI cards, docs/ai/chat-component.md#selection-as-context).

void AIChatComponent::SelectionChips::installFieldContext() {
    outline = std::make_unique<ChatDropOutline>();
    chat.addChildComponent(*outline);
    chat.hooks.fieldArea = [this] { return addContext->getBounds().getUnion(chat.inputField.getBounds()); };
    chat.hooks.over = [this](bool over) { outline->setOver(over); };
    chat.hooks.takesCard = [this](std::int64_t id) {
        const int index = chat.cardReply_->indexOf(id);
        return index >= 0 && CardReply::isTarget(chat.messages[(size_t)index]);
    };
    chat.hooks.cardDropped = [this](std::int64_t id) { chat.cardReply_->begin(id); };
    chat.hooks.filesDropped = [this](const juce::StringArray& paths) {
        for (const auto& path : paths) {
            const auto known = sources.soundAt ? sources.soundAt(path) : std::nullopt;
            addSample(juce::File(path).getFileName(), known ? known->detail : juce::String());
        }
    };
    synth::testmode::setStateProvider(*outline, [this](juce::DynamicObject& into) {
        into.setProperty("dropHighlight", outline->isOver());
        into.setProperty("lastDrop", chat.lastDrop());
    });
}

void AIChatComponent::SelectionChips::placeInputRow(juce::Rectangle<int> row) {
    placeAddContext(row);
    chat.inputField.setBounds(row);
    outline->setBounds(chat.inputField.getBounds());
}

} // namespace synth
