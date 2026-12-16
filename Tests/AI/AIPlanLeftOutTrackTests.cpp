// Applies a minimized local drum and bass answer (Tests/fixtures/ai-plans/effect-as-instrument-tracks-answer.json),
// whose two "Filter" instrument tracks readPlan leaves out, through the production apply and save path, and compares
// what the plan says it builds with what the saved project holds. Kind: same-number-two-sources.

#include "../../Tools/AIEvalHarness/SaveProjects.h"
#include "TestPaths.h"
#include <gtest/gtest.h>

// Regression test for FRO2935: the replay counted the raw answer's tracks, the save held the repaired plan's.
TEST(AIPlanLeftOutTrackTest, ThePlanCountsTheSameTracksAsTheSavedProject) {
    const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("agentsynth_fro2935_" + juce::Uuid().toString());
    scratch.createDirectory();
    const auto fixture =
        juce::File(TESTS_ROOT_DIR).getChildFile("fixtures/ai-plans/effect-as-instrument-tracks-answer.json");

    const auto out = save_projects::applyAndSave(scratch, nullptr, fixture.loadFileAsString(),
                                                 scratch.getChildFile("answer.agsproj"));

    EXPECT_TRUE(out.saved) << out.message;
    EXPECT_TRUE(out.message.startsWith("verified: 2 tracks")) << out.message;
    EXPECT_TRUE(out.message.contains("the track \"ReeseFilter\" was left out")) << out.message;
    EXPECT_TRUE(out.message.contains("the track \"PadFilterInsert\" was left out")) << out.message;
    scratch.deleteRecursively();
}

// The plan card's sentences come from the same repaired plan, so they never promise a left-out track.
TEST(AIPlanLeftOutTrackTest, TheCardPreviewNamesOnlyTheTracksThePlanBuilds) {
    const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("agentsynth_fro2935_" + juce::Uuid().toString());
    scratch.createDirectory();
    const auto seed = scratch.getChildFile("seed.json");
    seed.replaceWithText(save_projects::kEmptyProject);
    MainComponent mc(std::make_unique<save_projects::NullProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(mc.openPatchForTest(seed, /*append=*/false));
    const auto fixture =
        juce::File(TESTS_ROOT_DIR).getChildFile("fixtures/ai-plans/effect-as-instrument-tracks-answer.json");

    const auto preview = mc.getAiServiceForTest().previewProjectEdit(juce::JSON::parse(fixture.loadFileAsString()));

    ASSERT_TRUE(preview.ok) << preview.message;
    std::printf("card preview: %s\n", preview.previewText.toRawUTF8());
    EXPECT_TRUE(preview.previewText.contains("ReeseBass")) << preview.previewText;
    EXPECT_FALSE(preview.previewText.contains("ReeseFilter")) << preview.previewText;
    EXPECT_FALSE(preview.previewText.contains("PadFilterInsert")) << preview.previewText;
    EXPECT_EQ(save_projects::planCounts(preview.playedPlan).tracks, 2);
    scratch.deleteRecursively();
}
