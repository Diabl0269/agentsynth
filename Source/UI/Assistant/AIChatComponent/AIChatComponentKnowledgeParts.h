#pragma once

// What the AI panel keeps for the Knowledge notes (docs/ai/knowledge.md). Held behind a pointer so AIChatComponent.h,
// which most of the app includes, does not pull in the store, the switch and the popover slot.

#include "AI/KnowledgeStore.h"
#include "AIChatComponent.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeSwitch.h"
#include <memory>

namespace synth::ui {
class PopoverSlot;
}

namespace synth {

struct AIChatComponent::KnowledgeParts {
    synth::ui::KnowledgeSwitch songSwitch;        // "Use Knowledge" for the open song, saved with the project
    std::shared_ptr<synth::ui::PopoverSlot> slot; // made on the first open
    std::unique_ptr<juce::FileChooser> chooser;   // Import...: kept here, so an import lands if the card has closed
    KnowledgeStore store;
    struct Listener : public juce::ChangeListener {
        explicit Listener(AIChatComponent& o)
            : owner(o) {}
        void changeListenerCallback(juce::ChangeBroadcaster*) override { owner.syncSongKnowledgeSwitch(true); }
        AIChatComponent& owner;
    };
    std::unique_ptr<Listener> listener;
    void closeCard(); // before the store goes: the open card reads it
};

} // namespace synth
