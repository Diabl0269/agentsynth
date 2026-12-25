#include "AudioEngine/AudioEngine.h"
#include "Modules/ADSRModule.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroInletModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModMatrixComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

class ModMatrixTest : public ::testing::Test {
protected:
    void SetUp() override { engine.initialise(); }

    AudioEngine engine;
};

TEST_F(ModMatrixTest, AddModRoutingWorks) {
    auto& graph = engine.getGraph();

    // Clear graph to have a clean state
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1); // 1 = Cutoff

    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);
    EXPECT_EQ(routings[0].sourceNodeID, lfoNode->nodeID);
    EXPECT_EQ(routings[0].destNodeID, filterNode->nodeID);
    EXPECT_EQ(routings[0].destChannelIndex, 1);
}

TEST_F(ModMatrixTest, RemoveModRoutingWorks) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    engine.removeModRouting(routings[0].attenuverterNodeID);
    EXPECT_EQ(engine.getActiveModRoutings().size(), 0);
}

TEST_F(ModMatrixTest, MetadataPopulation) {
    OscillatorModule osc;
    auto targets = osc.getModulationTargets();

    bool foundPitch = false;
    for (const auto& t : targets) {
        if (t.name == "Pitch")
            foundPitch = true;
    }
    EXPECT_TRUE(foundPitch);
}
TEST_F(ModMatrixTest, SidechainModulationWorks) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto envNode = graph.addNode(std::make_unique<ADSRModule>("Env"));
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    // 1. Primary Routing: LFO -> Attenuverter A -> Filter Cutoff
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);
    auto attenuverterA = routings[0].attenuverterNodeID;

    // 2. Sidechain Routing: Env -> Attenuverter B -> Attenuverter A (Amount)
    engine.addModRouting(envNode->nodeID, 0, attenuverterA, 1); // 1 = Amount target
    routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 2);

    // Verify connections
    bool foundSidechain = false;
    for (const auto& r : routings) {
        if (r.destNodeID == attenuverterA && r.destChannelIndex == 1) {
            foundSidechain = true;
            EXPECT_EQ(r.sourceNodeID, envNode->nodeID);
        }
    }
    EXPECT_TRUE(foundSidechain);

    // 3. Process verification (Mock)
    // We could push samples through the graph here, but a connectivity test
    // already proves the Matrix is doing its job. The rest is internal to AttenuverterModule.
}

TEST_F(ModMatrixTest, BypassModRoutingWorks) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);
    auto attNodeID = routings[0].attenuverterNodeID;

    EXPECT_FALSE(engine.isModBypassed(attNodeID));

    engine.toggleModBypass(attNodeID);
    EXPECT_TRUE(engine.isModBypassed(attNodeID));

    routings = engine.getActiveModRoutings();
    EXPECT_TRUE(routings[0].isBypassed);

    engine.toggleModBypass(attNodeID);
    EXPECT_FALSE(engine.isModBypassed(attNodeID));
}

TEST_F(ModMatrixTest, UpdateModuleNamesAssignsUniqueNames) {
    auto& graph = engine.getGraph();
    graph.clear();

    // Add multiple modules of the same type
    auto lfo1Node = graph.addNode(std::make_unique<LFOModule>());
    auto lfo2Node = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfo1Node, nullptr);
    ASSERT_NE(lfo2Node, nullptr);
    ASSERT_NE(filterNode, nullptr);

    // Update module names to assign counters
    engine.updateModuleNames();

    // Verify that LFO modules have been renamed with indices
    auto lfo1 = dynamic_cast<LFOModule*>(lfo1Node->getProcessor());
    auto lfo2 = dynamic_cast<LFOModule*>(lfo2Node->getProcessor());
    auto filter = dynamic_cast<FilterModule*>(filterNode->getProcessor());

    ASSERT_NE(lfo1, nullptr);
    ASSERT_NE(lfo2, nullptr);
    ASSERT_NE(filter, nullptr);

    juce::String lfo1Name = lfo1->getName();
    juce::String lfo2Name = lfo2->getName();
    juce::String filterName = filter->getName();

    // Check that names contain the base type and a number
    EXPECT_TRUE(lfo1Name.contains("LFO"));
    EXPECT_TRUE(lfo2Name.contains("LFO"));
    EXPECT_TRUE(filterName.contains("Filter"));

    // They should have different numbers
    EXPECT_NE(lfo1Name, lfo2Name);
}

