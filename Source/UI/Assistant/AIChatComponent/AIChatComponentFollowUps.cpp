#include "AIChatComponent.h"
#include "FollowUpRow.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UserSettings.h"

namespace synth {

// Concern: the follow-up suggestions under the latest reply (docs/ai/chat-component.md, Follow-ups) -- which chips a
// reply carries, when the row shows, a press sending its text, and hiding it for one chat or for good.

namespace {
// The chats whose suggestions were hidden, newest last.
constexpr const char* kHiddenChatsKey = "aiFollowUpsHiddenChats";
constexpr int kHiddenChatsKept = 200;
// The service's own limit on one suggestion.
constexpr int kFollowUpMaxLength = 40;

juce::StringArray hiddenChats(juce::ApplicationProperties& props) {
    juce::StringArray ids;
    if (auto* settings = props.getUserSettings())
        ids.addLines(settings->getValue(kHiddenChatsKey));
    ids.removeEmptyStrings();
    return ids;
}
} // namespace

std::vector<juce::String> AIChatComponent::takeFollowUps(juce::var& envelope) {
    std::vector<juce::String> kept;
    auto* object = envelope.getDynamicObject();
    if (object == nullptr || !object->hasProperty("suggestions"))
        return kept;
    if (const auto* list = object->getProperty("suggestions").getArray()) {
        juce::StringArray seen;
        const auto moduleTypes = AIStateMapper::moduleFactoryTypeNames();
        for (const auto& item : *list) {
            const auto text = item.isString() ? item.toString().trim() : juce::String();
            // A press sends the chip as it stands, so one that reads as a request for a new song is never offered.
            if (text.isEmpty() || text.length() > kFollowUpMaxLength || seen.contains(text, true) ||
                shouldPlanSong(text, moduleTypes))
                continue;
            seen.add(text);
            kept.push_back(text);
            if ((int)kept.size() == FollowUpRow::kMaxChips)
                break;
        }
    }
    object->removeProperty("suggestions");
    return kept;
}

void AIChatComponent::setUpFollowUps() {
    followUps_ = std::make_unique<FollowUpRow>();
    messageList.addChildComponent(*followUps_);
    juce::Component::SafePointer<AIChatComponent> safeThis(this);
    // A press, a hide and "Never show them" all move or redraw the row that raised them, so each runs a turn later.
    auto later = [safeThis](std::function<void(AIChatComponent&)> action) {
        juce::MessageManager::callAsync([safeThis, action] {
            if (auto* self = safeThis.getComponent())
                action(*self);
        });
    };
    followUps_->onSend = [later](const juce::String& text) {
        later([text](AIChatComponent& c) { c.sendFollowUp(text); });
    };
    followUps_->onHide = [safeThis] {
        if (auto* self = safeThis.getComponent())
            self->hideFollowUps();
    };
    followUps_->onNever = [later] { later([](AIChatComponent& c) { c.neverShowFollowUps(); }); };
    followUps_->onStep = [safeThis](juce::Component& from, int direction) {
        if (auto* self = safeThis.getComponent())
            synth::ui::stepFocusWithin(*self, direction, &from);
    };
    followUps_->onLayoutChanged = [safeThis] {
        if (auto* self = safeThis.getComponent())
            self->resized();
    };
}

void AIChatComponent::applyFollowUpPreference() {
    syncFollowUps();
    resized();
}

bool AIChatComponent::followUpsEnabled() const {
    auto* settings = appProperties.getUserSettings();
    return settings == nullptr || settings->getBoolValue(synth::kShowFollowUpSuggestionsSettingKey, true);
}

// The row belongs under the latest message only, and only while that is a reply that carries suggestions.
void AIChatComponent::syncFollowUps() {
    const int last = (int)messages.size() - 1;
    const bool offered = last >= 0 && !isWaitingForResponse && messages.back().role == "assistant" &&
                         !messages.back().notice && !messages.back().followUps.empty() && followUpsEnabled();
    if (offered && !followUpsHidden_)
        followUps_->showChips(last, messages.back().followUps);
    else if (!offered || !followUps_->isNoteShown() || followUps_->anchor() != last)
        followUps_->dismiss();
}

void AIChatComponent::sendFollowUp(const juce::String& text) {
    if (isWaitingForResponse || projectLoading_)
        return;
    sendRequest(text, true);
    // The row is leaving: the keyboard goes back to the box, where Escape cancels the request.
    inputField.grabKeyboardFocus();
}

void AIChatComponent::hideFollowUps() {
    const bool hadKeys = followUps_->hasKeyboardFocus(true);
    followUpsHidden_ = true;
    if (auto* settings = appProperties.getUserSettings();
        settings != nullptr && currentLocalConversationId.isNotEmpty()) {
        auto ids = hiddenChats(appProperties);
        ids.addIfNotAlreadyThere(currentLocalConversationId);
        while (ids.size() > kHiddenChatsKept)
            ids.remove(0);
        settings->setValue(kHiddenChatsKey, ids.joinIntoString("\n"));
        settings->saveIfNeeded();
    }
    followUps_->showNote();
    resized();
    if (hadKeys)
        followUps_->neverLink().grabKeyboardFocus();
}

void AIChatComponent::neverShowFollowUps() {
    const bool hadKeys = followUps_->hasKeyboardFocus(true);
    if (auto* settings = appProperties.getUserSettings()) {
        settings->setValue(synth::kShowFollowUpSuggestionsSettingKey, false);
        settings->saveIfNeeded();
    }
    syncFollowUps();
    resized();
    if (hadKeys)
        inputField.grabKeyboardFocus();
}

void AIChatComponent::resetFollowUps(const juce::String& conversationId) {
    followUps_->reset();
    followUpsHidden_ = conversationId.isNotEmpty() && hiddenChats(appProperties).contains(conversationId);
}

} // namespace synth
