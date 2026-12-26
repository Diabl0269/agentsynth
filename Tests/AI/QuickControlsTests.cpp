// QuickControlsTests.cpp
//
// The edit plan's "quickControls" key (Source/AI/QuickControls.h, docs/ai/quick-controls.md): the shape gate refuses
// every rule it holds, the resolver refuses every name that is not in the project as it is now, a front that is there
// already keeps its order, and the card's sentences.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/QuickControls.h"
#include "MacroSet.h"
#include <gtest/gtest.h>

namespace {

juce::var parseQC(const juce::String& json) {
    const auto value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << json;
    return value;
}

juce::String planQC(const juce::String& request, const juce::String& extra = {}) {
    return R"({"mode": "merge", "nodes": [], "connections": [], "quickControls": )" + request + extra + "}";
}

juce::String requestQC(const juce::String& controls = R"([{"node": 2, "param": "cutoff"}])",
                       const juce::String& members = "[1, 2]", const juce::String& extra = {}) {
    return R"({"sound": "Keys", "members": )" + members + R"(, "controls": )" + controls + extra + "}";
}

juce::String refusalQC(const juce::String& plan) {
    synth::QuickControlsRequest out;
    return synth::readQuickControls(parseQC(plan), out);
}

// An Oscillator into a Filter into a Reverb, and an LFO that plays with none of them.
struct ProjectQC {
    juce::AudioProcessorGraph graph;
    synth::MacroSet macros;
    juce::AudioProcessorGraph::Node::Ptr osc = add("Oscillator"), filter = add("Filter"), reverb = add("Reverb"),
                                         other = add("LFO");

    ProjectQC() {
        connect(*osc, *filter);
        connect(*filter, *reverb);
    }

    juce::AudioProcessorGraph::Node::Ptr add(const juce::String& type) {
        auto node = graph.addNode(synth::AIStateMapper::createModule(type));
        synth::AIStateMapper::ensureNodeUuid(node.get());
        return node;
    }
    void connect(juce::AudioProcessorGraph::Node& from, juce::AudioProcessorGraph::Node& to) {
        ASSERT_TRUE(graph.addConnection({{from.nodeID, 0}, {to.nodeID, 0}}));
    }
    static juce::String uuid(const juce::AudioProcessorGraph::Node::Ptr& node) {
        return node->properties["uuid"].toString();
    }
    juce::String group(const juce::String& name, const std::vector<juce::AudioProcessorGraph::Node::Ptr>& nodes,
                       synth::MacroFaceRef face = std::nullopt) {
        synth::Macro macro;
        macro.name = name;
        for (const auto& node : nodes)
            macro.members.push_back(uuid(node));
        macro.face = std::move(face);
        return macros.add(macro);
    }
    synth::QuickControlsRequest request(const juce::String& sound,
                                        const std::vector<juce::AudioProcessorGraph::Node::Ptr>& members,
                                        const std::vector<std::pair<juce::uint32, juce::String>>& controls) const {
        synth::QuickControlsRequest out;
        out.sound = sound;
        for (const auto& node : members)
            out.members.push_back(node->nodeID.uid);
        for (const auto& [node, param] : controls)
            out.controls.push_back({node, param, std::nullopt, false});
        return out;
    }
    juce::String resolve(const synth::QuickControlsRequest& request) {
        return synth::resolveQuickControls(request, graph, macros, resolved);
    }
    juce::uint32 id(const juce::AudioProcessorGraph::Node::Ptr& node) const { return node->nodeID.uid; }

    synth::ResolvedQuickControls resolved;
};

synth::CardSection sectionQC(const juce::String& id, const juce::String& uuid, const juce::String& param) {
    synth::CardSection section;
    section.id = id;
    section.title = id;
    synth::CardParamItem item;
    item.paramId = param;
    item.node = uuid;
    section.items.emplace_back(item);
    return section;
}

synth::MacroFace faceQC(std::vector<synth::CardSection> sections) {
    synth::MacroFace face;
    face.layout.version = synth::CardLayout::kCurrentVersion;
    face.layout.sections = std::move(sections);
    return face;
}

} // namespace

