#include "AIChatComponent.h"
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

void AIChatComponent::updateEmptyState() {
    if (emptyFade_ == nullptr)
        return;
    emptyFade_->setShown(messages.empty() && !isWaitingForResponse);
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
