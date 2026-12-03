#include "AIChatComponent.h"
#include "ChatEmptyState.h"

namespace synth {

// Concern: the greeting a new chat shows (ChatEmptyState.h) and when it shows: only while the chat holds no message and
// no request is in flight. The
// message list takes its place only once it has gone.

void AIChatComponent::setUpEmptyState() {
    emptyState = std::make_unique<ChatEmptyState>();
    emptyState->onStarter = [this](const juce::String& text) { prefillInput(text); };
    addChildComponent(*emptyState);
    emptyFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{emptyState.get()});
    // The two never share a frame: the greeting has no background, so a bubble under it would draw its border through
    // the words. The list waits for the greeting to finish leaving, then fades in.
    listFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{&viewport});
    emptyFade_->onHidden = [this] { listFade_->setShown(true); };
    updateEmptyState();
}

void AIChatComponent::updateEmptyState() {
    if (emptyFade_ == nullptr)
        return;
    if (!messages.empty() || isWaitingForResponse) {
        emptyState->stopEntrance();
        if (!emptyFade_->isShown())
            return; // already gone, or on its way out with the list still waiting
        listFade_->snapTo(false);
        emptyFade_->setShown(false);
        if (!emptyFade_->isFading())
            listFade_->snapTo(true); // nothing animated (off screen, Animations off): onHidden never runs
    } else if (!emptyFade_->isShown()) {
        listFade_->snapTo(true);
        emptyFade_->snapTo(true);
        emptyState->playEntrance();
    }
}

// The panel opening is when a waiting greeting is first seen, so it makes its entrance then.
void AIChatComponent::visibilityChanged() {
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