TEST(QuickControls, AValidRequestIsReadInOrder) {
    synth::QuickControlsRequest out;
    ASSERT_EQ(
        synth::readQuickControls(
            parseQC(planQC(requestQC(
                R"([{"node": 2, "param": "cutoff", "asked": true}, {"node": 1, "param": "level", "label": "Loud"}])",
                "[1, 2]", R"(, "count": 6, "note": "No more fit.")"))),
            out),
        "");
    EXPECT_EQ(out.sound, "Keys");
    EXPECT_EQ(out.members, (std::vector<juce::uint32>{1, 2}));
    ASSERT_EQ(out.controls.size(), 2u);
    EXPECT_EQ(out.controls[0].param, "cutoff");
    EXPECT_TRUE(out.controls[0].asked);
    EXPECT_FALSE(out.controls[0].label.has_value());
    EXPECT_EQ(out.controls[1].label, juce::String("Loud"));
    EXPECT_EQ(out.count, 6);
    EXPECT_EQ(out.note, "No more fit.");
}

TEST(QuickControls, EveryObjectIsClosedAndItsPartsAreThere) {
    EXPECT_TRUE(refusalQC(planQC("[]")).contains("must be an object"));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}])", "[1, 2]", R"(, "face": {})")))
                    .contains("unknown field \"face\""));
    EXPECT_TRUE(
        refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff", "x": 3}])"))).contains("unknown field \"x\""));
    EXPECT_TRUE(
        refusalQC(planQC(R"({"members": [1], "controls": [{"node": 1, "param": "a"}]})")).contains("\"sound\""));
    EXPECT_TRUE(refusalQC(planQC(R"({"sound": " ", "members": [1], "controls": [{"node": 1, "param": "a"}]})"))
                    .contains("non-empty"));
    EXPECT_TRUE(refusalQC(planQC(R"({"sound": ")" + juce::String::repeatedString("s", 121) +
                                 R"(", "members": [1], "controls": [{"node": 1, "param": "a"}]})"))
                    .contains("longer than 120"));
    EXPECT_TRUE(refusalQC(planQC(R"({"sound": "K", "controls": []})")).contains("\"members\""));
    EXPECT_TRUE(refusalQC(planQC(requestQC("[]"))).contains("\"controls\""));
}

TEST(QuickControls, MembersAreDistinctNodeIdsWithinTheLimit) {
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}])", "[]"))).contains("\"members\""));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}])", "[2, 2]"))).contains("twice"));
    for (const auto* bad : {"[1, \"2\"]", "[1, 2.5]", "[-1, 2]", "[true]"})
        EXPECT_TRUE(
            refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}])", bad))).contains("integer node ids"))
            << bad;
    juce::StringArray many;
    for (int i = 0; i < 129; ++i)
        many.add(juce::String(i));
    EXPECT_TRUE(
        refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}])", "[" + many.joinIntoString(",") + "]")))
            .contains("more than 128"));
}

TEST(QuickControls, ControlsNameAMemberOnceAndKeepTheirBounds) {
    EXPECT_TRUE(refusalQC(planQC(requestQC("[7]"))).contains("must be an object"));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"param": "cutoff"}])"))).contains("needs \"node\""));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 9, "param": "cutoff"}])"))).contains("not one of \"members\""));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 2}])"))).contains("needs \"param\""));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}, {"node": 2, "param": "cutoff"}])")))
                    .contains("listed twice"));
    EXPECT_TRUE(refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff", "label": ")" +
                                           juce::String::repeatedString("l", 41) + "\"}]")))
                    .contains("longer than 40"));
    EXPECT_TRUE(
        refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff", "asked": 1}])"))).contains("true or false"));
    juce::StringArray many;
    for (int i = 0; i < 17; ++i)
        many.add(R"({"node": 2, "param": "p)" + juce::String(i) + "\"}");
    EXPECT_TRUE(refusalQC(planQC(requestQC("[" + many.joinIntoString(",") + "]"))).contains("more than 16"));
}

TEST(QuickControls, TheCountAndTheNoteKeepTheirBounds) {
    const auto with = [](const juce::String& extra) {
        return refusalQC(planQC(requestQC(R"([{"node": 2, "param": "cutoff"}])", "[1, 2]", extra)));
    };
    for (const auto* bad : {"0", "17", "2.5", "\"4\""})
        EXPECT_TRUE(with(juce::String(R"(, "count": )") + bad).contains("\"count\"")) << bad;
    EXPECT_TRUE(with(R"(, "note": 3)").contains("\"note\""));
    EXPECT_TRUE(with(R"(, "note": ")" + juce::String::repeatedString("n", 161) + "\"").contains("longer than 160"));
}

