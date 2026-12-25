#include "MainComponentReviewChat.h"
#include "AI/ReviewChatFile.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSavedChat.h"

void MainComponentReviewChat::showFrom(MainComponent& mc, const juce::File& bundleDir) {
    const auto contents = synth::reviewchat::read(bundleDir);
    if (!contents.has_value())
        return;
    mc.isAiPanelVisible = true;
    mc.aiPanelSlide_.snapTo(1.0f);
    mc.aiChatComponent.setVisible(true);
    mc.applyToolbarIcons();
    mc.finishPanelSlide(); // lays the window out with the panel open
    using Chat = synth::AIChatComponent::SavedChat;
    Chat::showForReview(mc.aiChatComponent, *contents, bundleDir, mc.audioEngine.getGraph());
    Chat::focusField(mc.aiChatComponent);
}

juce::String MainComponentReviewChat::save(MainComponent& mc, const juce::File& bundleDir, int& messages) {
    const auto contents = synth::AIChatComponent::SavedChat::forReview(mc.aiChatComponent);
    if (!contents.has_value())
        return "no chat to save";
    if (!mc.saveProjectForTest(bundleDir))
        return "could not save " + bundleDir.getFullPathName();
    messages = (int)contents->conversation.messages.size();
    return synth::reviewchat::write(bundleDir, *contents);
}
