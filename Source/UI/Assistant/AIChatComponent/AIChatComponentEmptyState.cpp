#include "AIChatComponent.h"
#include "AIChatComponentSelection.h"
#include "ChatEmptyState.h"

namespace synth {

// Concern: the greeting a new chat shows (ChatEmptyState.h) and when it shows: only while the chat holds no message and
// no request is in flight.

void AIChatComponent::setUpEmptyState() {
    emptyState = std::make_unique<ChatEmptyState>();
    emptyState->onStarter = [this](const juce::String& text) { prefillInput(text); };
    addChildComponent(*emptyState);
    emptyFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{emptyState.get()});
    updateEmptyState();
}

void AIChatComponent::prefillInput(const juce::String& text) {
    if (inputField.isReadOnly())
        return; // a request is in flight: the box takes nothing until it ends
    inputField.setText(text, juce::dontSendNotification);
    updateInputRowHeight(false);
    inputField.grabKeyboardFocus();
    inputField.setCaretPosition(inputField.getTotalNumChars());
    ++inputFocusRequests_;
}

void AIChatComponent::updateEmptyState() {
    if (emptyFade_ == nullptr)
        return;
    if (!messages.empty() || isWaitingForResponse) {
        emptyState->stopEntrance();
        emptyFade_->setShown(false);
    } else if (!emptyFade_->isShown()) {
        emptyFade_->snapTo(true);
        emptyState->playEntrance();
    }
}

// The panel opening is when a waiting greeting is first seen, so it makes its entrance then.
void AIChatComponent::visibilityChanged() {
    if (selection_ != nullptr)
        selection_->syncTimer(); // the selection is read only while the panel is visible
    if (isVisible() && emptyStateShownForTesting())
        emptyState->playEntrance();
}

juce::Component* AIChatComponent::getEmptyStateForTesting() const { return emptyState.get(); }

bool AIChatComponent::emptyStateShownForTesting() const { return emptyState != nullptr && emptyState->isVisible(); }

void AIChatComponent::setThinkingForTesting(bool thinking) {
    requestStartMs = juce::Time::getMillisecondCounter();
    setWaiting(thinking);
    // The elapsed time counts up as it does for a real request.
    if (thinking)
        startTimer(kWaitingStatusIntervalMs);
    else
        stopTimer();
    updateChatDisplay();
}

void AIChatComponent::pressStarterForTesting(int i) { emptyState->starterForTesting(i).onClick(); }

} // namespace synth
