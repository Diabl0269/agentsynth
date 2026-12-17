#include "AIChatComponentCardReply.h"
#include "AIChatComponentSelection.h"
#include "AddContextButton.h"
#include "ChatAtNames.h"
#include "ChatFieldDrop.h"
#include "ChatNameLinks.h"
#include "TestMode/TestModeStateProvider.h"
#include <algorithm>

namespace synth {

// Concern: what the request field itself takes -- the frame that holds it and the + button (drops of audio files,
// browser sounds and earlier AI cards) and the @ list (docs/ai/chat-component.md#selection-as-context).

namespace {
constexpr int kMaxSoundMatches = 5;

// Prefix matches first, each group in the order the sources gave (cards, tracks, clips, presets, sounds).
std::vector<ChatAtNames::Choice> ranked(const juce::String& query, std::vector<ChatAtNames::Choice> all) {
    all.erase(std::remove_if(all.begin(), all.end(), [&](const auto& c) { return !c.name.containsIgnoreCase(query); }),
              all.end());
    std::stable_partition(all.begin(), all.end(), [&](const auto& c) { return c.name.startsWithIgnoreCase(query); });
    return all;
}
} // namespace

void AIChatComponent::SelectionChips::installFieldContext() {
    outline = std::make_unique<ChatDropOutline>();
    chat.addChildComponent(*outline);
    chat.hooks.fieldArea = [this] { return addContext->getBounds().getUnion(chat.inputField.getBounds()); };
    chat.hooks.over = [this](bool over) { outline->setOver(over); };
    chat.hooks.takesCard = [this](std::int64_t id) {
        const int index = chat.cardReply_->indexOf(id);
        return index >= 0 && CardReply::isTarget(chat.messages[(size_t)index]);
    };
    chat.hooks.cardDropped = [this](std::int64_t id) { chat.cardReply_->begin(id); };
    chat.hooks.filesDropped = [this](const juce::StringArray& paths) {
        for (const auto& path : paths) {
            const auto known = sources.soundAt ? sources.soundAt(path) : std::nullopt;
            addSample(juce::File(path).getFileName(), known ? known->detail : juce::String());
        }
    };
    synth::testmode::setStateProvider(*outline, [this](juce::DynamicObject& into) {
        into.setProperty("dropHighlight", outline->isOver());
        into.setProperty("lastDrop", chat.lastDrop());
    });

    atNames = std::make_unique<ChatAtNames>(chat.inputField);
    chat.addChildComponent(*atNames);
    atNames->find = [this](const juce::String& query) {
        std::vector<ChatAtNames::Choice> all;
        const auto parts = namelinks::hooks().parts ? namelinks::hooks().parts() : std::vector<namelinks::PartRef>();
        for (const auto kind : {namelinks::PartKind::card, namelinks::PartKind::track, namelinks::PartKind::clip})
            for (const auto& part : parts)
                if (part.kind == kind)
                    all.push_back({part.name,
                                   kind == namelinks::PartKind::card    ? "card"
                                   : kind == namelinks::PartKind::track ? "track"
                                                                        : "clip",
                                   {}});
        for (const auto& preset : sources.presets ? sources.presets() : std::vector<PresetChoice>())
            all.push_back({preset.name, "preset", preset.detail});
        if (sources.searchSounds)
            for (const auto& sound : sources.searchSounds(query, kMaxSoundMatches))
                all.push_back({sound.name, "sample", sound.detail});
        return ranked(query, std::move(all));
    };
    atNames->picked = [this](const ChatAtNames::Choice& choice) {
        if (choice.kind == "preset")
            addPreset(choice.name, choice.detail);
        else if (choice.kind == "sample")
            addSample(choice.name, choice.detail);
        else
            addPin(choice.name);
    };
}

void AIChatComponent::SelectionChips::placeInputRow(juce::Rectangle<int> row) {
    placeAddContext(row);
    chat.inputField.setBounds(row);
    outline->setBounds(chat.inputField.getBounds());
}

} // namespace synth
