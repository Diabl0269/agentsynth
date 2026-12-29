// A module card is findable by a stable id and reports whether it is selected, through the StateSource seam.

#include "../Macros/MacroContainer/MacroContainerTestHelpers.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "Modules/ADSRModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/PolySequencerModule.h"
#include "TestMode/TestModeComponents.h"
#include "TestMode/TestModeInput.h"
#include "TestModeRig.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <gtest/gtest.h>

using namespace synth::testmode;

namespace {

struct CardRig : testmode_rig::Rig {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};

    CardRig() {
        undo.setGraphEditor(&editor);
        addAndMakeVisible(editor);
        editor.setBounds(0, 0, 1200, 800);
        setSize(1200, 800);
    }
};

} // namespace

TEST(TestModeCardState, CardsAreNamedByTitleAndSelectionIsReported) {
    CardRig rig;
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<LFOModule>(), 300, 200);
    const auto b = addModuleAt(rig.editor, rig.engine, std::make_unique<LFOModule>(), 700, 200);
    auto* cardA = findComponent(rig.editor, a);
    auto* cardB = findComponent(rig.editor, b);
    ASSERT_NE(cardA, nullptr);
    ASSERT_NE(cardB, nullptr);
    EXPECT_TRUE(cardA->getComponentID().startsWith("card:"));
    // The id is the card's title, which the app numbers per type ("LFO 1", "LFO 2"); this helper adds raw modules.
    EXPECT_EQ(cardA->getComponentID(), "card:" + cardA->getTitle());
    EXPECT_EQ(cardB->getComponentID(), "card:" + cardB->getTitle());

    EXPECT_FALSE(static_cast<bool>(describeState(*cardA)["selected"]));
    rig.editor.setSelectedNodes({a});
    const auto state = describeState(*cardA);
    EXPECT_TRUE(static_cast<bool>(state["selected"]));
    EXPECT_EQ(static_cast<int>(state["nodeId"]), static_cast<int>(a.uid));
    EXPECT_EQ(state["title"].toString(), cardA->cardTitle());
    EXPECT_TRUE(state["moduleType"].toString().isNotEmpty());
    EXPECT_FALSE(static_cast<bool>(describeState(*cardB)["selected"]));
}

TEST(TestModeCardState, ACardIsFoundByItsIdOnAWindow) {
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<OscillatorModule>(), 300, 200);
    auto* card = findComponent(rig.editor, a);
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(findComponent(card->getComponentID()).component, card);
}

TEST(TestModeCardState, ARealClickOnACardSelectsIt) {
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<ADSRModule>(), 300, 200);
    auto* card = findComponent(rig.editor, a);
    ASSERT_NE(card, nullptr);
    rig.editor.setSelectedNodes({});
    ASSERT_FALSE(static_cast<bool>(describeState(*card)["selected"]));

    juce::String error;
    ASSERT_TRUE(click(*card, {card->getWidth() / 2, ModuleComponent::kHeaderHeight / 2}, Button::left, 1,
                      juce::ModifierKeys(), error))
        << error;
    EXPECT_TRUE(static_cast<bool>(describeState(*card)["selected"]));
}

TEST(TestModeCardState, ACardNamesTheMacroItIsAMemberOf) {
    CardRig rig;
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<OscillatorModule>(), 300, 200);
    const auto b = addModuleAt(rig.editor, rig.engine, std::make_unique<FilterModule>(), 700, 200);
    const auto loose = addModuleAt(rig.editor, rig.engine, std::make_unique<LFOModule>(), 300, 700);
    rig.editor.setSelectedNodes({a, b});
    const auto macroId = rig.editor.getMacroController().groupSelectionIntoMacro();
    ASSERT_FALSE(macroId.isEmpty());
    rig.editor.getMacros().find(macroId)->name = "Lead";

    EXPECT_EQ(describeState(*findComponent(rig.editor, a))["macro"].toString(), "Lead");
    EXPECT_EQ(describeState(*findComponent(rig.editor, b))["macro"].toString(), "Lead");
    EXPECT_EQ(describeState(*findComponent(rig.editor, loose))["macro"].toString(), "");
}