TEST_F(ModMatrixTest, UpdateModuleNamesStripsExistingNumbers) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto oscNode = graph.addNode(std::make_unique<OscillatorModule>());
    ASSERT_NE(oscNode, nullptr);

    auto osc = dynamic_cast<OscillatorModule*>(oscNode->getProcessor());
    ASSERT_NE(osc, nullptr);

    // Manually set a name with a number
    osc->setModuleName("Oscillator 5");

    // Call updateModuleNames: the stray digit is stripped, but with no sibling of the same base
    // type left to disambiguate against, it is NOT replaced by a fresh "1" — a lone
    // instance carries no number at all.
    engine.updateModuleNames();

    juce::String newName = osc->getName();
    EXPECT_EQ(newName, "Oscillator");
}

TEST_F(ModMatrixTest, UpdateModuleNamesOnlyNumbersWhenThereIsMoreThanOneOfAType) {
    // AudioEngine::updateModuleNames() runs incidentally on graph changes that never added
    // or removed a module the user thinks of as such (e.g. a macro's own inlet/outlet port
    // splice), so a lone module must never pick up a spurious "1" just because that pass happened
    // to run. A second instance of the SAME base type still earns real disambiguating numbers.
    auto& graph = engine.getGraph();
    graph.clear();

    auto oscNode = graph.addNode(std::make_unique<OscillatorModule>());
    ASSERT_NE(oscNode, nullptr);
    engine.updateModuleNames();
    EXPECT_EQ(oscNode->getProcessor()->getName(), "Oscillator") << "the only Oscillator needs no number";

    auto secondOscNode = graph.addNode(std::make_unique<OscillatorModule>());
    ASSERT_NE(secondOscNode, nullptr);
    engine.updateModuleNames();
    EXPECT_EQ(oscNode->getProcessor()->getName(), "Oscillator 1") << "a sibling arrived — now both number";
    EXPECT_EQ(secondOscNode->getProcessor()->getName(), "Oscillator 2");

    graph.removeNode(secondOscNode->nodeID);
    engine.updateModuleNames();
    EXPECT_EQ(oscNode->getProcessor()->getName(), "Oscillator") << "back to being the only one — bare again";
}

TEST_F(ModMatrixTest, UpdateModuleNamesHandlesAttenuvertersAsModSlots) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    // Add a routing, which creates an Attenuverter module
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);

    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    auto attNodeID = routings[0].attenuverterNodeID;
    auto* attNode = graph.getNodeForId(attNodeID);
    ASSERT_NE(attNode, nullptr);

    auto att = dynamic_cast<AttenuverterModule*>(attNode->getProcessor());
    ASSERT_NE(att, nullptr);

    // Update module names
    engine.updateModuleNames();

    juce::String attName = att->getName();
    // Attenuverter modules should be renamed to "Mod Slot"
    EXPECT_TRUE(attName.contains("Mod Slot"));
}

TEST_F(ModMatrixTest, AddEmptyModRoutingCreatesAttenuverter) {
    auto& graph = engine.getGraph();
    graph.clear();

    EXPECT_EQ(engine.getActiveModRoutings().size(), 0);

    engine.addEmptyModRouting();

    // Should have created an Attenuverter node with no connections
    auto routings = engine.getActiveModRoutings();
    EXPECT_EQ(routings.size(), 1);
    // Empty routing should have null/zero node IDs for source and dest
    EXPECT_EQ(routings[0].sourceNodeID, juce::AudioProcessorGraph::NodeID());
    EXPECT_EQ(routings[0].destNodeID, juce::AudioProcessorGraph::NodeID());
}