// The card promises the sound stays the same, so nothing else may ride along.
TEST(QuickControls, AnyOtherChangeInThePlanIsRefused) {
    for (const auto* extra :
         {R"(, "timelineOps": [{"op": "addTrack", "name": "A"}])", R"(, "remove": [1])",
          R"(, "removeModulations": [{"source": 1}])", R"(, "modulations": [{"source": 1}])",
          R"(, "module": {"name": "W"})", R"(, "setTempo": {"bpm": 90})", R"(, "macros": [{"id": "x"}])"})
        EXPECT_TRUE(refusalQC(planQC(requestQC(), extra)).contains("only change")) << extra;
    const auto nodes = juce::String(R"({"mode": "merge", "nodes": [{"id": 2, "type": "Filter"}], "quickControls": )");
    EXPECT_TRUE(refusalQC(nodes + requestQC() + "}").contains("\"nodes\" is filled in"));
    const auto replace = juce::String(R"({"mode": "replace", "quickControls": )");
    EXPECT_TRUE(refusalQC(replace + requestQC() + "}").contains("\"mode\""));
}

TEST(QuickControls, LooseModulesGetAFrontOfTheirOwn) {
    ProjectQC p;
    const auto request = p.request("Keys", {p.osc, p.filter, p.reverb}, {{p.id(p.filter), "cutoff"}});
    ASSERT_EQ(p.resolve(request), "");
    EXPECT_EQ(p.resolved.macroId, "");
    EXPECT_EQ(p.resolved.memberUuids, (std::vector<juce::String>{p.uuid(p.osc), p.uuid(p.filter), p.uuid(p.reverb)}));
    ASSERT_EQ(p.resolved.face.layout.sections.size(), 1u);
    EXPECT_EQ(p.resolved.face.layout.sections[0].title, juce::String("Quick controls"));
    ASSERT_EQ(p.resolved.rows.size(), 1u);
    EXPECT_EQ(p.resolved.rows[0].control, "Cutoff");
    EXPECT_EQ(p.resolved.rows[0].source, "from Filter");
}

TEST(QuickControls, ASoundOfOneModuleIsEnough) {
    ProjectQC p;
    EXPECT_EQ(p.resolve(p.request("Wobble", {p.other}, {{p.id(p.other), "level"}})), "");
    EXPECT_EQ(p.resolved.memberUuids.size(), 1u);
}

TEST(QuickControls, MembersThatAreNotOneSoundAreRefused) {
    ProjectQC p;
    const std::vector<std::pair<juce::uint32, juce::String>> cutoff{{p.id(p.filter), "cutoff"}};
    EXPECT_TRUE(p.resolve(p.request("Keys", {p.filter, p.other}, cutoff)).contains("not one sound"));
    auto gone = p.request("Keys", {p.filter}, cutoff);
    gone.members.push_back(4000);
    EXPECT_TRUE(p.resolve(gone).contains("node 4000 is not in this project"));

    p.group("Keys", {p.osc, p.filter});
    EXPECT_TRUE(p.resolve(p.request("Keys", {p.filter}, cutoff)).contains("are not the nodes of \"Keys\""));
    EXPECT_TRUE(p.resolve(p.request("Pad", {p.osc, p.filter}, cutoff)).contains("is not the name of the sound"));
    EXPECT_TRUE(p.resolve(p.request("Pad", {p.filter}, cutoff)).contains("not one sound")) << "part of a macro";
    EXPECT_EQ(p.resolve(p.request("Keys", {p.osc, p.filter}, cutoff)), "");
    EXPECT_FALSE(p.resolved.macroId.isEmpty());
}

TEST(QuickControls, AParameterTheModuleDoesNotHaveIsRefused) {
    ProjectQC p;
    const auto refused = [&](const juce::String& param) {
        return p.resolve(p.request("Keys", {p.osc, p.filter, p.reverb}, {{p.id(p.filter), param}}));
    };
    EXPECT_TRUE(refused("notAParam").contains("\"notAParam\" is not a control"));
    EXPECT_TRUE(refused("poly").contains("is not a control")) << "the card draws its own Poly switch";
    EXPECT_TRUE(refused("Cutoff").contains("is not a control")) << "the id, not the name";
}

