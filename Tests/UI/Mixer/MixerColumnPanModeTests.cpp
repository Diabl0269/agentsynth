// A Stereo strip's pan mode in the mixer (docs/mixer/mixer.md#stereo-pan-mode): a real right-click on the pan knob
// offers "Move the whole sound" and "Balance", ticked on the current mode; choosing one is one undo step; the knob's
// tooltip and screen-reader description name the mode. Same fixture idiom as MixerColumnMidiLearnTests.cpp.

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Mixer/MixerColumnComponent.h"

#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace mixer_column_pan_mode_tests {

juce::MouseEvent rightPress(juce::Component& child) {
    const auto pos = child.getLocalBounds().getCentre().toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                            juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &child, &child, juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), 1, false);
}

/** The menu a real right-click on `child` builds (the child and the column both see the press, as the column's
 *  addMouseListener dispatch delivers it). */
juce::PopupMenu rightClickMenu(synth::ui::MixerColumnComponent& column, juce::Component& child) {
    juce::PopupMenu captured;
    column.setShowContextMenuHookForTest([&](juce::PopupMenu& menu) { captured = menu; });
    const auto press = rightPress(child);
    child.mouseDown(press);
    column.mouseDown(press);
    child.mouseUp(rightPress(child));
    column.setShowContextMenuHookForTest(nullptr);
    return captured;
}

juce::PopupMenu::Item itemNamed(const juce::PopupMenu& menu, const juce::String& text) {
    juce::PopupMenu::MenuItemIterator it(menu);
    while (it.next())
        if (it.getItem().text == text)
            return it.getItem();
    return {};
}

struct PanModeRig {
    AudioEngine engine;
    AppUndoManager undoManager;
    GraphEditor editor{engine, &undoManager};
    synth::ui::MixerColumnComponent column;
    ChannelStripModule* strip = nullptr;

    PanModeRig() {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        editor.setSize(900, 600);
        const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
        const auto channel = synth::buildBusChannel(graph, layout);
        strip = dynamic_cast<ChannelStripModule*>(channel.strip->getProcessor());
        editor.onAutomateParameterRequested = [](juce::AudioProcessorGraph::NodeID, const juce::String&) {};
        column.configure(graph, undoManager, editor.getMacros(), editor, engine);
        column.setSize(140, 300);
        synth::MixerColumn model;
        model.nodeId = channel.strip->nodeID;
        model.name = "Pads";
        column.setColumn(model, "");
    }
};

} // namespace mixer_column_pan_mode_tests

using namespace mixer_column_pan_mode_tests;

TEST(MixerColumnPanMode, RightClickOnThePanOffersBothModesWithWholeTicked) {
    PanModeRig rig;
    ASSERT_NE(rig.strip, nullptr);
    ASSERT_EQ(rig.strip->getShape(), ChannelStripModule::Shape::Stereo);
    const auto menu = rightClickMenu(rig.column, rig.column.getPanSliderForTest());
    const auto whole = itemNamed(menu, "Move the whole sound");
    const auto balance = itemNamed(menu, "Balance (turn the other side down)");
    ASSERT_TRUE(whole.action != nullptr);
    ASSERT_TRUE(balance.action != nullptr);
    EXPECT_TRUE(whole.isTicked);
    EXPECT_FALSE(balance.isTicked);
}

TEST(MixerColumnPanMode, ChoosingBalanceIsOneUndoStepAndTheTooltipFollows) {
    PanModeRig rig;
    ASSERT_NE(rig.strip, nullptr);
    EXPECT_TRUE(rig.column.getPanSliderForTest().getTooltip().startsWith("Pan (moves the whole sound)"));
    EXPECT_EQ(rig.column.getPanSliderForTest().getDescription(), "Moves the whole sound");

    itemNamed(rightClickMenu(rig.column, rig.column.getPanSliderForTest()), "Balance (turn the other side down)")
        .action();
    EXPECT_EQ(rig.strip->getStereoPanMode(), synth::StereoPanMode::Balance);
    EXPECT_TRUE(rig.column.getPanSliderForTest().getTooltip().startsWith("Pan (balance)"));
    EXPECT_TRUE(
        itemNamed(rightClickMenu(rig.column, rig.column.getPanSliderForTest()), "Balance (turn the other side down)")
            .isTicked);

    ASSERT_TRUE(rig.undoManager.undo());
    EXPECT_EQ(rig.strip->getStereoPanMode(), synth::StereoPanMode::Whole) << "one Cmd+Z restores the mode";
}

TEST(MixerColumnPanMode, ChoosingTheCurrentModeRecordsNothing) {
    PanModeRig rig;
    ASSERT_NE(rig.strip, nullptr);
    EXPECT_FALSE(rig.column.setStereoPanMode(synth::StereoPanMode::Whole));
    EXPECT_FALSE(rig.undoManager.canUndo());
}

TEST(MixerColumnPanMode, AMonoStripOffersNoMode) {
    PanModeRig rig;
    ASSERT_NE(rig.strip, nullptr);
    juce::PopupMenu menu;
    rig.column.appendStereoPanModeItems(menu);
    EXPECT_GT(menu.getNumItems(), 0) << "the rig's bus strip is Stereo";
    // A Mono strip in the same column: rebinding to it shows no mode items and the plain tooltip.
    auto& graph = rig.engine.getGraph();
    auto monoNode = graph.addNode(std::make_unique<ChannelStripModule>());
    auto* monoStrip = dynamic_cast<ChannelStripModule*>(monoNode->getProcessor());
    ASSERT_TRUE(monoStrip->setShape(ChannelStripModule::Shape::Mono));
    synth::MixerColumn model;
    model.nodeId = monoNode->nodeID;
    model.name = "Vox";
    rig.column.setColumn(model, "");
    juce::PopupMenu monoMenu;
    rig.column.appendStereoPanModeItems(monoMenu);
    EXPECT_EQ(monoMenu.getNumItems(), 0);
    EXPECT_TRUE(rig.column.getPanSliderForTest().getTooltip().startsWith("Pan: drag"));
}
