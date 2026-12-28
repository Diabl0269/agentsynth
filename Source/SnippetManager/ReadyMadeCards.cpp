#include "SnippetManager/ReadyMadeCards.h"

#include <BinaryData.h>

namespace synth {
namespace {

/** Every embedded .agsnip, parsed. A new card is a file in assets/ready-made-cards/ listed in cmake/Assets.cmake. */
juce::Array<juce::var> bundledCards() {
    juce::Array<juce::var> cards;
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i) {
        const juce::String file = juce::String::fromUTF8(BinaryData::originalFilenames[i]);
        if (!file.endsWith(SnippetManager::kFileExtension))
            continue;
        int size = 0;
        const char* data = BinaryData::getNamedResource(BinaryData::namedResourceList[i], size);
        const auto json = juce::JSON::parse(juce::String::fromUTF8(data, size));
        if (json.isObject())
            cards.add(json);
    }
    return cards;
}

} // namespace

juce::Array<SnippetInfo> ReadyMadeCards::list() {
    juce::Array<SnippetInfo> result;
    for (const auto& card : bundledCards())
        result.add(SnippetManager::describeSnippet(card, {}));
    std::sort(result.begin(), result.end(),
              [](const SnippetInfo& a, const SnippetInfo& b) { return a.name.compareIgnoreCase(b.name) < 0; });
    return result;
}

juce::var ReadyMadeCards::load(const juce::File& userDir, const juce::String& key) {
    if (!isKey(key))
        return SnippetManager::loadSnippet(SnippetManager::fileForName(userDir, key));
    for (const auto& card : bundledCards())
        if (keyForName(SnippetManager::getSnippetName(card)) == key)
            return card;
    return {};
}

} // namespace synth
