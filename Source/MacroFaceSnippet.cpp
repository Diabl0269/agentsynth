#include "MacroFaceSnippet.h"
#include "MacroFace.h"

namespace synth {

namespace {

// A snippet writes node ids as decimal strings (CardParamItem::node is a string); anything else does not resolve.
std::optional<int> snippetIdOf(const juce::String& node) {
    if (node.isEmpty() || !node.containsOnly("0123456789"))
        return std::nullopt;
    return node.getIntValue();
}

} // namespace

juce::var macroFaceToSnippet(const MacroFace& face, const std::map<juce::String, int>& idForUuid) {
    MacroFace copy = face;
    copy.remapNodes([&](const juce::String& uuid) -> std::optional<juce::String> {
        const auto it = idForUuid.find(uuid);
        if (it == idForUuid.end())
            return std::nullopt;
        return juce::String(it->second);
    });
    return copy.toVar();
}

juce::var remapSnippetMacroFace(const juce::var& face, const std::map<int, int>& idMap) {
    auto parsed = MacroFace::fromVar(face);
    if (!parsed)
        return {};
    parsed->remapNodes([&](const juce::String& node) -> std::optional<juce::String> {
        const auto id = snippetIdOf(node);
        if (!id)
            return std::nullopt;
        const auto it = idMap.find(*id);
        if (it == idMap.end())
            return std::nullopt;
        return juce::String(it->second);
    });
    return parsed->toVar();
}

// A snippet is a file on disk, so its face is untrusted: an item whose node did not come through the insert is
// dropped (as a port whose node vanished is), and anything else wrong drops the whole face, never the modules.
std::optional<MacroFace> restoreSnippetMacroFace(const juce::var& face, const std::map<int, juce::String>& uuidForId,
                                                 const std::set<juce::String>& faceNodes,
                                                 juce::AudioProcessorGraph& graph) {
    auto parsed = MacroFace::fromVar(face);
    if (!parsed)
        return std::nullopt;
    parsed->remapNodes([&](const juce::String& node) -> std::optional<juce::String> {
        const auto id = snippetIdOf(node);
        if (!id)
            return std::nullopt;
        const auto it = uuidForId.find(*id);
        if (it == uuidForId.end())
            return std::nullopt;
        return it->second;
    });
    const auto reason = validateMacroFace(*parsed, faceNodes, macroFaceParamsInGraph(graph));
    if (reason.isNotEmpty()) {
        juce::Logger::writeToLog("Snippet macro face dropped: " + reason);
        return std::nullopt;
    }
    return parsed;
}

} // namespace synth
