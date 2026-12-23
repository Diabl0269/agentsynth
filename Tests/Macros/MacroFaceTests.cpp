// MacroFaceTests.cpp
// Pure struct-level tests for a macro's optional designed face (synth::MacroFace on synth::Macro): the
// MacroSet::toVar/fromVar round trip, the faceless save staying byte-identical, a malformed face dropping only the
// face on load, and pruneFaces / retainOnly / setFace keeping face items on live non-port descendant members.

#include "MacroFace.h"
#include "MacroSet.h"
#include "TestPaths.h"
#include <gtest/gtest.h>

using synth::CardParamItem;
using synth::CardSection;
using synth::Macro;
using synth::MacroFace;
using synth::MacroPort;
using synth::MacroSet;

namespace {

CardParamItem paramItem(const juce::String& node, const juce::String& paramId) {
    CardParamItem item;
    item.paramId = paramId;
    item.node = node;
    return item;
}

CardSection section(const juce::String& id, std::vector<CardParamItem> items,
                    std::optional<juce::String> title = std::nullopt) {
    CardSection s;
    s.id = id;
    s.title = std::move(title);
    for (auto& item : items)
        s.items.emplace_back(std::move(item));
    return s;
}

MacroFace faceOver(std::vector<CardSection> sections, double width = 1.0) {
    MacroFace face;
    face.widthStep = width;
    face.layout.sections = std::move(sections);
    return face;
}

Macro macroOf(const juce::String& id, std::vector<juce::String> members) {
    Macro m;
    m.id = id;
    m.name = id;
    m.members = std::move(members);
    return m;
}

/** Every item node of the face, in order. */
std::vector<juce::String> faceNodes(const synth::MacroFaceRef& face) {
    std::vector<juce::String> nodes;
    if (!face)
        return nodes;
    for (const auto& s : face->layout.sections)
        for (const auto& item : s.items)
            if (const auto* param = std::get_if<CardParamItem>(&item))
                nodes.push_back(param->node.value_or(juce::String()));
    return nodes;
}

juce::String jsonOf(const juce::var& v) { return juce::JSON::toString(v, true); }

/** `state` with macro `index`'s "face" replaced by `face`. */
juce::var withFace(const MacroSet& set, int index, const juce::var& face) {
    juce::var state = set.toVar();
    state.getArray()->getReference(index).getDynamicObject()->setProperty("face", face);
    return state;
}

} // namespace

TEST(MacroFaceSet, RoundTripsThroughMacroSetToVarFromVar) {
    CardParamItem cutoff = paramItem("a", "cutoff");
    cutoff.label = "Brightness";
    cutoff.span = 2;
    MacroSet set;
    Macro m = macroOf("m1", {"a", "b"});
    m.face = faceOver(
        {section("main", {cutoff, paramItem("b", "mix")}, "Tone"), section("extra", {paramItem("b", "gain")})}, 1.5);
    set.add(m);

    MacroSet loaded;
    ASSERT_TRUE(loaded.fromVar(set.toVar()));
    const auto* back = loaded.find("m1");
    ASSERT_NE(back, nullptr);
    ASSERT_TRUE(back->face.has_value());
    EXPECT_EQ(*back->face, *m.face);
    EXPECT_EQ(back->face->widthStep, 1.5);
    EXPECT_EQ(back->face->layout.sections.size(), 2u);
    EXPECT_EQ(faceNodes(back->face), (std::vector<juce::String>{"a", "b", "b"}));
}

TEST(MacroFaceSet, FacelessSaveHasNoFaceKeyAndIsByteIdenticalAfterRoundTrip) {
    MacroSet set;
    set.add(macroOf("m1", {"a", "b"}));
    set.add(macroOf("m2", {"c"}));

    const auto before = jsonOf(set.toVar());
    EXPECT_FALSE(before.contains("\"face\""));

    MacroSet loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(before)));
    EXPECT_EQ(jsonOf(loaded.toVar()), before);
}

TEST(MacroFaceSet, FixtureProjectMacrosRoundTripByteIdentical) {
    const juce::File project(juce::String(TESTS_ROOT_DIR) + "/fixtures/randombient-saw.agsproj/project.json");
    ASSERT_TRUE(project.existsAsFile());
    const auto macros = juce::JSON::parse(project).getProperty("macros", {});
    ASSERT_TRUE(macros.isArray());
    ASSERT_GT(macros.size(), 0);

    MacroSet loaded;
    ASSERT_TRUE(loaded.fromVar(macros));
    EXPECT_EQ(jsonOf(loaded.toVar()), jsonOf(macros));
    EXPECT_FALSE(jsonOf(loaded.toVar()).contains("\"face\""));
}

