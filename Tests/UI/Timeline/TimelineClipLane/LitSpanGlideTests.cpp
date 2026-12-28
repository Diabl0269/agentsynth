// LitSpanGlideTests.cpp -- what a take lane shows as playing fades from one stretch to the next instead of jumping.
#include "UI/Timeline/TimelineClipLaneArea/LitSpanGlide.h"
#include <gtest/gtest.h>

using synth::LitSpan;
using synth::ui::LitSpanGlide;
using Pieces = std::vector<LitSpanGlide::Piece>;

namespace {
struct LitSpanGlideTests : testing::Test {
    LitSpanGlideTests() { glide.forceAnimateForTest(true); }
    void toHalfway() {
        glide.stepForTest(0.0);
        glide.stepForTest(kMs * 0.5);
    }
    static constexpr double kMs = synth::ui::FadeVisibility::kFadeInMs;
    juce::Component owner;
    LitSpanGlide glide{owner};
    const std::vector<LitSpan> first{{0.0, 4.0}}, second{{2.0, 8.0}}, none;
};
} // namespace

TEST_F(LitSpanGlideTests, AChangedStretchFadesWhereItDiffersAndHoldsWhereItDoesNot) {
    glide.sync({{1, first}});
    EXPECT_EQ(glide.piecesOf(1, first), (Pieces{{0.0, 4.0, 1.0f}})) << "a clip that was not there starts as it is";
    glide.sync({{1, second}});
    EXPECT_EQ(glide.piecesOf(1, second), (Pieces{{0.0, 4.0, 1.0f}})) << "the first frame is what was drawn before";
    toHalfway();
    const auto half = glide.piecesOf(1, second);
    ASSERT_EQ(half.size(), 3u);
    EXPECT_GT(half[0].level, 0.05f);
    EXPECT_LT(half[0].level, 0.95f);
    EXPECT_FLOAT_EQ(half[1].level, 1.0f) << "lit before and after: it never dips";
    EXPECT_GT(half[2].level, 0.05f);
    EXPECT_LT(half[2].level, 0.95f);
    glide.stepForTest(kMs * 2.0);
    EXPECT_FALSE(glide.isFading());
    EXPECT_EQ(glide.piecesOf(1, second), (Pieces{{2.0, 8.0, 1.0f}}));
}

TEST_F(LitSpanGlideTests, TurningBackMidFadeStartsFromWhatIsDrawn) {
    glide.sync({{1, first}});
    glide.sync({{1, none}});
    toHalfway();
    const auto drawn = glide.piecesOf(1, none);
    ASSERT_EQ(drawn.size(), 1u);
    glide.sync({{1, first}});
    EXPECT_EQ(glide.piecesOf(1, first), drawn);
}

TEST_F(LitSpanGlideTests, ASyncThatChangesNothingLeavesARunningFadeAlone) {
    glide.sync({{1, first}, {2, first}});
    glide.sync({{1, none}, {2, first}});
    toHalfway();
    const auto drawn = glide.piecesOf(1, none);
    glide.sync({{1, none}, {2, first}});
    EXPECT_TRUE(glide.isFading());
    EXPECT_EQ(glide.piecesOf(1, none), drawn);
    EXPECT_EQ(glide.piecesOf(2, first), (Pieces{{0.0, 4.0, 1.0f}}));
}

TEST_F(LitSpanGlideTests, OffScreenTheChangeLandsAtOnce) {
    glide.forceAnimateForTest(false);
    glide.sync({{1, first}});
    glide.sync({{1, none}});
    EXPECT_TRUE(glide.piecesOf(1, none).empty());
}
