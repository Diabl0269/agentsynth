// The project behind the EQ window's Compare: an EQ card's window gets the button, and the app says when a track came,
// went or came back.

#include "../../../TestWait.h"
#include "MainComponent/MainComponent.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/ModuleViews/EQCompare/EqCompareSource.h"
#include <gtest/gtest.h>

namespace {
struct ChangeCount : juce::ChangeListener {
    void changeListenerCallback(juce::ChangeBroadcaster*) override { ++count; }
    int count = 0;
};
} // namespace

TEST(EQCompareProject, EveryChangeToTheGraphIsAnnounced) {
    MainComponent main;
    main.setSize(1200, 800);
    auto* source = main.getGraphEditor().getCardKeyboard().getEqCompareSource();
    ASSERT_NE(source, nullptr);
    synth::test::flushMessageQueue();
    ChangeCount heard;
    source->addChangeListener(&heard);
    main.getGraphEditor().updateComponents();
    EXPECT_TRUE(synth::test::waitUntil([&] { return heard.count > 0; }));
    const int before = heard.count;
    main.getTimelineDoc().addTrack(synth::TrackKind::Audio, "Vocal");
    EXPECT_TRUE(synth::test::waitUntil([&] { return heard.count > before; }));
    source->removeChangeListener(&heard);
}
