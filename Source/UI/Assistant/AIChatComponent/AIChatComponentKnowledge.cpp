#include "AIChatComponentKnowledgeParts.h"
#include "AIChatTitleBar.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeImport.h"
#include "UI/Layout/PopupHost.h"

namespace synth {

// Concern: the Knowledge notes in the AI panel -- the button that opens the card, the per-song switch, and where the
// request path reads the notes (docs/ai/knowledge.md).

std::unique_ptr<AIChatComponent::KnowledgeParts> AIChatComponent::makeKnowledgeParts(AIChatComponent&) {
    return std::make_unique<KnowledgeParts>();
}

KnowledgeStore& AIChatComponent::getKnowledgeStore() noexcept { return knowledge_->store; }

void AIChatComponent::setKnowledgeSwitchTooltip(const juce::String& text) { knowledge_->songSwitch.setTooltip(text); }

synth::ui::KnowledgeSwitch& AIChatComponent::getSongKnowledgeSwitchForTesting() { return knowledge_->songSwitch; }

void AIChatComponent::setUpKnowledge() {
    knowledge_->store.setGlobalFile(KnowledgeStore::defaultGlobalFile());
    aiService.setKnowledgeSource([this] { return knowledge_->store.linesToSend(); });

    addAndMakeVisible(knowledge_->songSwitch);
    knowledge_->songSwitch.setLabel("Use Knowledge", synth::ui::KnowledgeSwitch::LabelSide::Right);
    knowledge_->songSwitch.setTitle("Use Knowledge for this song");
    knowledge_->songSwitch.setTooltip("Use Knowledge for this song");
    knowledge_->songSwitch.setIsTabStop(true);
    knowledge_->songSwitch.onClick = [this] { knowledge_->store.setSongOn(knowledge_->songSwitch.getToggleState()); };
    knowledge_->songSwitch.setOn(knowledge_->store.songOn(), false);

    knowledge_->listener = std::make_unique<KnowledgeParts::Listener>(*this);
    knowledge_->store.addChangeListener(knowledge_->listener.get());
}

void AIChatComponent::syncSongKnowledgeSwitch(bool animate) {
    knowledge_->songSwitch.setOn(knowledge_->store.songOn(), animate);
}

void AIChatComponent::toggleKnowledgeForSong() { knowledge_->store.setSongOn(!knowledge_->store.songOn()); }

void AIChatComponent::showKnowledgeCard() {
    synth::ui::PopoverOptions options;
    options.trigger = &titleBar->knowledgeButton();
    synth::ui::KnowledgeCard* raw = nullptr;
    if (knowledge_->slot == nullptr)
        knowledge_->slot = std::make_shared<synth::ui::PopoverSlot>();
    knowledge_->slot->open(
        [this, &raw] {
            auto card = std::make_unique<synth::ui::KnowledgeCard>(knowledge_->store);
            raw = card.get();
            card->onImport = [this] {
                synth::ui::requestKnowledgeImport(knowledge_->chooser, [this](const juce::File& file) {
                    const auto outcome = synth::ui::importKnowledgeFile(knowledge_->store, file);
                    if (getKnowledgeCardForTesting() == nullptr) // it closed while the file dialog was up
                        showKnowledgeCard();
                    if (auto* open = getKnowledgeCardForTesting())
                        open->showImportOutcome(outcome);
                });
            };
            return card;
        },
        titleBar->knowledgeButton().getScreenBounds(), this, options);
    if (raw != nullptr) {
        juce::Component::SafePointer<synth::ui::KnowledgeCard> safe(raw);
        juce::MessageManager::callAsync([safe] {
            if (safe != nullptr)
                safe->focusFirstControl();
        });
    }
}

void AIChatComponent::KnowledgeParts::closeCard() {
    if (slot != nullptr)
        slot->close();
}

synth::ui::KnowledgeCard* AIChatComponent::getKnowledgeCardForTesting() const {
    auto* content = knowledge_->slot != nullptr ? knowledge_->slot->content() : nullptr;
    return dynamic_cast<synth::ui::KnowledgeCard*>(content);
}

synth::ui::IconButton& AIChatComponent::getKnowledgeButtonForTesting() { return titleBar->knowledgeButton(); }

} // namespace synth
