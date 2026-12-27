// ProjectSoundsTests.cpp
//
// The "sounds" an edit request lists (Source/AI/ProjectSounds.h, docs/ai/quick-controls.md#what-the-request-sends):
// what counts as one sound, which is selected, and the limits the server answers 400 past.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/ProjectSounds.h"
#include "MacroFace.h"
#include "MacroSet.h"
#include <gtest/gtest.h>

namespace {

using NodePS = juce::AudioProcessorGraph::Node::Ptr;

struct ProjectPS {
    juce::AudioProcessorGraph graph;
    synth::MacroSet macros;

    ProjectPS() { graph.setPlayConfigDetails(2, 2, 44100.0, 512); }

    NodePS add(const juce::String& type) {
        auto node = graph.addNode(synth::AIStateMapper::createModule(type));
        synth::AIStateMapper::ensureNodeUuid(node.get());
        return node;
    }
    void connect(const NodePS& from, const NodePS& to) {
        ASSERT_TRUE(graph.addConnection({{from->nodeID, 0}, {to->nodeID, 0}}));
    }
    juce::String group(const juce::String& name, const std::vector<NodePS>& nodes, const juce::String& parent = {}) {
        synth::Macro macro;
        macro.name = name;
        macro.parentId = parent;
        for (const auto& node : nodes)
            macro.members.push_back(node->properties["uuid"].toString());
        return macros.add(macro);
    }
    std::vector<synth::ProjectSound> list(const std::vector<NodePS>& selected = {}, const juce::String& request = {}) {
        std::vector<juce::AudioProcessorGraph::NodeID> ids;
        for (const auto& node : selected)
            ids.push_back(node->nodeID);
        return synth::listProjectSounds(graph, macros, ids, request);
    }
};

const synth::ProjectSound* findPS(const std::vector<synth::ProjectSound>& sounds, const juce::String& name) {
    for (const auto& sound : sounds)
        if (sound.name == name)
            return &sound;
    return nullptr;
}

std::vector<juce::uint32> idsPS(const std::vector<NodePS>& nodes) {
    std::vector<juce::uint32> ids;
    for (const auto& node : nodes)
        ids.push_back(node->nodeID.uid);
    return ids;
}

} // namespace

TEST(ProjectSounds, MacrosAndConnectedLooseModulesAreSounds) {
    ProjectPS p;
    const auto osc = p.add("Oscillator"), filter = p.add("Filter"), out = p.add("Audio Output");
    const auto kick = p.add("Oscillator"), snare = p.add("Noise");
    p.add("Reverb"); // no cable: it plays nothing
    p.connect(osc, filter);
    p.connect(filter, out);
    p.group("Drums", {kick, snare});
    const auto sounds = p.list();
    ASSERT_EQ(sounds.size(), 2u);
    ASSERT_NE(findPS(sounds, "Drums"), nullptr);
    EXPECT_EQ(findPS(sounds, "Drums")->nodes, idsPS({kick, snare}));
    ASSERT_NE(findPS(sounds, "Oscillator sound"), nullptr);
    EXPECT_EQ(findPS(sounds, "Oscillator sound")->nodes, idsPS({osc, filter})) << "never the output";
}

TEST(ProjectSounds, TheSelectionMarksItsSound) {
    ProjectPS p;
    const auto osc = p.add("Oscillator"), filter = p.add("Filter"), reverb = p.add("Reverb"), lone = p.add("LFO");
    p.connect(osc, filter);
    p.connect(filter, reverb);
    const auto one = p.list({filter});
    ASSERT_EQ(one.size(), 1u);
    EXPECT_TRUE(one[0].selected);
    EXPECT_EQ(one[0].nodes.size(), 3u) << "one module stands for all it plays with";
    EXPECT_EQ(p.list({osc, filter})[0].nodes, idsPS({osc, filter})) << "several are the sound themselves";
    const auto alone = p.list({lone});
    ASSERT_NE(findPS(alone, "LFO"), nullptr) << "a module with no cable counts once it is pointed at";
    EXPECT_TRUE(findPS(alone, "LFO")->selected);
}

TEST(ProjectSounds, ANestedMacroIsListedOnlyWhenPointedAt) {
    ProjectPS p;
    const auto osc = p.add("Oscillator"), filter = p.add("Filter");
    const auto outer = p.group("Lead", {osc});
    p.group("Tone", {filter}, outer);
    ASSERT_EQ(p.list().size(), 1u);
    EXPECT_EQ(p.list()[0].nodes, idsPS({osc, filter}));
    const auto selected = p.list({filter});
    ASSERT_NE(findPS(selected, "Tone"), nullptr);
    EXPECT_TRUE(findPS(selected, "Tone")->selected);
    EXPECT_NE(findPS(p.list({}, "4 knobs for tone please"), "Tone"), nullptr);
}

