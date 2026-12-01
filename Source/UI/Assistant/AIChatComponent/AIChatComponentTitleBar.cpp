#include "AIChatComponent.h"
#include "AIChatTitleBar.h"

namespace synth {

// Concern: the title bar's three actions (New chat, History, Export chat) wired to the panel, and starting a new
// conversation. How the bar looks and what its keys are is AIChatTitleBar; the history list is
// AIChatComponentHistory.cpp and the export file is AIChatComponentExport.cpp.

void AIChatComponent::setUpTitleBar() {
    titleBar = std::make_unique<AIChatTitleBar>();
    addAndMakeVisible(*titleBar);
    titleBar->onNewChat = [this] { startNewChat(); };
    titleBar->onHistory = [this] { historyButtonClicked(); };
    titleBar->onExport = [this] { exportChatClicked(); };
    updateExportButton();
}

void AIChatComponent::setShortcutManager(ShortcutManager* shortcuts) { titleBar->setShortcutManager(shortcuts); }

bool AIChatComponent::handleTitleBarShortcut(const juce::KeyPress& key) { return titleBar->handleShortcut(key); }

synth::ui::IconButton& AIChatComponent::getExportButtonForTesting() { return titleBar->exportButton(); }

juce::String AIChatComponent::getHistoryButtonTooltipForTesting() { return titleBar->historyButton().getTooltip(); }

void AIChatComponent::startNewChat() {
    aiService.clearHistory();
    messages.clear();
    firstBuiltMessage_ = 0;
    transcript.clear();
    // A fresh conversation gets a fresh local-history id: the outgoing conversation's file is left alone (its own
    // save() already captured everything up to this point).
    currentLocalConversationId.clear();
    currentLocalConversationCreatedAt.clear();
    // Also clear the CLOUD conversation id (mirrors the same clear sendButtonClicked() does on a Pro-to-Free
    // downgrade): without this, a Pro user's next message after New chat would still carry the OLD x-conversation-id,
    // so the server would append the "new" chat's turns onto the previous cloud thread while a separate fresh file
    // starts locally, local and cloud silently diverging. The server mints a fresh id on the next response either way.
    aiService.setConversationId({});
    updateChatDisplay();
}

} // namespace synth
