// A macro with snapshots that is copied, saved as a snippet or pasted into another project: the copy's map moves the
// copy's own modules and never the original's.
#include "../../UniqueTempDir.h"
#include "MacroSnapshotTestRig.h"
#include "SnippetManager.h"
#include <algorithm>
#include <map>

using namespace snapshot_test;

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

std::vector<NodeID> idsOf(MacroRig& rig, const std::vector<const char*>& uuids) {
    std::vector<NodeID> ids;
    for (const auto* uuid : uuids)
        ids.push_back(rig.node(uuid)->nodeID);
    return ids;
}

int hiddenNodes(MacroRig& rig) {
    int n = 0;
    for (const auto* node : rig.graph().getNodes())
        n += synth::isMacroSnapshotsNode(node->getProcessor()) ? 1 : 0;
    return n;
}

struct Pasted {
    std::vector<NodeID> added;
    std::vector<synth::Macro> macros;
};

Pasted paste(MacroRig& rig, const juce::var& payload) {
    Pasted out;
    EXPECT_TRUE(rig.edit([&] {
        out.added = synth::SnippetManager::insertSnippet(payload, rig.graph(), {900, 200}, true, &out.macros);
        for (const auto& macro : out.macros)
            rig.macros.add(macro);
    }));
    return out;
}

juce::RangedAudioParameter& param(MacroRig& rig, const std::vector<NodeID>& among, ModuleType type, const char* id) {
    for (const auto nodeId : among)
        if (auto* module = dynamic_cast<ModuleBase*>(rig.graph().getNodeForId(nodeId)->getProcessor()))
            if (module->getModuleType() == type)
                return *findParameterByID(module, id);
    ADD_FAILURE() << "no such module among the copies";
    return rig.knob("filter", "cutoff");
}

} // namespace

TEST(MacroSnapshotCopyTest, APastedMacrosRingMovesOnlyItsOwnModules) {
    MacroRig rig;
    rig.saveTwo();
    rig.modulate();
    const auto payload = synth::SnippetManager::extractSnippet(rig.graph(), idsOf(rig, {"filter", "dist", "lfo"}),
                                                               "Clipboard", true, rig.macros);
    EXPECT_EQ(synth::SnippetManager::getModuleCount(payload), 3) << "the hidden node is no module";
    for (const auto* uuid : {"\"filter\"", "\"dist\""})
        EXPECT_FALSE(juce::JSON::toString(payload).contains(uuid)) << "the copy names an original";
    const auto before = rig.saved();
    const auto first = paste(rig, payload), second = paste(rig, payload);
    ASSERT_EQ(first.macros.size(), 1u);
    EXPECT_EQ(hiddenNodes(rig), 3);
    for (const auto* copy : {&first, &second}) {
        const auto id = copy->macros[0].id;
        ASSERT_NE(rig.mapNode(id), nullptr);
        ASSERT_EQ(rig.map(id).list().size(), 2u);
        EXPECT_EQ(rig.map(id).macro()->members().size(), 2u);
        EXPECT_EQ(rig.map(id).list()[0].members.size(), 2u);
        for (const auto& [uuid, values] : rig.map(id).list()[0].members)
            EXPECT_TRUE(rig.macros.find(id)->hasMember(uuid));
        EXPECT_FALSE(rig.mapNode(id)->properties.contains("x"));
        const auto cables = rig.graph().getConnections();
        EXPECT_EQ(std::count_if(cables.begin(), cables.end(),
                                [&](const auto& c) { return c.destination.nodeID == rig.mapNode(id)->nodeID; }),
                  1)
            << "the copied LFO moves the copy's ring";
    }

    // Three rings in three places; no module follows another macro's.
    rig.edit([&] {
        for (auto* node : rig.graph().getNodes()) // still the LFOs, so that each ring is where it is put
            if (auto* amount = findParameterByID(node->getProcessor(), "amount"))
                amount->setValueNotifyingHost(0.5f);
        rig.ring().setValueNotifyingHost(0.0f);
        rig.ring("snapX", first.macros[0].id).setValueNotifyingHost(1.0f);
        rig.ring("snapX", second.macros[0].id).setValueNotifyingHost(0.0f);
    });
    for (const float x : {1.0f, 0.0f}) {
        rig.ring("snapX", first.macros[0].id).setValueNotifyingHost(x);
        rig.driver->renderBlocks(200);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), 0.0f, 1e-4f);
        EXPECT_NEAR(param(rig, first.added, ModuleType::Distortion, "mix").getValue(), x, 1e-4f);
        EXPECT_EQ(param(rig, first.added, ModuleType::Filter, "cutoff").getValue() > 0.85f, x > 0.5f);
        EXPECT_NEAR(param(rig, second.added, ModuleType::Distortion, "mix").getValue(), 0.0f, 1e-4f);
    }
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(rig.step(false));
    EXPECT_EQ(rig.saved(), before) << "undoing both pastes leaves nothing of them";
}

