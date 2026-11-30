// Kind readout-misattributed: a number painted under a control is read as that control's value. The strip's
// pan knob shows its own pan ("L 100", "C", "R 100") and the peak readout under it carries its unit.
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Mixer/MixerColumnComponent.h"

#include <gtest/gtest.h>

namespace {

struct PanValueFixture {
    AudioEngine engine;
    AppUndoManager undoManager;
    GraphEditor editor{engine, &undoManager};
    synth::ui::MixerColumnComponent column;

    PanValueFixture() {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        editor.setSize(900, 600);
        const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
        const auto channel = synth::buildBusChannel(graph, layout);
        column.configure(graph, undoManager, editor.getMacros(), editor, engine);
        column.setSize(140, 300);
        synth::MixerColumn model;
        model.nodeId = channel.strip->nodeID;
        model.name = "Test Strip";
        column.setColumn(model, "");
    }
};

} // namespace

TEST(MixerPanValueTest, StripShowsItsPanBesideTheKnobAndFollowsIt) {
    PanValueFixture f;
    auto& pan = f.column.getPanSliderForTest();
    auto& text = f.column.getPanValueTextForTest();
    EXPECT_EQ(text.getTextForTest(), "C");
    EXPECT_TRUE(text.isVisible());
    EXPECT_FALSE(text.getBounds().intersects(pan.getBounds())) << "the value sits beside the knob, not over it";
    EXPECT_GT(text.getWidth(), 20);

    pan.setValue(-1.0, juce::sendNotificationSync);
    EXPECT_EQ(text.getTextForTest(), "L 100");
    pan.setValue(1.0, juce::sendNotificationSync);
    EXPECT_EQ(text.getTextForTest(), "R 100");
}

TEST(MixerPanValueTest, PeakReadoutCarriesItsUnit) {
    PanValueFixture f;
    f.column.refreshMeter(0.1f);
    EXPECT_EQ(f.column.getMeterReadoutForTest().getPaintedText(), "-inf dB") << "idle readout still reads as a level";
}
