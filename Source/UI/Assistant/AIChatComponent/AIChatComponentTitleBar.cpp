#include "AIChatComponent.h"
#include "AIChatComponentSelection.h"
#include "AIChatTitleBar.h"

namespace synth {

// Concern: the title bar's four actions (New chat, History, Knowledge, Export chat) wired to the panel. Starting a new
// conversation is AIChatComponentHistoryEdit.cpp. How the bar looks and what its keys are is AIChatTitleBar; the
// history list is AIChatComponentHistory.cpp and the export file is AIChatComponentExport.cpp.

void AIChatComponent::setUpTitleBar() {
    titleBar = std::make_unique<AIChatTitleBar>();
    addAndMakeVisible(*titleBar);
    titleBar->onNewChat = [this] { startNewChat(); };
    titleBar->onHistory = [this] { historyButtonClicked(); };
    titleBar->onKnowledge = [this] { showKnowledgeCard(); };
    titleBar->onExport = [this] { exportChatClicked(); };
    titleBar->usageWidget().onClick = [this] { usageWidgetClicked(); };
    titleBar->onAskAboutSelection = [this] { selection_->toggle({}, true); };
    titleBar->onPoint = [this] {
        if (selection_->points.toggle)
            selection_->points.toggle();
    };
    titleBar->onKeysChanged = [this] { selection_->refreshTooltips(); };
    updateExportButton();
}

void AIChatComponent::setShortcutManager(ShortcutManager* shortcuts) { titleBar->setShortcutManager(shortcuts); }

bool AIChatComponent::handleTitleBarShortcut(const juce::KeyPress& key) { return titleBar->handleShortcut(key); }

synth::ui::IconButton& AIChatComponent::getExportButtonForTesting() { return titleBar->exportButton(); }

juce::String AIChatComponent::getHistoryButtonTooltipForTesting() { return titleBar->historyButton().getTooltip(); }

} // namespace synth