TEST(MacroSnapshotCopyTest, WhatIsCopiedWithoutItsMacroTakesNoMap) {
    MacroRig rig;
    rig.saveTwo();
    const auto alone =
        synth::SnippetManager::extractSnippet(rig.graph(), idsOf(rig, {"filter"}), "Clipboard", true, rig.macros);
    EXPECT_FALSE(juce::JSON::toString(alone).contains("Macro Snapshots"));
    paste(rig, alone);
    EXPECT_EQ(hiddenNodes(rig), 1);

    // A caller that takes no macros gets the modules and no map without an owner.
    const auto whole = synth::SnippetManager::extractSnippet(rig.graph(), idsOf(rig, {"filter", "dist"}), "Clipboard",
                                                             true, rig.macros);
    const auto added = synth::SnippetManager::insertSnippet(whole, rig.graph(), {}, true);
    EXPECT_EQ(added.size(), 2u);
    EXPECT_EQ(hiddenNodes(rig), 1);
}

TEST(MacroSnapshotCopyTest, ASnippetFileBringsTheMapToAnotherProject) {
    const auto dir = synth::test::makeUniqueTempDir("macro-snapshots");
    {
        MacroRig rig;
        rig.saveTwo();
        rig.edit([&] { rig.map().setKeptOut({"dist/drive"}); });
        const auto snippet = synth::SnippetManager::extractSnippet(rig.graph(), idsOf(rig, {"filter", "dist"}), "Pair",
                                                                   true, rig.macros);
        ASSERT_TRUE(synth::SnippetManager::saveSnippet(dir, "Pair", snippet));
    }
    MacroRig other;
    const auto pasted =
        paste(other, synth::SnippetManager::loadSnippet(synth::SnippetManager::fileForName(dir, "Pair")));
    ASSERT_EQ(pasted.macros.size(), 1u);
    const auto id = pasted.macros[0].id;
    ASSERT_NE(other.mapNode(id), nullptr);
    EXPECT_EQ(other.map(id).list()[1].name, "Open");
    EXPECT_EQ(other.map(id).keptOut().size(), 1);
    other.ring("snapX", id).setValueNotifyingHost(1.0f);
    other.driver->renderBlocks(200);
    EXPECT_NEAR(param(other, pasted.added, ModuleType::Distortion, "mix").getValue(), 1.0f, 1e-4f);
    EXPECT_NEAR(other.knob("dist", "mix").getValue(), 0.0f, 1e-4f) << "a module of the project already here";
    dir.deleteRecursively();
}

// The inner map's Snap X is what the outer map moves, so both have to be renamed together.
TEST(MacroSnapshotCopyTest, ACopiedMacroInAMacroKeepsBothMaps) {
    MacroRig rig(macroPatch(), {"dist"});
    rig.group("inner", {"filter"}, "macro");
    rig.save("In 1", 0.0f, "inner");
    rig.turn("filter", "cutoff", 0.9f);
    rig.save("In 2", 1.0f, "inner");
    rig.ring("snapX", "inner").setValueNotifyingHost(0.0f);
    rig.save("Out 1", 0.0f);
    rig.ring("snapX", "inner").setValueNotifyingHost(1.0f);
    rig.save("Out 2", 1.0f);
    const auto payload = synth::SnippetManager::extractSnippet(rig.graph(), idsOf(rig, {"filter", "dist"}), "Clipboard",
                                                               true, rig.macros);
    const auto pasted = paste(rig, payload);
    ASSERT_EQ(pasted.macros.size(), 2u);
    EXPECT_EQ(hiddenNodes(rig), 4);
    juce::String outer, inner;
    for (const auto& macro : pasted.macros)
        (rig.macros.find(macro.id)->parentId.isEmpty() ? outer : inner) = macro.id;
    ASSERT_NE(rig.mapNode(outer), nullptr);
    ASSERT_NE(rig.mapNode(inner), nullptr);
    rig.ring().setValueNotifyingHost(0.0f);
    rig.ring("snapX", outer).setValueNotifyingHost(1.0f);
    rig.driver->renderBlocks(400);
    EXPECT_NEAR(rig.ring("snapX", inner).getValue(), 1.0f, 1e-4f);
    EXPECT_NEAR(param(rig, pasted.added, ModuleType::Filter, "cutoff").getValue(), 0.9f, 1e-3f);
    EXPECT_LT(rig.knob("filter", "cutoff").getValue(), 0.85f);
}