TEST_F(ModMatrixTest, GetActiveModRoutingsWithMultipleRoutings) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    auto vcaNode = graph.addNode(std::make_unique<VCAModule>());
    auto oscNode = graph.addNode(std::make_unique<OscillatorModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);
    ASSERT_NE(vcaNode, nullptr);
    ASSERT_NE(oscNode, nullptr);

    // Add multiple routings (using valid channel indices for each module)
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    engine.addModRouting(oscNode->nodeID, 0, vcaNode->nodeID, 1);
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 2);

    auto routings = engine.getActiveModRoutings();

    // Should have 3 active routings
    ASSERT_EQ(routings.size(), 3);

    // Verify all routings are present
    bool foundLfoToFilterCutoff = false;
    bool foundOscToVca = false;
    bool foundLfoToFilterRes = false;

    for (const auto& routing : routings) {
        if (routing.sourceNodeID == lfoNode->nodeID && routing.destNodeID == filterNode->nodeID &&
            routing.destChannelIndex == 1) {
            foundLfoToFilterCutoff = true;
        }
        if (routing.sourceNodeID == oscNode->nodeID && routing.destNodeID == vcaNode->nodeID &&
            routing.destChannelIndex == 1) {
            foundOscToVca = true;
        }
        if (routing.sourceNodeID == lfoNode->nodeID && routing.destNodeID == filterNode->nodeID &&
            routing.destChannelIndex == 2) {
            foundLfoToFilterRes = true;
        }
    }

    EXPECT_TRUE(foundLfoToFilterCutoff);
    EXPECT_TRUE(foundOscToVca);
    EXPECT_TRUE(foundLfoToFilterRes);
}

TEST_F(ModMatrixTest, RemoveModRoutingWithNonExistentID) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    // Try to remove a routing with a non-existent ID
    // Create a fake ID that doesn't exist
    juce::AudioProcessorGraph::NodeID fakeID(9999);
    engine.removeModRouting(fakeID);

    // Original routing should still be there
    routings = engine.getActiveModRoutings();
    EXPECT_EQ(routings.size(), 1);
}

TEST_F(ModMatrixTest, IsModBypassedWithNonExistentID) {
    auto& graph = engine.getGraph();
    graph.clear();

    // Query bypass state for a node that doesn't exist
    juce::AudioProcessorGraph::NodeID fakeID(9999);
    bool bypassed = engine.isModBypassed(fakeID);

    // Should return false (default state) for non-existent node
    EXPECT_FALSE(bypassed);
}

TEST_F(ModMatrixTest, ToggleModBypassWithNonExistentID) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    // Try to toggle bypass on a non-existent node (should not crash)
    juce::AudioProcessorGraph::NodeID fakeID(9999);
    engine.toggleModBypass(fakeID);

    // Original routing should still have bypass state unchanged
    routings = engine.getActiveModRoutings();
    EXPECT_FALSE(routings[0].isBypassed);
}

TEST_F(ModMatrixTest, AttenuverterAmountParameterIsAtIndex1) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);

    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    auto attNodeID = routings[0].attenuverterNodeID;
    auto* attNode = graph.getNodeForId(attNodeID);
    ASSERT_NE(attNode, nullptr);

    auto* attProcessor = attNode->getProcessor();
    ASSERT_NE(attProcessor, nullptr);

    auto params = attProcessor->getParameters();
    ASSERT_GE(params.size(), 2);

    // Verify params[1] is AudioParameterFloat
    auto* amountParam = dynamic_cast<juce::AudioParameterFloat*>(params[1]);
    ASSERT_NE(amountParam, nullptr);

    // Verify parameter ID contains "amount"
    juce::String paramID = amountParam->getParameterID();
    EXPECT_TRUE(paramID.containsIgnoreCase("amount"));
}

TEST_F(ModMatrixTest, ModAmountDefaultIsOne) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);

    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    auto attNodeID = routings[0].attenuverterNodeID;
    auto* attNode = graph.getNodeForId(attNodeID);
    ASSERT_NE(attNode, nullptr);

    auto* attProcessor = attNode->getProcessor();
    ASSERT_NE(attProcessor, nullptr);

    auto params = attProcessor->getParameters();
    ASSERT_GE(params.size(), 2);

    auto* amountParam = dynamic_cast<juce::AudioParameterFloat*>(params[1]);
    ASSERT_NE(amountParam, nullptr);

    // Default amount should be 1.0
    EXPECT_FLOAT_EQ(amountParam->get(), 1.0f);
}

