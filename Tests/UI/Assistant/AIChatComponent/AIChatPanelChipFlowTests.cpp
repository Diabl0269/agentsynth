// AIChatPanelChipFlowTests.cpp
// Guard of the bug kind shared-line-cuts-every-label: the chips above the request field wrap over at most two rows,
// each as wide as its words, and a chip that must be cut still keeps ChatChipRow::kMinLabelWidth for them.

#include "UI/Assistant/AIChatComponent/ChatChipFlow.h"
#include "UI/Assistant/AIChatComponent/ChatChipRow.h"
#include <gtest/gtest.h>

namespace {

using synth::ChatChipRow;
namespace flow = synth::chipflow;

constexpr int kGap = ChatChipRow::kChipGap;
constexpr int kMin = ChatChipRow::kMinChipWidth;
constexpr int kMore = ChatChipRow::kMoreWidth;

void expectSound(const flow::Plan& plan, const std::vector<int>& own, int width) {
    const juce::String where = juce::String((int)own.size()) + " chips in " + juce::String(width);
    EXPECT_LE(plan.rows, flow::kMaxRows) << where;
    int shown = 0;
    std::vector<juce::Rectangle<int>> taken;
    for (size_t i = 0; i < own.size(); ++i) {
        const auto& slot = plan.slots[i];
        if (!slot.shown)
            continue;
        ++shown;
        EXPECT_GE(slot.width, std::min({own[i], width, kMin})) << where << ": chip " << (int)i;
        EXPECT_LE(slot.width, std::min(own[i], width)) << where << ": never wider than its words";
        EXPECT_LE(slot.x + slot.width, width) << where;
        taken.push_back({slot.x, slot.row * 100, slot.width, 24});
    }
    EXPECT_EQ(shown + plan.hidden, (int)own.size()) << where << ": every chip is drawn or counted";
    if (plan.hidden > 0) {
        EXPECT_LE(plan.moreX + kMore, width) << where;
        taken.push_back({plan.moreX, plan.moreRow * 100, kMore, 24});
    }
    for (size_t i = 0; i < taken.size(); ++i)
        for (size_t j = i + 1; j < taken.size(); ++j)
            EXPECT_FALSE(taken[i].intersects(taken[j])) << where;
}

} // namespace

TEST(ChatChipFlow, SweepOfWidthsAndCountsStaysInTwoRowsWithReadableChips) {
    for (const int width : {240, 280, 340, 500})
        for (const int count : {1, 3, 6})
            for (const int words : {90, 190, 700}) {
                const std::vector<int> own((size_t)count, words);
                expectSound(flow::plan(own, width, kGap, kMin, kMore), own, width);
            }
}

TEST(ChatChipFlow, ChipsThatFitAreAsWideAsTheirWordsAndWrap) {
    const std::vector<int> own{160, 140, 150};
    const auto plan = flow::plan(own, 320, kGap, kMin, kMore);
    EXPECT_EQ(plan.rows, 2);
    EXPECT_EQ(plan.hidden, 0);
    for (size_t i = 0; i < own.size(); ++i)
        EXPECT_EQ(plan.slots[i].width, own[i]);
    EXPECT_EQ(plan.slots[2].row, 1);
}

TEST(ChatChipFlow, LongChipsGiveWaySoThreeAreAllShownAtTheDefaultPanelWidth) {
    const std::vector<int> own{260, 250, 240};
    const auto plan = flow::plan(own, 280, kGap, kMin, kMore);
    EXPECT_EQ(plan.hidden, 0);
    EXPECT_EQ(plan.rows, 2);
}

TEST(ChatChipFlow, SixLongChipsShowFourAndCountTwo) {
    const std::vector<int> own(6, 260);
    const auto plan = flow::plan(own, 280, kGap, kMin, kMore);
    EXPECT_EQ(plan.hidden, 2);
    EXPECT_EQ(plan.rows, 2);
}

TEST(ChatChipFlow, ASingleLongChipTakesTheWholeRow) {
    const auto plan = flow::plan({900}, 280, kGap, kMin, kMore);
    EXPECT_EQ(plan.slots[0].width, 280);
    EXPECT_EQ(plan.rows, 1);
}
