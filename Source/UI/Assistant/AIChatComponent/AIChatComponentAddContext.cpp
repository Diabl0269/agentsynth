#include "AIChatComponentCardReply.h"
#include "AIChatComponentSelection.h"
#include "AIChatTitleBar.h"
#include "AddContextButton.h"
#include "ChatNameLinks.h"
#include <algorithm>

namespace synth {

// Concern: what the + menu puts with the next message -- its items and submenus, the presets, samples and the whole
// project that join the chips from it (docs/ai/chat-component.md#selection-as-context), and the earlier AI card a pick
// turns into the card quote.

namespace {
using Item = AddContextButton::Item;

constexpr size_t kMaxTrackAndClipItems = 30; // of each
constexpr size_t kMaxSoundItems = 12;
constexpr size_t kMaxCardItems = 12;

Item line(const juce::String& label, std::function<void()> run) { return {label, nullptr, std::move(run)}; }

Item emptyLine(const juce::String& why) { return {why, nullptr, nullptr, nullptr, false}; }

Item submenu(const juce::String& label, std::function<std::vector<Item>()> children) {
    return {label, nullptr, nullptr, std::move(children)};
}
} // namespace

bool AIChatComponent::SelectionChips::addPart(const std::optional<selectionctx::Part>& part) {
    if (!part || (int)added_.size() >= kMaxAdded || std::any_of(added_.begin(), added_.end(), [&](const auto& held) {
            return held.kind == part->kind && held.full == part->full;
        }))
        return false;
    // Presets, then samples, then the project; each in the order added.
    auto at = added_.begin();
    while (at != added_.end() && (int)at->kind <= (int)part->kind)
        ++at;
    added_.insert(at, *part);
    sync();
    ++chat.inputFocusRequests_;
    chat.inputField.grabKeyboardFocus();
    return true;
}

bool AIChatComponent::SelectionChips::addPreset(const juce::String& name, const juce::String& detail) {
    return addPart(selectionctx::presetPart(name, detail));
}

bool AIChatComponent::SelectionChips::addSample(const juce::String& name, const juce::String& detail) {
    return addPart(selectionctx::samplePart(name, detail));
}

bool AIChatComponent::SelectionChips::addWholeProject() { return addPart(selectionctx::projectPart()); }

void AIChatComponent::SelectionChips::addPin(const juce::String& name) {
    if (const auto pin = selectionctx::pinnedPart(name))
        askAbout(pin);
}

juce::String AIChatComponent::SelectionChips::addedTexts() const {
    juce::StringArray all;
    for (const auto& part : added_)
        all.add(selectionctx::chipText(part));
    return all.joinIntoString("|");
}

bool AIChatComponent::SelectionChips::carriesProject() const {
    return std::any_of(current_.parts.begin(), current_.parts.end(),
                       [](const auto& part) { return part.kind == selectionctx::Kind::project; });
}

void AIChatComponent::SelectionChips::installContextMenu() {
    const auto trackAndClipItems = [this] {
        std::vector<Item> tracks, clips;
        const auto parts = namelinks::hooks().parts ? namelinks::hooks().parts() : std::vector<namelinks::PartRef>();
        for (const auto& part : parts) {
            if (part.kind != namelinks::PartKind::track && part.kind != namelinks::PartKind::clip)
                continue;
            auto& into = part.kind == namelinks::PartKind::track ? tracks : clips;
            if (into.size() < kMaxTrackAndClipItems)
                into.push_back(line(part.name, [this, name = part.name] { addPin(name); }));
        }
        if (tracks.empty() && clips.empty())
            return std::vector<Item>{emptyLine("No tracks or clips yet")};
        if (!tracks.empty() && !clips.empty())
            tracks.push_back({{}, nullptr, nullptr, nullptr, true, true});
        tracks.insert(tracks.end(), clips.begin(), clips.end());
        return tracks;
    };
    const auto presetItems = [this] {
        const auto all = sources.presets ? sources.presets() : std::vector<PresetChoice>();
        if (all.empty())
            return std::vector<Item>{emptyLine("No presets")};
        std::vector<Item> out;
        juce::StringArray categories;
        for (const auto& preset : all)
            categories.addIfNotAlreadyThere(preset.category);
        for (const auto& category : categories)
            out.push_back(submenu(category.isEmpty() ? "Other" : category, [this, all, category] {
                std::vector<Item> inside;
                for (const auto& preset : all)
                    if (preset.category == category)
                        inside.push_back(line(preset.name, [this, preset] { addPreset(preset.name, preset.detail); }));
                return inside;
            }));
        return out;
    };
    const auto soundItems = [this] {
        const auto all = sources.favouriteSounds ? sources.favouriteSounds() : std::vector<SoundChoice>();
        std::vector<Item> out;
        for (const auto& sound : all) {
            if (out.size() >= kMaxSoundItems)
                break;
            out.push_back(line(sound.name, [this, sound] { addSample(sound.name, sound.detail); }));
        }
        if (out.empty())
            out.push_back(emptyLine("No favourite sounds yet"));
        out.push_back({{}, nullptr, nullptr, nullptr, true, true});
        auto browse = line("Browse sounds...", [this] {
            if (sources.openSoundBrowser)
                sources.openSoundBrowser();
        });
        browse.enabled = sources.openSoundBrowser != nullptr;
        out.push_back(std::move(browse));
        return out;
    };
    const auto cardItems = [this] {
        std::vector<Item> out;
        for (auto i = (int)chat.messages.size() - 1; i >= 0 && out.size() < kMaxCardItems; --i) {
            const auto& m = chat.messages[(size_t)i];
            if (CardReply::isTarget(m))
                out.push_back(line(CardReply::titleOf(m), [this, id = m.id] { chat.cardReply_->begin(id); }));
        }
        if (out.empty())
            out.push_back(emptyLine("No AI cards in this chat yet"));
        return out;
    };
    addContext->setItems(
        {{"Selection",
          [this] { return chat.titleBar != nullptr ? chat.titleBar->askSelectionKeyText() : juce::String(); },
          [this] { askAbout(); }},
         {"Point at something",
          [this] { return chat.titleBar != nullptr ? chat.titleBar->pointKeyText() : juce::String(); },
          [this] {
              if (points.requested)
                  points.requested();
          }},
         submenu("Track or clip", trackAndClipItems),
         submenu("Preset", presetItems),
         submenu("Sound or sample", soundItems),
         submenu("Earlier AI card", cardItems),
         line("Whole project", [this] { addWholeProject(); })});
}

} // namespace synth
