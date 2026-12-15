// AskSynthyCardTests.cpp -- "Ask Synthy about this" on a module card: the card's own right-click menu offers it (the
// card is already selected by the press), a knob's right-click offers it for that control ("Cutoff on <card title>"),
// and the ask-about-selection key resolves a focused knob to the same words.

#include "../Graph/ModuleComponent/ModuleComponentTestFixture.h"
#include "AskSynthyTestSupport.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "Modules/FilterModule.h"
#include "UI/Assistant/AskSynthyControl.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

namespace {

juce::MouseEvent realChildMouseEvent(juce::Component& child, juce::ModifierKeys mods) {
    const auto pos = child.getLocalBounds().getCentre().toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &child, &child, juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), 1, false);
}

// A right-click on `child` as the card hears it, with the menu it built taken by the test hook.
juce::PopupMenu rightClickChild(ModuleComponent& card, juce::Component& child) {
    juce::PopupMenu captured;
    card.setShowContextMenuHookForTest([&](juce::PopupMenu& menu) { captured = menu; });
    const auto down = realChildMouseEvent(child, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier));
    child.mouseDown(down);
    card.mouseDown(down);
    card.setShowContextMenuHookForTest(nullptr);
    return captured;
}

juce::Slider* findSlider(ModuleComponent& card, const juce::String& id) {
    for (auto* child : card.getChildren())
        if (child->getComponentID() == id)
            return dynamic_cast<juce::Slider*>(child);
    return nullptr;
}

struct CardRig {
    AudioEngine engine;
    GraphEditor editor{engine};
    juce::AudioProcessorGraph::Node::Ptr node{engine.getGraph().addNode(std::make_unique<FilterModule>())};
    ModuleComponent card{node->getProcessor(), node->nodeID, editor};
    CardRig() {
        card.setSize(280, 500);
        editor.onMidiLearnRequested = [](juce::AudioProcessorGraph::NodeID, const juce::String&) {};
    }
};

} // namespace

TEST_F(ModuleComponentTest, TheCardMenuOffersAskSynthyAndPicksAskAboutTheSelection) {
    asktest::HandlerGuard guard("Opt+Cmd+A");
    CardRig rig;
    const auto item = asktest::findAskItem(rig.card.buildModuleContextMenu());
    ASSERT_TRUE(item.has_value()) << "a card's right-click menu names the ask";
    EXPECT_EQ(item->shortcutKeyDescription, "Opt+Cmd+A");
    item->action();
    ASSERT_EQ(guard.asks.size(), 1u);
    EXPECT_FALSE(guard.asks[0].pinned.has_value()) << "the card is the selection, not a pinned part";
}

TEST_F(ModuleComponentTest, AKnobMenuOffersAskSynthyForThatKnobOnItsCard) {
    asktest::HandlerGuard guard;
    CardRig rig;
    auto* slider = findSlider(rig.card, "Cutoff");
    ASSERT_NE(slider, nullptr);

    const auto item = asktest::findAskItem(rightClickChild(rig.card, *slider));
    ASSERT_TRUE(item.has_value());
    item->action();
    ASSERT_EQ(guard.asks.size(), 1u);
    ASSERT_TRUE(guard.asks[0].pinned.has_value());
    const auto* param = rig.card.findMidiLearnableParamForTest(slider);
    ASSERT_NE(param, nullptr);
    EXPECT_EQ(guard.asks[0].pinned->full, param->getName(100) + " on " + synth::moduleTitle(*rig.node));
}

TEST_F(ModuleComponentTest, TheKnobMenuHasNoAskItemWithoutAHandler) {
    synth::ui::asksynthy::setHandler(nullptr);
    CardRig rig;
    auto* slider = findSlider(rig.card, "Cutoff");
    ASSERT_NE(slider, nullptr);
    EXPECT_FALSE(asktest::findAskItem(rightClickChild(rig.card, *slider)).has_value());
}

TEST_F(ModuleComponentTest, TheAskKeyOnAFocusedKnobNamesTheKnobAndACardWithNoKnobFocusedNamesNothing) {
    CardRig rig;
    auto* slider = findSlider(rig.card, "Cutoff");
    ASSERT_NE(slider, nullptr);
    const auto* param = rig.card.findMidiLearnableParamForTest(slider);
    ASSERT_NE(param, nullptr);
    const auto expected = param->getName(100) + " on " + synth::moduleTitle(*rig.node);
    EXPECT_EQ(synth::ui::asksynthy::cardControlLabel(slider), expected);
    EXPECT_EQ(rig.card.askLabelFor(slider), expected);
    EXPECT_TRUE(synth::ui::asksynthy::cardControlLabel(&rig.card).isEmpty()) << "the card body is no control";
    EXPECT_TRUE(synth::ui::asksynthy::cardControlLabel(nullptr).isEmpty());
}