TEST_F(ModMatrixTest, AmountParameterRoundTrip) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);

    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    auto attNodeID = routings[0].attenuverterNodeID;
    auto* attNode = graph.getNodeForId(attNodeID);
    ASSERT_NE(attNode, nullptr);

    auto* attProcessor = attNode->getProcessor();
    ASSERT_NE(attProcessor, nullptr);

    auto params = attProcessor->getParameters();
    ASSERT_GE(params.size(), 2);

    auto* amountParam = dynamic_cast<juce::AudioParameterFloat*>(params[1]);
    ASSERT_NE(amountParam, nullptr);

    // Test various values
    float testValues[] = {-1.0f, 0.0f, 0.5f, 1.0f};

    for (float testValue : testValues) {
        amountParam->setValueNotifyingHost(amountParam->convertTo0to1(testValue));
        EXPECT_NEAR(amountParam->get(), testValue, 0.01f);
    }
}

TEST_F(ModMatrixTest, BypassParameterIsAtIndex0) {
    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());

    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);

    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 1);

    auto attNodeID = routings[0].attenuverterNodeID;
    auto* attNode = graph.getNodeForId(attNodeID);
    ASSERT_NE(attNode, nullptr);

    auto* attProcessor = attNode->getProcessor();
    ASSERT_NE(attProcessor, nullptr);

    auto params = attProcessor->getParameters();
    ASSERT_GE(params.size(), 1);

    // Verify params[0] is AudioParameterBool (inherited from ModuleBase)
    auto* bypassParam = dynamic_cast<juce::AudioParameterBool*>(params[0]);
    ASSERT_NE(bypassParam, nullptr);

    // Verify initial value is false
    EXPECT_FALSE(bypassParam->get());

    // Set to true and verify
    bypassParam->setValueNotifyingHost(1.0f);
    EXPECT_TRUE(bypassParam->get());

    // Set back to false and verify
    bypassParam->setValueNotifyingHost(0.0f);
    EXPECT_FALSE(bypassParam->get());
}

// ---------------------------------------------------------------------------
// ModMatrixComponent UI — zebra, hover, row height
// ---------------------------------------------------------------------------

TEST_F(ModMatrixTest, RowHeightIs48) {
    // kRowHeight is a static constexpr — verify it equals 48.
    EXPECT_EQ(ModMatrixComponent::kRowHeight, 48);
}

TEST_F(ModMatrixTest, ZebraAlternates) {
    // Even rows (0, 2, …) are NOT zebra; odd rows (1, 3, …) ARE zebra.
    EXPECT_FALSE(ModMatrixComponent::isZebraRow(0));
    EXPECT_TRUE(ModMatrixComponent::isZebraRow(1));
    EXPECT_FALSE(ModMatrixComponent::isZebraRow(2));
    EXPECT_TRUE(ModMatrixComponent::isZebraRow(3));
    EXPECT_FALSE(ModMatrixComponent::isZebraRow(100));
    EXPECT_TRUE(ModMatrixComponent::isZebraRow(101));
}

TEST_F(ModMatrixTest, HoverStateUpdates) {
    ModMatrixComponent matrix(engine);

    // Default: no row hovered.
    EXPECT_EQ(matrix.getHoveredRow(), -1);

    // Setting a row index stores it.
    matrix.setHoveredRow(2);
    EXPECT_EQ(matrix.getHoveredRow(), 2);

    // Setting the same value is a no-op (no crash).
    matrix.setHoveredRow(2);
    EXPECT_EQ(matrix.getHoveredRow(), 2);

    // Clearing hover (mouseExit equivalent) resets to -1.
    matrix.setHoveredRow(-1);
    EXPECT_EQ(matrix.getHoveredRow(), -1);
}

