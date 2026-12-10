// Concern: a macro's designed face surviving extract-and-insert with every item's node renumbered to the pasted
// copy, independent faces per insert, nested faces, and a hand-edited snippet dropping only what is wrong.
#include "../../UniqueTempDir.h"
#include "MacroFace.h"
#include "SnippetManagerTestHelpers.h"

using synth::CardParamItem;
using synth::CardSection;
using synth::MacroFace;

namespace {

juce::AudioProcessorGraph::Node::Ptr addWithUuid(juce::AudioProcessorGraph& graph,
                                                 std::unique_ptr<juce::AudioProcessor> processor, int x) {
    auto node = addAt(graph, std::move(processor), x, 0);
    node->properties.set("uuid", juce::Uuid().toDashedString());
    return node;
}

juce::String uuidOf(const juce::AudioProcessorGraph::Node::Ptr& node) { return node->properties["uuid"].toString(); }

/** The id of the first parameter the module exposes. */
juce::String firstParamId(const juce::AudioProcessorGraph::Node::Ptr& node) {
    for (auto* param : node->getProcessor()->getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            return withId->paramID;
    return {};
}

CardParamItem paramItem(const juce::String& node, const juce::String& paramId) {
    CardParamItem item;
    item.paramId = paramId;
    item.node = node;
    return item;
}

MacroFace faceOf(std::vector<CardParamItem> items, double width = 1.5) {
    MacroFace face;
    face.widthStep = width;
    CardSection s;
    s.id = "main";
    s.title = "Tone";
    for (auto& item : items)
        s.items.emplace_back(std::move(item));
    face.layout.sections.push_back(std::move(s));
    return face;
}

std::vector<juce::String> itemNodes(const MacroFace& face) {
    std::vector<juce::String> nodes;
    for (const auto& s : face.layout.sections)
        for (const auto& item : s.items)
            nodes.push_back(std::get<CardParamItem>(item).node.value_or(juce::String()));
    return nodes;
}

/** A graph of one oscillator and one filter in a macro whose face has an item on each. */
struct FacedPair {
    juce::AudioProcessorGraph graph;
    juce::AudioProcessorGraph::Node::Ptr osc = addWithUuid(graph, std::make_unique<OscillatorModule>(), 0);
    juce::AudioProcessorGraph::Node::Ptr filter = addWithUuid(graph, std::make_unique<FilterModule>(), 300);
    MacroSet macros;

    FacedPair() {
        Macro macro;
        macro.name = "Faced";
        macro.members = {uuidOf(osc), uuidOf(filter)};
        macro.face =
            faceOf({paramItem(uuidOf(osc), firstParamId(osc)), paramItem(uuidOf(filter), firstParamId(filter))});
        macros.add(macro);
    }

    juce::var extract() {
        return SnippetManager::extractSnippet(graph, {osc->nodeID, filter->nodeID}, "Faced",
                                              /*includeExtraState=*/false, macros);
    }
};

/** The uuids a freshly inserted copy of `FacedPair` was given, by module kind. */
struct Copy {
    juce::String osc;
    juce::String filter;
};

Copy copyUuids(juce::AudioProcessorGraph& target, const std::vector<juce::AudioProcessorGraph::NodeID>& added) {
    Copy copy;
    for (auto id : added) {
        auto* node = target.getNodeForId(id);
        if (dynamic_cast<OscillatorModule*>(node->getProcessor()) != nullptr)
            copy.osc = node->properties["uuid"].toString();
        else if (dynamic_cast<FilterModule*>(node->getProcessor()) != nullptr)
            copy.filter = node->properties["uuid"].toString();
    }
    return copy;
}

/** A deep copy of `snippet` whose first macro's "face" is `face` (or removed when void). */
juce::var withSnippetFace(const juce::var& snippet, const juce::var& face) {
    juce::var copy = snippet.clone();
    auto* macro = copy.getProperty("macros", {}).getArray()->getReference(0).getDynamicObject();
    if (face.isVoid())
        macro->removeProperty("face");
    else
        macro->setProperty("face", face);
    return copy;
}

juce::var snippetFaceVar(std::vector<CardParamItem> items, double width = 1.5) {
    return faceOf(std::move(items), width).toVar();
}

/** The snippet's own node id of the first node (the oscillator) and of the second (the filter). */
std::pair<int, int> snippetMemberIds(const juce::var& snippet) {
    const auto& members =
        *snippet.getProperty("macros", {}).getArray()->getReference(0).getProperty("members", {}).getArray();
    return {(int)members[0], (int)members[1]};
}

} // namespace

TEST(SnippetMacroFace, FaceSurvivesExtractAndInsertWithNodesRemappedToTheCopy) {
    FacedPair src;
    const auto snippet = src.extract();

    juce::AudioProcessorGraph target;
    std::vector<Macro> addedMacros;
    const auto added = SnippetManager::insertSnippet(snippet, target, {0, 0}, false, &addedMacros);
    ASSERT_EQ(added.size(), 2u);
    ASSERT_EQ(addedMacros.size(), 1u);
    ASSERT_TRUE(addedMacros[0].face.has_value());

    const auto copy = copyUuids(target, added);
    ASSERT_TRUE(copy.osc.isNotEmpty() && copy.filter.isNotEmpty());
    EXPECT_NE(copy.osc, uuidOf(src.osc));
    EXPECT_EQ(itemNodes(*addedMacros[0].face), (std::vector<juce::String>{copy.osc, copy.filter}));
    EXPECT_EQ(addedMacros[0].face->widthStep, 1.5);
    const auto& item = std::get<CardParamItem>(addedMacros[0].face->layout.sections[0].items[0]);
    EXPECT_EQ(item.paramId, firstParamId(src.osc));
}

TEST(SnippetMacroFace, InsertingTwiceGivesTwoFacesPointingAtTheirOwnCopies) {
    FacedPair src;
    const auto snippet = src.extract();

    juce::AudioProcessorGraph target;
    std::vector<Macro> first;
    std::vector<Macro> second;
    const auto addedFirst = SnippetManager::insertSnippet(snippet, target, {0, 0}, false, &first);
    const auto addedSecond = SnippetManager::insertSnippet(snippet, target, {900, 0}, false, &second);
    ASSERT_EQ(first.size(), 1u);
    ASSERT_EQ(second.size(), 1u);
    ASSERT_TRUE(first[0].face && second[0].face);

    const auto a = copyUuids(target, addedFirst);
    const auto b = copyUuids(target, addedSecond);
    EXPECT_EQ(itemNodes(*first[0].face), (std::vector<juce::String>{a.osc, a.filter}));
    EXPECT_EQ(itemNodes(*second[0].face), (std::vector<juce::String>{b.osc, b.filter}));
    EXPECT_NE(a.osc, b.osc);
}

TEST(SnippetMacroFace, ParentFaceNamingANestedChildsMemberSurvives) {
    juce::AudioProcessorGraph graph;
    auto osc = addWithUuid(graph, std::make_unique<OscillatorModule>(), 0);
    auto filter = addWithUuid(graph, std::make_unique<FilterModule>(), 300);

    MacroSet macros;
    Macro parent;
    parent.name = "Parent";
    parent.members = {uuidOf(osc)};
    const auto parentId = macros.add(parent);
    Macro child;
    child.name = "Child";
    child.parentId = parentId;
    child.members = {uuidOf(filter)};
    macros.add(child);
    macros.find(parentId)->face =
        faceOf({paramItem(uuidOf(osc), firstParamId(osc)), paramItem(uuidOf(filter), firstParamId(filter))});

    const auto snippet = SnippetManager::extractSnippet(graph, {osc->nodeID, filter->nodeID}, "Nested", false, macros);

    juce::AudioProcessorGraph target;
    std::vector<Macro> addedMacros;
    const auto added = SnippetManager::insertSnippet(snippet, target, {0, 0}, false, &addedMacros);
    ASSERT_EQ(added.size(), 2u);
    ASSERT_EQ(addedMacros.size(), 2u);
    const auto copy = copyUuids(target, added);

    const Macro* restoredParent = nullptr;
    for (const auto& m : addedMacros)
        if (m.name == "Parent")
            restoredParent = &m;
    ASSERT_NE(restoredParent, nullptr);
    ASSERT_TRUE(restoredParent->face.has_value());
    EXPECT_EQ(itemNodes(*restoredParent->face), (std::vector<juce::String>{copy.osc, copy.filter}));
}

TEST(SnippetMacroFace, PartialSelectionCarriesNoMacroAndSoNoFace) {
    FacedPair src;
    const auto snippet = SnippetManager::extractSnippet(src.graph, {src.osc->nodeID}, "Half", false, src.macros);

    juce::AudioProcessorGraph target;
    std::vector<Macro> addedMacros;
    ASSERT_EQ(SnippetManager::insertSnippet(snippet, target, {0, 0}, false, &addedMacros).size(), 1u);
    EXPECT_TRUE(addedMacros.empty());
}

TEST(SnippetMacroFace, FacelessMacroWritesNoFaceKey) {
    FacedPair src;
    src.macros.find(src.macros.getAll()[0].id)->face.reset();
    const auto snippet = src.extract();
    const auto& macroVar = snippet.getProperty("macros", {}).getArray()->getReference(0);
    EXPECT_FALSE(macroVar.getDynamicObject()->hasProperty("face"));
}

TEST(SnippetMacroFace, FaceKeyIsWrittenWithSnippetNodeIdsAsStrings) {
    FacedPair src;
    const auto snippet = src.extract();
    const auto face =
        MacroFace::fromVar(snippet.getProperty("macros", {}).getArray()->getReference(0).getProperty("face", {}));
    ASSERT_TRUE(face.has_value());
    const auto [oscId, filterId] = snippetMemberIds(snippet);
    EXPECT_EQ(itemNodes(*face), (std::vector<juce::String>{juce::String(oscId), juce::String(filterId)}));
}

TEST(SnippetMacroFace, PrepareForInsertRenumbersTheFaceThroughTheSameIdMap) {
    FacedPair src;
    const auto snippet = src.extract();
    const auto [oscId, filterId] = snippetMemberIds(snippet);

    const auto prepared = SnippetManager::prepareForInsert(snippet, {0, 0}, /*idBase=*/5000);
    const auto& macroVar = prepared.getProperty("macros", {}).getArray()->getReference(0);
    ASSERT_TRUE(macroVar.getDynamicObject()->hasProperty("face"));
    const auto face = MacroFace::fromVar(macroVar.getProperty("face", {}));
    ASSERT_TRUE(face.has_value());
    const auto& members = *macroVar.getProperty("members", {}).getArray();
    ASSERT_EQ(members.size(), 2);
    EXPECT_EQ(itemNodes(*face),
              (std::vector<juce::String>{juce::String((int)members[0]), juce::String((int)members[1])}));
    EXPECT_NE((int)members[0], oscId) << "the ids really were renumbered";
    (void)filterId;
}

TEST(SnippetMacroFace, HandEditedFaceWithAnUnknownParamIdDropsOnlyTheFace) {
    FacedPair src;
    const auto snippet = src.extract();
    const auto [oscId, filterId] = snippetMemberIds(snippet);
    const auto edited =
        withSnippetFace(snippet, snippetFaceVar({paramItem(juce::String(oscId), "no-such-param"),
                                                 paramItem(juce::String(filterId), firstParamId(src.filter))}));

    juce::AudioProcessorGraph target;
    std::vector<Macro> addedMacros;
    ASSERT_EQ(SnippetManager::insertSnippet(edited, target, {0, 0}, false, &addedMacros).size(), 2u);
    ASSERT_EQ(addedMacros.size(), 1u);
    EXPECT_EQ(addedMacros[0].members.size(), 2u);
    EXPECT_FALSE(addedMacros[0].face.has_value());
}

TEST(SnippetMacroFace, HandEditedFaceItemOnANodeNotInTheSnippetIsDroppedAndTheRestKept) {
    FacedPair src;
    const auto snippet = src.extract();
    const auto [oscId, filterId] = snippetMemberIds(snippet);
    const auto edited =
        withSnippetFace(snippet, snippetFaceVar({paramItem("987654", firstParamId(src.osc)),
                                                 paramItem(juce::String(filterId), firstParamId(src.filter))}));

    juce::AudioProcessorGraph target;
    std::vector<Macro> addedMacros;
    const auto added = SnippetManager::insertSnippet(edited, target, {0, 0}, false, &addedMacros);
    ASSERT_EQ(addedMacros.size(), 1u);
    ASSERT_TRUE(addedMacros[0].face.has_value());
    EXPECT_EQ(itemNodes(*addedMacros[0].face), (std::vector<juce::String>{copyUuids(target, added).filter}));
}

TEST(SnippetMacroFace, HandEditedGarbageFaceDropsOnlyTheFace) {
    FacedPair src;
    const auto edited = withSnippetFace(src.extract(), juce::var("garbage"));

    juce::AudioProcessorGraph target;
    std::vector<Macro> addedMacros;
    ASSERT_EQ(SnippetManager::insertSnippet(edited, target, {0, 0}, false, &addedMacros).size(), 2u);
    ASSERT_EQ(addedMacros.size(), 1u);
    EXPECT_EQ(addedMacros[0].name, "Faced");
    EXPECT_FALSE(addedMacros[0].face.has_value());
}
