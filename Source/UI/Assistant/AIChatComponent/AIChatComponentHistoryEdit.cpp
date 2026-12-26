#include "AIChatComponent.h"
#include "AIChatComponentAgentAsk.h"
#include "AIChatComponentCardReply.h"
#include "AIChatComponentEditVersions.h"
#include "AIChatComponentSelection.h"
#include "AIChatComponentSteer.h"
#include "AIChatComponentWordReply.h"

namespace synth {

// Concern: naming and organising saved chats -- the auto name from a song, the project a chat built, and the History
// row menu's rename, pin and delete. The saved record's title, pin and project live in members so that a restore and
// every later save write them back unchanged (a derived name never replaces one the person chose).

// A fresh conversation gets a fresh local-history id; the outgoing conversation's file is left alone (its own save()
// already captured everything up to this point).
void AIChatComponent::startNewChat() {
    agentAsks_->cleared();
    steer_->leave();
    aiService.clearHistory();
    messages.clear();
    cardReply_->clear();
    wordReplies_->clear();
    selection_->clear();
    editVersions_->clear();
    firstBuiltMessage_ = 0;
    transcript.clear();
    currentLocalConversationId.clear();
    currentLocalConversationCreatedAt.clear();
    resetConversationMetadata();
    resetFollowUps({});
    // Also clear the CLOUD conversation id (as sendButtonClicked() does on a Pro-to-Free downgrade): without this, a
    // Pro user's next message after New Chat would still carry the OLD x-conversation-id, so the server would append
    // the new chat's turns onto the previous cloud thread while a separate fresh file starts locally. The server mints
    // a fresh id on the next response either way.
    aiService.setConversationId({});
    updateChatDisplay();
}

void AIChatComponent::resetConversationMetadata() {
    currentTitleSource = LocalHistoryStore::kTitleAuto;
    currentTitle = {};
    currentPinned = false;
    savedProjectName = {};
    savedProjectPath = {};
}

void AIChatComponent::adoptConversationMetadata(const LocalConversation& conversation) {
    currentTitleSource = conversation.titleSource == LocalHistoryStore::kTitleUser ? LocalHistoryStore::kTitleUser
                                                                                   : LocalHistoryStore::kTitleAuto;
    currentTitle = conversation.title;
    currentPinned = conversation.pinned;
    savedProjectName = conversation.projectName;
    savedProjectPath = conversation.projectPath;
}

void AIChatComponent::adoptCloudOverlay(const juce::String& id) {
    const auto overlay = LocalHistoryStore::loadOverlay(resolveLocalHistoryDirectory());
    const auto found = overlay.find(id);
    if (found == overlay.end())
        return;
    if (found->second.title.isNotEmpty()) {
        currentTitle = found->second.title;
        currentTitleSource = LocalHistoryStore::kTitleUser;
    }
    currentPinned = found->second.pinned;
}

void AIChatComponent::noteSongPlanTitle(const juce::String& planTitle) {
    if (currentTitleSource == LocalHistoryStore::kTitleAuto && planTitle.trim().isNotEmpty())
        currentTitle = planTitle.trim();
}

void AIChatComponent::noteSongBuilt(const juce::String& planTitle) {
    noteSongPlanTitle(planTitle);
    const auto name = currentProjectName ? currentProjectName().trim() : juce::String();
    savedProjectName = name.isNotEmpty() ? name : planTitle.trim();
    // Only a project already on disk has a file to point at.
    const auto file = currentProjectFile ? currentProjectFile() : juce::File();
    savedProjectPath = file != juce::File() && file.exists() ? file.getFullPathName() : juce::String();
}

bool AIChatComponent::isOpenChat(const juce::String& rowId, const LocalConversationSummary& row) const {
    return currentLocalConversationId.isNotEmpty() &&
           (rowId == currentLocalConversationId || row.localId == currentLocalConversationId);
}

void AIChatComponent::renameHistoryConversation(const juce::String& id, const juce::String& title) {
    const auto name = title.trim();
    if (name.isEmpty())
        return;
    const auto dir = resolveLocalHistoryDirectory();
    const auto row = listedRow(id);
    if (lastHistoryPopupWasCloud && !row.localOnly)
        LocalHistoryStore::editOverlay(dir, id, [&name](LocalHistoryStore::OverlayEntry& e) { e.title = name; });
    else
        LocalHistoryStore::rename(dir, id, name);
    if (isOpenChat(id, row)) {
        currentTitle = name;
        currentTitleSource = LocalHistoryStore::kTitleUser;
    }
    reloadHistoryList();
}

void AIChatComponent::pinHistoryConversation(const juce::String& id, bool pinned) {
    const auto dir = resolveLocalHistoryDirectory();
    const auto row = listedRow(id);
    if (lastHistoryPopupWasCloud && !row.localOnly)
        LocalHistoryStore::editOverlay(dir, id, [pinned](LocalHistoryStore::OverlayEntry& e) { e.pinned = pinned; });
    else
        LocalHistoryStore::setPinned(dir, id, pinned);
    if (isOpenChat(id, row))
        currentPinned = pinned;
    reloadHistoryList();
}

void AIChatComponent::deleteHistoryConversation(const juce::String& id) {
    const auto dir = resolveLocalHistoryDirectory();
    const auto row = listedRow(id);
    if (lastHistoryPopupWasCloud && !row.localOnly)
        LocalHistoryStore::editOverlay(dir, id, [](LocalHistoryStore::OverlayEntry& e) { e.hidden = true; });
    else
        LocalHistoryStore::deleteOne(dir, id);
    // The open chat keeps going as a new saved chat rather than bringing its deleted record back.
    if (isOpenChat(id, row)) {
        currentLocalConversationId.clear();
        currentLocalConversationCreatedAt.clear();
        resetConversationMetadata();
    }
    reloadHistoryList();
}

void AIChatComponent::reloadHistoryList() {
    if (lastHistoryPopupWasCloud) {
        refreshHistoryPopup(cachedCloudHistory, true);
        return;
    }
    std::unique_ptr<ConversationHistorySource> fallback;
    auto* source = resolveLocalHistorySource(fallback);
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    source->list([safeThis](ConversationHistorySource::ListResult result) {
        if (auto* self = safeThis.getComponent())
            self->refreshHistoryPopup(result.conversations, false);
    });
}

} // namespace synth
