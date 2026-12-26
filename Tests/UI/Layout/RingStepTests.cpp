// RingStepTests.cpp -- the walk every bar's Left/Right share: the next reachable stop, going round at either end.
#include "UI/Layout/RingStep.h"
#include <gtest/gtest.h>
#include <vector>

using synth::ui::ringStep;

namespace {

int step(const std::vector<bool>& reachable, int from, int direction) {
    return ringStep((int)reachable.size(), from, direction, [&](int i) { return reachable[(size_t)i]; });
}

} // namespace

TEST(RingStepTest, GoesRoundAtEitherEnd) {
    const std::vector<bool> all{true, true, true};
    EXPECT_EQ(step(all, 2, 1), 0);
    EXPECT_EQ(step(all, 0, -1), 2);
    EXPECT_EQ(step(all, 0, 1), 1);
}

TEST(RingStepTest, SkipsAnUnreachableStopAtEachEnd) {
    const std::vector<bool> ends{false, true, true, false};
    EXPECT_EQ(step(ends, 2, 1), 1);
    EXPECT_EQ(step(ends, 1, -1), 2);
}

TEST(RingStepTest, FromOutsideTheRangeStartsAtTheNearEnd) {
    const std::vector<bool> ends{false, true, true, false};
    EXPECT_EQ(step(ends, -1, 1), 1);
    EXPECT_EQ(step(ends, 4, -1), 2);
    EXPECT_EQ(step({false, false, true}, -1, 1), 2) << "the last item counts too";
}

TEST(RingStepTest, TheOnlyReachableStopKeepsItselfAndNoneAnswersMinusOne) {
    EXPECT_EQ(step({false, true, false}, 1, 1), 1);
    EXPECT_EQ(step({false, true, false}, 1, -1), 1);
    EXPECT_EQ(step({false, false, false}, 1, 1), -1);
    EXPECT_EQ(step({}, 0, 1), -1);
}
