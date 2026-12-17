#include "MainComponentAISelection.h"
#include "PresetManager.h"
#include "SoundBrowser/SoundIndex.h"
#include "SoundBrowser/SoundLists.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Library/LibrarySidebarViews.h"

// Concern: what the AI panel's + menu can offer from the app (docs/ai/chat-component.md#selection-as-context): the
// presets, the favourite sounds and the sound search. Only reads; the words are the chips' own.

namespace {
using synth::AIChatComponent;
using Sources = AIChatComponent::SelectionChips::ContextSources;
using Sidebar = std::function<synth::ui::LibrarySidebarViews*()>;
namespace sb = synth::soundbrowser;

constexpr int kMaxModules = 8;

// "modules: Oscillator, Filter, Reverb": the distinct cards of a preset in patch order, without the audio jacks.
juce::String modulesOf(int index) {
    const auto json = juce::JSON::parse(synth::PresetManager::getPresetJSON(index));
    juce::StringArray names;
    if (const auto* nodes = json.getProperty("nodes", {}).getArray())
        for (const auto& node : *nodes) {
            const auto type = node.getProperty("type", {}).toString();
            if (type.isNotEmpty() && type != "Audio Input" && type != "Audio Output")
                names.addIfNotAlreadyThere(type);
        }
    if (names.isEmpty())
        return {};
    names.removeRange(kMaxModules, names.size());
    return "modules: " + names.joinIntoString(", ");
}

juce::String kindWord(sb::SoundKind kind) {
    return kind == sb::SoundKind::Loop ? "loop" : kind == sb::SoundKind::Instrument ? "instrument" : "one-shot";
}

AIChatComponent::SelectionChips::SoundChoice choiceOf(const sb::SoundEntry& entry) {
    juce::StringArray facts{kindWord(entry.kind)};
    if (entry.kind != sb::SoundKind::Instrument && entry.lengthSeconds > 0.0)
        facts.add(juce::String(entry.lengthSeconds, 1) + " s");
    facts.addArray(entry.tags);
    return {juce::File(entry.path).getFileName(), facts.joinIntoString(", ")};
}
} // namespace

void wireAIContextSources(AIChatComponent& chat, Sidebar sidebar, std::function<void()> openSoundBrowser) {
    Sources sources;
    sources.presets = [] {
        std::vector<AIChatComponent::SelectionChips::PresetChoice> out;
        const auto list = synth::PresetManager::getPresetList();
        for (int i = 0; i < list.size(); ++i)
            out.push_back({list[i].name, list[i].category, modulesOf(i)});
        return out;
    };
    sources.favouriteSounds = [sidebar] {
        std::vector<AIChatComponent::SelectionChips::SoundChoice> out;
        if (auto* views = sidebar())
            for (const auto& path : views->getLists().favourites())
                if (const auto entry = views->getIndex().find(path))
                    out.push_back(choiceOf(*entry));
        return out;
    };
    sources.searchSounds = [sidebar](const juce::String& query, int limit) {
        std::vector<AIChatComponent::SelectionChips::SoundChoice> out;
        if (auto* views = sidebar())
            for (const auto& entry : views->getIndex().search(query)) {
                if ((int)out.size() >= limit)
                    break;
                out.push_back(choiceOf(entry));
            }
        return out;
    };
    sources.soundAt =
        [sidebar](const juce::String& path) -> std::optional<AIChatComponent::SelectionChips::SoundChoice> {
        if (auto* views = sidebar())
            if (const auto entry = views->getIndex().find(path))
                return choiceOf(*entry);
        return std::nullopt;
    };
    sources.openSoundBrowser = std::move(openSoundBrowser);
    chat.selectionChips().sources = std::move(sources);
}