TEST(QuickControls, AFrontThatIsThereAlreadyKeepsItsOrderAndTheKnobsGoUnderIt) {
    ProjectQC p;
    const auto tone = sectionQC("tone", p.uuid(p.filter), "resonance");
    const auto space = sectionQC("space", p.uuid(p.reverb), "mix");
    p.group("Keys", {p.osc, p.filter, p.reverb}, synth::MacroFaceRef(faceQC({tone, space})));
    const std::vector<juce::AudioProcessorGraph::Node::Ptr> all{p.osc, p.filter, p.reverb};
    ASSERT_EQ(p.resolve(p.request("Keys", all, {{p.id(p.reverb), "mix"}, {p.id(p.filter), "cutoff"}})), "");
    const auto& sections = p.resolved.face.layout.sections;
    ASSERT_EQ(sections.size(), 3u);
    EXPECT_TRUE(sections[0] == tone);
    EXPECT_TRUE(sections[1] == space);
    ASSERT_EQ(sections[2].items.size(), 1u) << "the Mix is on the front already";
    EXPECT_EQ(std::get<synth::CardParamItem>(sections[2].items[0]).paramId, "cutoff");
    ASSERT_EQ(p.resolved.rows.size(), 1u);

    // A second request adds to the same row, and nothing at all when everything is there.
    p.macros.setFace(p.macros.getAll().front().id, synth::MacroFaceRef(p.resolved.face));
    ASSERT_EQ(p.resolve(p.request("Keys", all, {{p.id(p.osc), "level"}})), "");
    ASSERT_EQ(p.resolved.face.layout.sections.size(), 3u);
    EXPECT_EQ(p.resolved.face.layout.sections[2].items.size(), 2u);
    ASSERT_EQ(p.resolve(p.request("Keys", all, {{p.id(p.reverb), "mix"}})), "");
    EXPECT_TRUE(p.resolved.rows.empty());
    EXPECT_EQ(synth::describeQuickControls(p.resolved), "These controls are already on the front of Keys.");
}

TEST(QuickControls, AQuickRowTheUserArrangedIsLeftAlone) {
    ProjectQC p;
    auto quick = sectionQC("quick-controls", p.uuid(p.filter), "resonance");
    std::get<synth::CardParamItem>(quick.items[0]).at = juce::Point<int>(0, 0);
    p.group("Keys", {p.osc, p.filter, p.reverb}, synth::MacroFaceRef(faceQC({quick})));
    ASSERT_EQ(p.resolve(p.request("Keys", {p.osc, p.filter, p.reverb}, {{p.id(p.filter), "cutoff"}})), "");
    ASSERT_EQ(p.resolved.face.layout.sections.size(), 2u);
    EXPECT_TRUE(p.resolved.face.layout.sections[0] == quick);
    EXPECT_EQ(p.resolved.face.layout.sections[1].id, "quick-controls-2");
}

TEST(QuickControls, TheWordsOnTheCard) {
    synth::ResolvedQuickControls resolved;
    resolved.sound = "Warm Keys";
    resolved.rows.resize(4);
    EXPECT_EQ(synth::describeQuickControls(resolved),
              "Puts 4 knobs on the front of Warm Keys. The sound stays the same.");
    EXPECT_EQ(synth::introduceQuickControls(resolved), "I picked the four controls that shape Warm Keys the most.");
    resolved.rows.resize(3);
    resolved.sound = "Pluck";
    resolved.note = "I found no useful fourth one.";
    EXPECT_EQ(synth::describeQuickControls(resolved),
              "Puts 3 knobs on the front of Pluck. I found no useful fourth one. The sound stays the same.");
    resolved.rows.resize(1);
    resolved.note = {};
    resolved.userNamedThem = true;
    EXPECT_EQ(synth::describeQuickControls(resolved), "Puts 1 knob on the front of Pluck. The sound stays the same.");
    EXPECT_EQ(synth::introduceQuickControls(resolved), "Here is the control you asked for.");
}

TEST(QuickControls, ARenamedControlSaysItsOwnNameAndTheNoteOnlyShowsForTooFew) {
    ProjectQC p;
    auto request = p.request("Keys", {p.osc, p.filter, p.reverb}, {{p.id(p.reverb), "mix"}});
    request.controls[0].label = "Space";
    request.note = "Only one fits.";
    ASSERT_EQ(p.resolve(request), "");
    EXPECT_EQ(p.resolved.rows[0].control, "Space");
    EXPECT_EQ(p.resolved.rows[0].source, "from Reverb, its Mix");
    EXPECT_EQ(p.resolved.note, "Only one fits.");
    request.count = 1;
    ASSERT_EQ(p.resolve(request), "");
    EXPECT_EQ(p.resolved.note, "");
}
