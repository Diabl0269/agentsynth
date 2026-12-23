// The lane set under a note editor: one lane per thing shown, picks swap, what a new lane shows, and the text form the
// set is remembered in.

#include "UI/PianoRoll/ControllerLane/ControllerLaneSet.h"
#include <gtest/gtest.h>

using synth::ui::ControllerLaneSet;

namespace {
constexpr int kVel = ControllerLaneSet::kVelocity;
}

TEST(ControllerLaneSetTest, APickOfWhatAnotherLaneShowsSwapsTheTwo) {
    ControllerLaneSet set({{kVel, 64}, {1, 48}});
    const auto other = set.pick(1, kVel);
    ASSERT_TRUE(other.has_value());
    EXPECT_EQ(*other, 0);
    EXPECT_EQ(set[0].shows, 1);
    EXPECT_EQ(set[1].shows, kVel);
    EXPECT_EQ(set[0].height, 64) << "heights stay with their lanes";

    EXPECT_FALSE(set.pick(1, 11).has_value()) << "nothing else shows Expression";
    EXPECT_EQ(set[1].shows, 11);
    EXPECT_FALSE(set.showsVelocity());
    EXPECT_FALSE(set.pick(0, 500).has_value());
    EXPECT_FALSE(set.pick(7, 1).has_value());
}

TEST(ControllerLaneSetTest, ANewLaneShowsVelocityFirstThenThePreferredControllers) {
    ControllerLaneSet set({{1, 64}});
    EXPECT_EQ(set.nextToAdd({1, 11}), kVel);
    set.add(kVel, 64);
    EXPECT_EQ(set.nextToAdd({1, 11}), 11);
    set.add(11, 64);
    EXPECT_EQ(set.nextToAdd({1, 11}), 0) << "then the lowest controller nobody shows";
}

TEST(ControllerLaneSetTest, AddingSomethingAlreadyShownMovesItToTheNewLane) {
    ControllerLaneSet set({{kVel, 64}});
    const int index = set.add(kVel, 40);
    EXPECT_EQ(index, 1);
    EXPECT_EQ(set[1].shows, kVel);
    EXPECT_NE(set[0].shows, kVel);
    EXPECT_FALSE(set.remove(5));
    EXPECT_TRUE(set.remove(0));
    EXPECT_FALSE(set.remove(0)) << "the last lane stays";
}

TEST(ControllerLaneSetTest, TheTextFormRoundTripsAndSkipsWhatItCannotRead) {
    const ControllerLaneSet set({{kVel, 64}, {1, 48}, {74, 120}});
    EXPECT_EQ(set.toString(), "v:64;1:48;74:120");
    EXPECT_EQ(ControllerLaneSet::fromString(set.toString(), 44), set);

    const auto read = ControllerLaneSet::fromString("v:10;garbage;1:x;1:50;1:60;200:50;v:70;-3:4;11:", 44);
    ASSERT_EQ(read.size(), 2);
    EXPECT_EQ(read[0], (ControllerLaneSet::Lane{kVel, 44})) << "floored at the minimum height";
    EXPECT_EQ(read[1], (ControllerLaneSet::Lane{1, 50})) << "a second Mod wheel lane is dropped";
    EXPECT_EQ(ControllerLaneSet::fromString("", 44).size(), 0);
}