TEST_F(ModMatrixTest, ModMatrixComponentPaintSmokeTest) {
    // Construct a component with a couple of routings and exercise updateRowsFromGraph
    // to confirm no crash during the layout pass (kRowHeight applied).
    ModMatrixComponent matrix(engine);

    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 2);

    // setBounds triggers resized() which applies kRowHeight layout.
    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    // Verify hover state is still clean after update.
    EXPECT_EQ(matrix.getHoveredRow(), -1);
}

TEST_F(ModMatrixTest, RowErasedAfterRoutingRemovedDoesNotTouchFreedProcessor) {
    // Regression (heap-use-after-free): removeModRouting() removes the attenuverter node, then the
    // next updateRowsFromGraph() erases the corresponding ModRow. ~ModRow resets its
    // Slider/ButtonParameterAttachments, and juce::ParameterAttachment's destructor unconditionally
    // calls parameter.removeListener() on the reference it captured at construction — so the
    // attenuverter's processor must still be alive at that point. ModRow retains the node
    // (Node::Ptr) to guarantee that.
    //
    // Without the fix this reads freed memory. That is invisible to a normal build, so this test
    // passes either way here — it exists as the trigger for the ASAN job, which aborts on it.
    ModMatrixComponent matrix(engine);

    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 2);

    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    // Drop both routings, freeing each attenuverter node from the graph...
    auto routings = engine.getActiveModRoutings();
    ASSERT_EQ(routings.size(), 2u);
    for (const auto& r : routings)
        engine.removeModRouting(r.attenuverterNodeID);

    // ...then let the matrix erase the now-orphaned rows. This is the destruction path that
    // previously touched a freed AudioProcessorParameter.
    EXPECT_NO_THROW(matrix.updateRowsFromGraph());

    EXPECT_TRUE(engine.getActiveModRoutings().empty());
    EXPECT_EQ(matrix.getHoveredRow(), -1);
}

TEST_F(ModMatrixTest, HoverResetsAfterRowRemoval) {
    // Regression: when a row is erased and remaining rows shift indices, hoveredRow_
    // must be cleared so the wrong (now-shifted) row is not painted as hovered.
    ModMatrixComponent matrix(engine);

    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 2);

    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    // Hover over row 1 (the second row).
    matrix.setHoveredRow(1);
    ASSERT_EQ(matrix.getHoveredRow(), 1);

    // Remove one of the routings so the row count drops from 2 to 1.
    auto routings = engine.getActiveModRoutings();
    ASSERT_GE(routings.size(), 1u);
    engine.removeModRouting(routings[0].attenuverterNodeID);

    // updateRowsFromGraph detects the removed row (componentsChanged = true) and
    // must reset hoveredRow_ to -1 before the layout pass.
    matrix.updateRowsFromGraph();

    EXPECT_EQ(matrix.getHoveredRow(), -1);
}

// ---------------------------------------------------------------------------
// Grouped-menu label bug: the closed combobox's text comes only from the matching leaf
// item's own text (JUCE never concatenates ancestor submenu titles into it), so the leaf
// text baked into the nested source/destination menus must be self-disambiguating.
// ---------------------------------------------------------------------------

