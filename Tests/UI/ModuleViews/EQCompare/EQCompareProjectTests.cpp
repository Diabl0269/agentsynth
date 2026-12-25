// The project behind the EQ window's Compare: an EQ card's window gets the button, and the app says when a track came,
// went or came back.

#include "../../../TestWait.h"
#include "../../../fixtures/saved-project/SavedProjectFixture.h"
#include "MainComponent/MainComponent.h"
#include "Modules/FX/ParametricEQModule.h"
#include "TestPaths.h"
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

// A saved ten-track project (Tools/ui-verify/fixtures/make_eq_compare_band.py): every track, its folder and its bus are
// found through the app, each with a tap, and Strings, which only comes in at the end, is not playing with the Guitar.
TEST(EQCompareProject, ASavedProjectListsItsTracksItsFolderAndItsBus) {
    MainComponent main{std::make_unique<synth::test::SavedProjectFixtureProvider>()};
    main.setSize(1400, 900);
    main.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(main.openProjectForTest(
        juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("eq-compare-band.agsproj")));
    auto& source = *main.getGraphEditor().getCardKeyboard().getEqCompareSource();
    auto& graph = main.getAudioEngine().getGraph();

    juce::String guitarEq;
    synth::CompareChannels found;
    for (auto* node : graph.getNodes())
        if (dynamic_cast<ParametricEQModule*>(node->getProcessor()) != nullptr) {
            const auto uuid = node->properties["uuid"].toString();
            auto channels = source.channelsFor(uuid);
            if (channels.editedName == "Guitar") {
                guitarEq = uuid;
                found = std::move(channels);
            }
        }
    ASSERT_TRUE(guitarEq.isNotEmpty());
    juce::StringArray tracks, groups;
    for (const auto& row : found.tracks)
        tracks.add(row.name);
    for (const auto& row : found.groups)
        groups.add(row.name + " " + juce::String((int)row.strips.size()));
    EXPECT_EQ(tracks.joinIntoString("|"), "Kick|Snare|Hats|Bass|Keys|Pad|Vocal|Lead|Strings");
    EXPECT_EQ(groups.joinIntoString("|"), "Drums 3|Synths 2");
    EXPECT_EQ(found.playingTogether.size(), 8u);

    std::vector<juce::String> strips;
    for (const auto& row : found.tracks)
        strips.push_back(row.id);
    const auto taps = source.tapsFor(guitarEq, strips);
    EXPECT_NE(taps.edited.tap, nullptr);
    EXPECT_EQ(taps.compared.size(), 9u);
}