TEST(TestModeCardState, AFoldedMacroCardIsFoundAndReportsItsNameAndMembers) {
    CardRig rig;
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<OscillatorModule>(), 300, 200);
    const auto b = addModuleAt(rig.editor, rig.engine, std::make_unique<FilterModule>(), 700, 200);
    rig.editor.setSelectedNodes({a, b});
    const auto macroId = rig.editor.getMacroController().groupSelectionIntoMacro();
    rig.editor.getMacros().find(macroId)->name = "Lead";
    rig.editor.getMacroController().setMacroCollapsed(macroId, true);

    auto* card = rig.editor.getMacroController().getMacroCardForTest(macroId);
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->getComponentID(), "macroCard");
    const auto state = describeState(*card);
    EXPECT_EQ(state["name"].toString(), "Lead");
    EXPECT_TRUE(static_cast<bool>(state["collapsed"]));
    EXPECT_EQ(static_cast<int>(state["members"]), 2);
}

TEST(TestModeCardState, ACardWithAVisualBufferReportsItsPeak) {
    CardRig rig;
    const auto eq = addModuleAt(rig.editor, rig.engine, synth::AIStateMapper::createModule("Parametric EQ"), 300, 200);
    const auto lfo = addModuleAt(rig.editor, rig.engine, std::make_unique<LFOModule>(), 700, 200);
    auto* eqCard = findComponent(rig.editor, eq);
    ASSERT_NE(eqCard, nullptr);
    auto* vb = dynamic_cast<ModuleBase*>(eqCard->getModule())->getVisualBuffer();
    ASSERT_NE(vb, nullptr);
    EXPECT_DOUBLE_EQ((double)describeState(*eqCard)["visualBufferPeak"], 0.0);
    const float block[4] = {0.0f, -0.25f, 0.5f, 0.1f};
    vb->pushBlock(block, 4);
    EXPECT_DOUBLE_EQ((double)describeState(*eqCard)["visualBufferPeak"], 0.5);
    // A card with no visual buffer has no such field.
    if (auto* lfoBase = dynamic_cast<ModuleBase*>(findComponent(rig.editor, lfo)->getModule());
        lfoBase->getVisualBuffer() == nullptr)
        EXPECT_FALSE(describeState(*findComponent(rig.editor, lfo)).hasProperty("visualBufferPeak"));
}

// Regression test for FRO2574: a scenario addressed a jack by a pixel offset, which went stale when the card widened.
TEST(TestModeCardState, AJackIsNamedByItsLabelOnItsCard) {
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<LFOModule>(), 100, 100);
    auto* card = findComponent(rig.editor, a);
    ASSERT_NE(card, nullptr);

    const auto jack = findComponent(card->getComponentID() + " > jack:out:CV");
    EXPECT_EQ(jack.error, juce::String());
    EXPECT_EQ(jack.component, card);
    ASSERT_TRUE(jack.anchor.has_value());
    const auto port = card->getPortForPoint(*jack.anchor);
    ASSERT_TRUE(port.has_value());
    EXPECT_FALSE(port->isInput);
    EXPECT_EQ(port->index, 0);

    EXPECT_TRUE(findComponent(card->getComponentID() + " > jack:out:Nope").error.contains("no jack"));
    EXPECT_TRUE(findComponent(card->getComponentID() + " > jack:in:CV").error.contains("no jack"));
}

// Regression test for FRO2696: MIDI jacks had no name, so a scenario cabled MIDI by card pixels.
TEST(TestModeCardState, AMidiJackIsNamedByItsDrawnLabel) {
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto seq = addModuleAt(rig.editor, rig.engine, std::make_unique<PolySequencerModule>(), 50, 50);
    const auto osc = addModuleAt(rig.editor, rig.engine, std::make_unique<OscillatorModule>(), 800, 50);
    for (const auto& [node, name, isInput] :
         {std::tuple{seq, "jack:out:Midi Out", false}, std::tuple{osc, "jack:in:Midi In", true}}) {
        auto* card = findComponent(rig.editor, node);
        ASSERT_NE(card, nullptr);
        const auto jack = findComponent(card->getComponentID() + " > " + name);
        ASSERT_TRUE(jack.anchor.has_value()) << jack.error;
        const auto port = card->getPortForPoint(*jack.anchor);
        ASSERT_TRUE(port.has_value());
        EXPECT_TRUE(port->isMidi);
        EXPECT_EQ(port->isInput, isInput);
    }
}