TEST_F(ModMatrixTest, GroupedSourceLabelIncludesModuleName) {
    ModMatrixComponent matrix(engine);

    auto& graph = engine.getGraph();
    graph.clear();

    // Oscillator exposes many output channels, so channel 1 (0-based, "Out 2") lands in the
    // grouped menu's multi-output branch rather than the single-output shortcut.
    auto oscNode = graph.addNode(std::make_unique<OscillatorModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    ASSERT_NE(oscNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(oscNode->nodeID, 1, filterNode->nodeID, 1); // Out 2 -> Cutoff

    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    auto* osc = dynamic_cast<OscillatorModule*>(oscNode->getProcessor());
    ASSERT_NE(osc, nullptr);
    juce::String oscName = osc->getName();

    // Default menu mode is grouped (isSourceMenuFlat is false unless setFlatSourceMenu(true) is
    // called) — this is the exact bug scenario, not the already-correct flat branch.
    juce::String label = matrix.getRowSourceComboTextForTest(0);
    EXPECT_TRUE(label.contains(oscName)) << "label was: " << label;
    EXPECT_TRUE(label.contains("Out 2")) << "label was: " << label;
}

TEST_F(ModMatrixTest, GroupedDestinationLabelIncludesModuleName) {
    ModMatrixComponent matrix(engine);

    auto& graph = engine.getGraph();
    graph.clear();

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1); // LFO -> Filter Cutoff

    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    auto* filter = dynamic_cast<FilterModule*>(filterNode->getProcessor());
    ASSERT_NE(filter, nullptr);
    juce::String filterName = filter->getName();

    juce::String label = matrix.getRowDestComboTextForTest(0);
    EXPECT_TRUE(label.contains(filterName)) << "label was: " << label;
    EXPECT_TRUE(label.contains("Cutoff")) << "label was: " << label;
}

// Grouping a module that is the destination of a mod routing splices a MacroInletModule in as that routing's dest
// (docs/macros/auto-ports.md#a-modulation-cable-through-an-attenuverter). MacroInletModule declares no
// getModulationTargets() (a plain cable drop onto its jack must never auto-wrap into a new attenuverter --
// Tests/Macros/MacroPortFlow/MacroPortFlowCableDropTests.cpp), so the destination combo needs a way to still resolve
// and show something for a row landing there, instead of going blank/unselectable.
TEST_F(ModMatrixTest, DestinationLabelStillResolvesAfterGroupingSplicesAMacroPort) {
    auto& graph = engine.getGraph();
    graph.clear();

    GraphEditor editor(engine);
    editor.setSize(1600, 1200);

    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    auto otherNode = graph.addNode(std::make_unique<FilterModule>()); // second member, no crossing of its own
    ASSERT_NE(lfoNode, nullptr);
    ASSERT_NE(filterNode, nullptr);
    ASSERT_NE(otherNode, nullptr);

    lfoNode->properties.set("x", 100);
    lfoNode->properties.set("y", 100);
    filterNode->properties.set("x", 400);
    filterNode->properties.set("y", 100);
    otherNode->properties.set("x", 400);
    otherNode->properties.set("y", 300);
    editor.updateComponents();

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1); // LFO -> atten -> Filter Cutoff

    editor.setSelectedNodes({filterNode->nodeID, otherNode->nodeID});
    const auto macroId = editor.getMacroController().groupSelectionIntoMacro(true);
    ASSERT_FALSE(macroId.isEmpty());
    auto* macro = editor.getMacros().find(macroId);
    ASSERT_NE(macro, nullptr);
    ASSERT_EQ(macro->ports.size(), 1u) << "Filter's mod-routed crossing gets a port";

    // The mod routing's destination is now the spliced port, not Filter directly.
    auto active = engine.getActiveModRoutings();
    ASSERT_EQ(active.size(), 1u);
    auto* portNode = graph.getNodeForId(active[0].destNodeID);
    ASSERT_NE(portNode, nullptr);
    ASSERT_NE(dynamic_cast<MacroInletModule*>(portNode->getProcessor()), nullptr);

    ModMatrixComponent matrix(engine);
    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    juce::String label = matrix.getRowDestComboTextForTest(0);
    EXPECT_FALSE(label.isEmpty()) << "the destination combo must not go blank once the routing's "
                                     "destination is a spliced macro port";
    EXPECT_TRUE(label.contains("Macro In")) << "label was: " << label;
}

// A closed matrix is hidden almost all the time, and every rebuild is work per routing, so its 10 Hz tick and the
// graph-change refresh skip it; opening the matrix catches up at once.
TEST_F(ModMatrixTest, AClosedMatrixDoesNoWorkAndCatchesUpWhenItOpens) {
    ModMatrixComponent matrix(engine);
    matrix.setBounds(0, 0, 600, 400);
    matrix.setVisible(false);

    auto& graph = engine.getGraph();
    graph.clear();
    auto lfoNode = graph.addNode(std::make_unique<LFOModule>());
    auto filterNode = graph.addNode(std::make_unique<FilterModule>());
    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 1);

    matrix.timerCallback();
    matrix.updateRowsIfOpen();
    EXPECT_EQ(matrix.getNumRowsForTest(), 0) << "closed: no rows were built";

    matrix.setVisible(true);
    EXPECT_EQ(matrix.getNumRowsForTest(), 1) << "opening shows the routing added while closed";

    engine.addModRouting(lfoNode->nodeID, 0, filterNode->nodeID, 2);
    matrix.timerCallback();
    EXPECT_EQ(matrix.getNumRowsForTest(), 2) << "open: the tick keeps it current";
}