TEST(ProjectSounds, HiddenAmountsAreWalkedThroughAndNeverListed) {
    ProjectPS p;
    const auto lfo = p.add("LFO"), amount = p.add("Attenuverter"), filter = p.add("Filter");
    p.connect(lfo, amount);
    p.connect(amount, filter);
    const auto sounds = p.list();
    ASSERT_EQ(sounds.size(), 1u);
    EXPECT_EQ(sounds[0].nodes, idsPS({lfo, filter}));
}

TEST(ProjectSounds, NamesAreUniqueAndWithinTheLimit) {
    ProjectPS p;
    const auto longName = juce::String::repeatedString("n", 200);
    p.group("Bass", {p.add("Oscillator")});
    p.group("bass", {p.add("Oscillator")});
    p.group(longName, {p.add("Oscillator")});
    p.group(longName, {p.add("Oscillator")});
    p.group("  ", {p.add("Oscillator")});
    const auto sounds = p.list();
    ASSERT_EQ(sounds.size(), 5u);
    std::set<juce::String> names;
    for (const auto& sound : sounds) {
        EXPECT_GE(sound.name.trim().length(), 1);
        EXPECT_LE(sound.name.length(), synth::ProjectSound::kMaxName);
        EXPECT_TRUE(names.insert(sound.name.toLowerCase()).second) << sound.name;
    }
    EXPECT_EQ(sounds[1].name, "bass 2");
}

TEST(ProjectSounds, MoreThanTheLimitKeepsWhatTheRequestIsAbout) {
    ProjectPS p;
    std::vector<NodePS> nodes;
    for (int i = 0; i < 70; ++i) {
        nodes.push_back(p.add("Oscillator"));
        p.group("Part" + juce::String(i), {nodes.back()});
    }
    const auto sounds = p.list({nodes[68]}, "knobs for Part69");
    EXPECT_EQ(sounds.size(), (size_t)synth::ProjectSound::kMaxSounds);
    EXPECT_NE(findPS(sounds, "Part68"), nullptr) << "selected";
    EXPECT_NE(findPS(sounds, "Part69"), nullptr) << "named";
    EXPECT_NE(findPS(sounds, "Part0"), nullptr);
    EXPECT_EQ(findPS(sounds, "Part67"), nullptr);
}

TEST(ProjectSounds, ASoundWithTooManyModulesIsLeftOut) {
    ProjectPS p;
    std::vector<NodePS> nodes;
    for (int i = 0; i < synth::ProjectSound::kMaxNodes + 1; ++i)
        nodes.push_back(p.add("VCA"));
    p.group("Huge", nodes);
    EXPECT_TRUE(p.list().empty());
}

TEST(ProjectSounds, TheRequestValueCarriesTheFrontWithinItsLimit) {
    ProjectPS p;
    const auto filter = p.add("Filter");
    synth::MacroFace face;
    face.layout.version = synth::CardLayout::kCurrentVersion;
    synth::CardSection section;
    for (int i = 0; i < synth::ProjectSound::kMaxFront + 4; ++i) {
        synth::CardParamItem item;
        item.paramId = i == 0 ? "cutoff" : "p" + juce::String(i);
        item.node = filter->properties["uuid"].toString();
        section.items.emplace_back(item);
    }
    face.layout.sections.push_back(section);
    const auto id = p.group("Tone", {filter});
    p.macros.setFace(id, synth::MacroFaceRef(face));
    const auto value = synth::projectSoundsToVar(p.list({filter}), p.graph, p.macros);
    ASSERT_EQ(value.size(), 1);
    EXPECT_EQ(value[0]["name"].toString(), "Tone");
    EXPECT_TRUE((bool)value[0]["selected"]);
    EXPECT_EQ(value[0]["front"].size(), synth::ProjectSound::kMaxFront);
    EXPECT_EQ((int)value[0]["front"][0]["node"], (int)filter->nodeID.uid);
    EXPECT_EQ(value[0]["front"][0]["param"].toString(), "cutoff");
}

TEST(ProjectSounds, ANameCountsAsWholeWordsOnly) {
    EXPECT_TRUE(synth::requestNamesSound("knobs for the BASS, please", "Bass"));
    EXPECT_FALSE(synth::requestNamesSound("knobs for the bassoon", "Bass"));
    EXPECT_TRUE(synth::requestNamesSound("bassoon and bass", "Bass"));
    EXPECT_FALSE(synth::withoutSoundName("4 knobs for Bass song", "Bass song").containsIgnoreCase("song"));
}
