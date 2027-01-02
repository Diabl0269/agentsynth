// SnippetManagerCustomModule.cpp -- recognising a saved custom module (one faced macro and nothing else) in a snippet.
#include "SnippetManager.h"
#include "SnippetManager/SnippetManagerInternal.h"
#include <set>

namespace synth {

namespace {

const juce::Array<juce::var>* arrayOf(const juce::var& object, const char* key) {
    auto* obj = object.getDynamicObject();
    return (obj != nullptr && obj->hasProperty(key)) ? obj->getProperty(key).getArray() : nullptr;
}

// Every node id any macro of the snippet names as a member, and (apart) as a jack node or the node of its snapshots.
void collectMacroNodeIds(const juce::Array<juce::var>& macros, std::set<int>& members, std::set<int>& jacks) {
    for (const auto& macro : macros) {
        if (const auto snapshots = macro.getProperty("snapshotNode", {}); !snapshots.isVoid())
            for (auto* ids : {&members, &jacks})
                ids->insert((int)snapshots);
        if (const auto* list = arrayOf(macro, "members"))
            for (const auto& id : *list)
                members.insert((int)id);
        if (const auto* ports = arrayOf(macro, "ports"))
            for (const auto& port : *ports)
                if (auto* portObj = port.getDynamicObject())
                    jacks.insert((int)portObj->getProperty("node"));
    }
}

} // namespace

bool SnippetManager::isCustomModuleSnippet(const juce::var& snippet) {
    const auto* macros = arrayOf(snippet, "macros");
    const auto* nodes = arrayOf(snippet, "nodes");
    if (macros == nullptr || nodes == nullptr || nodes->isEmpty())
        return false;

    // The same parent rule an insert applies, so a broken link reads as top level here as it does there.
    const auto parents = snippet_detail::readMacroParents(*macros);
    int top = -1;
    for (size_t i = 0; i < parents.size(); ++i) {
        if (parents[i] >= 0)
            continue;
        if (top >= 0)
            return false;
        top = (int)i;
    }
    if (top < 0)
        return false;
    auto* topObj = (*macros)[top].getDynamicObject();
    if (topObj == nullptr || !topObj->getProperty("face").isObject())
        return false;

    std::set<int> members, jacks;
    collectMacroNodeIds(*macros, members, jacks);
    for (const auto& node : *nodes) {
        auto* nodeObj = node.getDynamicObject();
        if (nodeObj == nullptr || members.count((int)nodeObj->getProperty("id")) == 0)
            return false;
    }
    return true;
}

juce::StringArray SnippetManager::customModuleMemberTypes(const juce::var& snippet) {
    juce::StringArray types;
    const auto* macros = arrayOf(snippet, "macros");
    const auto* nodes = arrayOf(snippet, "nodes");
    if (macros == nullptr || nodes == nullptr)
        return types;
    std::set<int> members, jacks;
    collectMacroNodeIds(*macros, members, jacks);
    for (const auto& node : *nodes)
        if (auto* nodeObj = node.getDynamicObject();
            nodeObj != nullptr && jacks.count((int)nodeObj->getProperty("id")) == 0)
            types.add(nodeObj->getProperty("type").toString());
    return types;
}

} // namespace synth
