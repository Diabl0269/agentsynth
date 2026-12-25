// The plain reasons behind a refused edit plan (AI/PlanRejectionReasons.h) as words: a fixed set of sentences that hold
// no id, field name or position. Which message of the engine gets which is guarded in
// AIChatComponentEditWatchTests.cpp.
#include "AI/PlanRejectionReasons.h"
#include <gtest/gtest.h>

namespace synth {

TEST(PlanRejectionReasonsTest, TheSentencesThemselvesHoldNoDigitQuoteOrFieldName) {
    for (const auto& reason : planrejection::plainReasons()) {
        EXPECT_FALSE(reason.containsAnyOf("0123456789\"[]{}_:")) << reason;
        for (const char* field : {"node id", "destParam", "timelineOps", "paramId", "uuid", "Patch"})
            EXPECT_FALSE(reason.containsIgnoreCase(field)) << reason;
    }
}

TEST(PlanRejectionReasonsTest, AnUnknownMessageIsNeverPassedOn) {
    EXPECT_EQ(planrejection::plainReason("frobnicator 42 of 0b1c2d3e-aaaa"), "the changes did not fit this project");
    EXPECT_EQ(planrejection::couldNot("Could not apply this song", "Patch: Connection references unknown source node "
                                                                   "id 32. Valid node ids here are: 1, 2."),
              "Could not apply this song: it named a module that isn't in this project.");
}

// Reached only through a build failing in the app, so no plan in the guard can provoke it.
TEST(PlanRejectionReasonsTest, ASecondTrackThatCouldNotBeMadeIsToldWithoutItsName) {
    EXPECT_EQ(planrejection::plainReason("The track Drums 2 could not be made, so nothing was applied."),
              "part of it could not be built");
}

} // namespace synth