TEST(MacroFaceSet, MalformedFaceDropsOnlyTheFaceNeverTheLoad) {
    MacroSet set;
    Macro first = macroOf("m1", {"a", "port"});
    MacroPort port;
    port.nodeUuid = "port";
    port.isInput = true;
    port.name = "In";
    first.ports.push_back(port);
    first.face = faceOver({section("main", {paramItem("a", "cutoff")})});
    set.add(first);
    Macro sibling = macroOf("m2", {"c"});
    sibling.face = faceOver({section("main", {paramItem("c", "mix")})});
    set.add(sibling);

    auto widthThree = set.toVar().getArray()->getReference(0).getProperty("face", {}).clone();
    widthThree.getDynamicObject()->setProperty("width", 3);
    auto v1WithSlots = set.toVar().getArray()->getReference(0).getProperty("face", {}).clone();
    {
        auto* layout = new juce::DynamicObject();
        layout->setProperty("version", 1);
        juce::Array<juce::var> slots;
        auto* slot = new juce::DynamicObject();
        slot->setProperty("paramId", "cutoff");
        slots.add(juce::var(slot));
        layout->setProperty("slots", slots);
        v1WithSlots.getDynamicObject()->setProperty("layout", juce::var(layout));
    }
    auto unsupported = set.toVar().getArray()->getReference(0).getProperty("face", {}).clone();
    {
        auto* layout = new juce::DynamicObject();
        layout->setProperty("version", 99);
        unsupported.getDynamicObject()->setProperty("layout", juce::var(layout));
    }

    for (const juce::var& garbage : {juce::var("not a face"), widthThree, v1WithSlots, unsupported}) {
        MacroSet loaded;
        ASSERT_TRUE(loaded.fromVar(withFace(set, 0, garbage))) << jsonOf(garbage).toStdString();
        const auto* m1 = loaded.find("m1");
        ASSERT_NE(m1, nullptr);
        EXPECT_FALSE(m1->face.has_value()) << jsonOf(garbage).toStdString();
        EXPECT_EQ(m1->members.size(), 2u);
        ASSERT_EQ(m1->ports.size(), 1u);
        EXPECT_EQ(m1->ports[0].nodeUuid, "port");
        const auto* m2 = loaded.find("m2");
        ASSERT_NE(m2, nullptr);
        ASSERT_TRUE(m2->face.has_value()) << "a sibling's valid face must survive";
        EXPECT_EQ(*m2->face, *sibling.face);
    }
}

TEST(MacroFaceSet, EmptyFaceWithNoSectionsRoundTrips) {
    MacroSet set;
    Macro m = macroOf("m1", {"a"});
    m.face = faceOver({}, 2.0);
    set.add(m);

    MacroSet loaded;
    ASSERT_TRUE(loaded.fromVar(set.toVar()));
    const auto* back = loaded.find("m1");
    ASSERT_NE(back, nullptr);
    ASSERT_TRUE(back->face.has_value());
    EXPECT_TRUE(back->face->layout.sections.empty());
    EXPECT_EQ(back->face->widthStep, 2.0);
}

TEST(MacroFaceSet, PruneFacesDropsItemsOnRemovedMembers) {
    MacroSet set;
    Macro m = macroOf("m1", {"a", "b"});
    m.face = faceOver({section("main", {paramItem("a", "cutoff"), paramItem("b", "mix")})});
    set.add(m);

    set.removeMemberEverywhere("a");
    EXPECT_TRUE(set.pruneFaces());
    EXPECT_EQ(faceNodes(set.find("m1")->face), (std::vector<juce::String>{"b"}));
    EXPECT_FALSE(set.pruneFaces()) << "nothing left to drop";
}

TEST(MacroFaceSet, PruneFacesDropsItemsOnPortNodes) {
    MacroSet set;
    Macro m = macroOf("m1", {"a", "port"});
    MacroPort port;
    port.nodeUuid = "port";
    port.isInput = true;
    port.name = "In";
    m.ports.push_back(port);
    m.face = faceOver({section("main", {paramItem("a", "cutoff"), paramItem("port", "level")})});
    set.add(m);

    EXPECT_TRUE(set.pruneFaces());
    EXPECT_EQ(faceNodes(set.find("m1")->face), (std::vector<juce::String>{"a"}));
}

TEST(MacroFaceSet, ParentFaceKeepsItemsOnANestedChildsMember) {
    MacroSet set;
    const auto parentId = set.add(macroOf("parent", {"a"}));
    Macro child = macroOf("child", {"b"});
    child.parentId = parentId;
    set.add(child);
    set.find("parent")->face = faceOver({section("main", {paramItem("a", "cutoff"), paramItem("b", "mix")})});

    EXPECT_FALSE(set.pruneFaces());
    EXPECT_EQ(faceNodes(set.find("parent")->face), (std::vector<juce::String>{"a", "b"}));
}

TEST(MacroFaceSet, RetainOnlyDropsItemsOnDeadNodes) {
    MacroSet set;
    Macro m = macroOf("m1", {"a", "b"});
    m.face = faceOver({section("main", {paramItem("a", "cutoff"), paramItem("b", "mix")})});
    set.add(m);

    EXPECT_TRUE(set.retainOnly({"b"}));
    EXPECT_EQ(faceNodes(set.find("m1")->face), (std::vector<juce::String>{"b"}));
}

TEST(MacroFaceSet, MemberMovedFromChildToParentKeepsTheParentsFaceItem) {
    MacroSet set;
    const auto parentId = set.add(macroOf("parent", {"a"}));
    Macro child = macroOf("child", {"b", "c"});
    child.parentId = parentId;
    set.add(child);
    set.find("parent")->face = faceOver({section("main", {paramItem("b", "mix")})});

    auto& members = set.find("child")->members;
    members.erase(std::find(members.begin(), members.end(), juce::String("b")));
    ASSERT_TRUE(set.addMember("parent", "b"));

    EXPECT_FALSE(set.pruneFaces());
    EXPECT_EQ(faceNodes(set.find("parent")->face), (std::vector<juce::String>{"b"}));
}

TEST(MacroFaceSet, SetFaceReturnsFalseForUnchangedFaceOrUnknownMacro) {
    MacroSet set;
    set.add(macroOf("m1", {"a"}));
    const auto face = faceOver({section("main", {paramItem("a", "cutoff")})});

    EXPECT_FALSE(set.setFace("m1", std::nullopt)) << "already faceless";
    EXPECT_FALSE(set.setFace("nope", face));
    EXPECT_TRUE(set.setFace("m1", face));
    EXPECT_FALSE(set.setFace("m1", face));
    EXPECT_TRUE(set.setFace("m1", std::nullopt));
    EXPECT_FALSE(set.find("m1")->face.has_value());
}