TEST(TestModeCardState, ACardNamesTheCardsCabledIntoItsMidiIn) {
    CardRig rig;
    const auto seq = addModuleAt(rig.editor, rig.engine, std::make_unique<PolySequencerModule>(), 50, 50);
    const auto osc = addModuleAt(rig.editor, rig.engine, std::make_unique<OscillatorModule>(), 800, 50);
    const auto midi = juce::AudioProcessorGraph::midiChannelIndex;
    EXPECT_EQ(describeState(*findComponent(rig.editor, osc))["midiFrom"].toString(), "");
    ASSERT_TRUE(rig.engine.getGraph().addConnection({{seq, midi}, {osc, midi}}));
    const auto state = describeState(*findComponent(rig.editor, osc));
    EXPECT_EQ(state["midiFrom"].toString(), findComponent(rig.editor, seq)->cardTitle());
    EXPECT_EQ(state["audioFrom"].toString(), "");
}

// Regression test for FRO2696: Audio Output is a bare graph processor, so its jacks had no name. "Right" still names
// the jack while it reads "Right (follows L)".
TEST(TestModeCardState, AudioOutputJacksAreNamedWithAndWithoutACable) {
    using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    rig.engine.getGraph().setPlayConfigDetails(2, 2, 44100.0, 512); // an IO node takes its channels from the graph
    const auto osc = addModuleAt(rig.editor, rig.engine, std::make_unique<OscillatorModule>(), 50, 50);
    const auto output =
        addModuleAt(rig.editor, rig.engine, std::make_unique<IOProcessor>(IOProcessor::audioOutputNode), 800, 50);
    auto* card = findComponent(rig.editor, output);
    ASSERT_NE(card, nullptr);
    for (const bool cabled : {false, true}) {
        if (cabled)
            ASSERT_TRUE(rig.engine.getGraph().addConnection({{osc, 0}, {output, 0}}));
        for (int channel = 0; channel < 2; ++channel) {
            const auto jack =
                findComponent(card->getComponentID() + (channel == 0 ? " > jack:in:L / Mono" : " > jack:in:Right"));
            ASSERT_TRUE(jack.anchor.has_value()) << jack.error;
            const auto port = card->getPortForPoint(*jack.anchor);
            ASSERT_TRUE(port.has_value());
            EXPECT_TRUE(port->isInput);
            EXPECT_EQ(port->index, channel);
        }
    }
}

// Regression test for FRO2574: a jack under a neighbouring card took the click on that card, and nothing said so.
TEST(TestModeCardState, ACoveredJackIsRefusedAndNamesWhatCoversIt) {
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<LFOModule>(), 100, 100);
    auto* card = findComponent(rig.editor, a);
    ASSERT_NE(card, nullptr);
    const auto b = addModuleAt(rig.editor, rig.engine, std::make_unique<ADSRModule>(), 100, 100);
    auto* cover = findComponent(rig.editor, b);
    ASSERT_NE(cover, nullptr);
    cover->setBounds(card->getBounds().translated(card->getWidth() / 2, 0));
    cover->toFront(false);

    const auto jack = findComponent(card->getComponentID() + " > jack:out:CV");
    EXPECT_EQ(jack.component, nullptr);
    EXPECT_TRUE(jack.error.contains("covered")) << jack.error;
    EXPECT_TRUE(jack.error.contains(cover->getComponentID())) << jack.error;
}

// Regression test for FRO2574: an input drawn on its knob is no gutter jack, so a click there would only hit the knob.
TEST(TestModeCardState, AnInputDrawnOnItsKnobIsNotAddressableAsAJack) {
    CardRig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto a = addModuleAt(rig.editor, rig.engine, std::make_unique<FilterModule>(), 100, 50);
    auto* card = findComponent(rig.editor, a);
    ASSERT_NE(card, nullptr);
    auto* module = dynamic_cast<ModuleBase*>(card->getModule());
    ASSERT_NE(module, nullptr);
    juce::String knobBound;
    for (int i = 0; i < module->getVisibleInputPortCount() && knobBound.isEmpty(); ++i)
        if (card->isInputJackKnobBound(i))
            knobBound = module->getInputPortLabel(i);
    ASSERT_TRUE(knobBound.isNotEmpty());

    const auto jack = findComponent(card->getComponentID() + " > jack:in:" + knobBound);
    EXPECT_EQ(jack.component, nullptr);
    EXPECT_TRUE(jack.error.contains("knob")) << jack.error;
}