// The canvas starts with the matrix closed, so the idle path above applies from launch, not only after a first close.
TEST_F(ModMatrixTest, ACanvasStartsWithTheMatrixClosed) {
    GraphEditor editor(engine);
    EXPECT_FALSE(editor.isModMatrixVisible());
    EXPECT_FALSE(editor.getModMatrix().isVisible());
}

// Numbering same-type modules ("LFO 2") rides on the matrix tick; a closed matrix still does it.
TEST_F(ModMatrixTest, AClosedMatrixStillNumbersSameTypeModules) {
    ModMatrixComponent matrix(engine);
    matrix.setVisible(false);
    auto& graph = engine.getGraph();
    graph.clear();
    auto a = graph.addNode(std::make_unique<LFOModule>());
    auto b = graph.addNode(std::make_unique<LFOModule>());
    matrix.timerCallback();
    EXPECT_NE(a->getProcessor()->getName(), b->getProcessor()->getName());
}

// Regression test for FRO816: once the show/hide slide has landed the matrix sits at the canvas's right edge, and a
// canvas resize (a pane closing, a window drag) carries it along instead of leaving the old size behind.
TEST_F(ModMatrixTest, AMatrixThatFinishedSlidingOpenFollowsTheCanvasWhenItResizes) {
    GraphEditor editor(engine);
    editor.setSize(1000, 600);
    editor.toggleModMatrixVisibility();
    editor.completeModMatrixSlideForTest();
    ASSERT_EQ(editor.getModMatrix().getBounds(), juce::Rectangle<int>(400, 0, 600, 600));

    editor.setSize(1200, 900);

    EXPECT_EQ(editor.getModMatrix().getBounds(), juce::Rectangle<int>(600, 0, 600, 900));
}

// A resize while the slide is still running keeps the slide's own bounds and retargets where it lands.
TEST_F(ModMatrixTest, AResizeMidSlideRetargetsWhereTheMatrixLands) {
    GraphEditor editor(engine);
    editor.setSize(1000, 600);
    editor.toggleModMatrixVisibility();

    editor.setSize(1200, 900);
    editor.completeModMatrixSlideForTest();

    EXPECT_EQ(editor.getModMatrix().getBounds(), juce::Rectangle<int>(600, 0, 600, 900));
}

// A theme switch re-colours a row that already exists: the amount's number was left in the old theme's text colour,
// near-white on the light theme.
TEST_F(ModMatrixTest, ARowsAmountNumberFollowsAThemeSwitch) {
    engine.getGraph().clear();
    auto lfo = engine.getGraph().addNode(std::make_unique<LFOModule>());
    auto filter = engine.getGraph().addNode(std::make_unique<FilterModule>());
    engine.addModRouting(lfo->nodeID, 0, filter->nodeID, 1);

    synth::theme::AppLookAndFeel lnf;
    synth::theme::Theme theme;
    lnf.applyTheme(theme);
    ModMatrixComponent matrix(engine);
    matrix.setLookAndFeel(&lnf);
    matrix.setBounds(0, 0, 600, 400);
    matrix.updateRowsFromGraph();

    theme.colors.textPrimary = juce::Colour(0xff112233);
    lnf.applyTheme(theme);
    matrix.sendLookAndFeelChange();

    std::function<juce::Label*(juce::Component&)> findNumber = [&](juce::Component& c) -> juce::Label* {
        for (auto* child : c.getChildren()) {
            if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->getText() == "1.00")
                return label;
            if (auto* found = findNumber(*child))
                return found;
        }
        return nullptr;
    };
    auto* number = findNumber(matrix);
    ASSERT_NE(number, nullptr);
    EXPECT_EQ(number->findColour(juce::Label::textColourId), theme.colors.textPrimary);
    matrix.setLookAndFeel(nullptr);
}
