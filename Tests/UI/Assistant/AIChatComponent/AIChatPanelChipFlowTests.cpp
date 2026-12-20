// AIChatPanelChipFlowTests.cpp
// Guard of the bug kind chip-labels-cut: the chips above the request field wrap over at most two rows,
// each as wide as its words, and a chip that must be cut still keeps ChatChipRow::kMinLabelWidth for them.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/ChatChipFlow.h"
#include "UI/Assistant/AIChatComponent/ChatChipRow.h"
#include "UI/Assistant/AIChatComponent/ReplyQuoteStrip.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>
#include <set>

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

// A chip that has to be cut shows its short words (the content after the type prefix); one that fits shows its whole
// words, and the width the flow gives it is still measured on the whole words.
TEST(ChatChipRowShortText, ACutChipShowsItsShortWordsAndAFittingOneItsWholeWords) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    synth::theme::AppLookAndFeel lf;
    juce::LookAndFeel::setDefaultLookAndFeel(&lf);
    {
        ChatChipRow row({"row", "Row", "chip", "remove", "more", "Remove", nullptr});
        row.setSize(400, ChatChipRow::kHeight);
        row.setEntries(
            {{"Selected: Filter, Reverb and the Master bus", "t", "tip", 0, "Filter, Reverb and the Master bus"},
             {"Track: Bass", "t", "tip", 0, {}}});
        const auto widths = row.chipWidths();
        ASSERT_EQ(widths.size(), 2u);
        EXPECT_EQ(row.texts(), "Selected: Filter, Reverb and the Master bus | Track: Bass")
            << "the whole words stay the chip's words";
        row.setLayout({{0, 0, widths[0], ChatChipRow::kHeight}, {widths[0] + 4, 0, widths[1], ChatChipRow::kHeight}},
                      {}, 0);
        row.play({});
        EXPECT_EQ(row.chip(0).getButtonText(), "Selected: Filter, Reverb and the Master bus");
        row.setLayout({{0, 0, ChatChipRow::kMinChipWidth, ChatChipRow::kHeight},
                       {ChatChipRow::kMinChipWidth + 4, 0, widths[1], ChatChipRow::kHeight}},
                      {}, 0);
        row.play({});
        const auto cut = row.chip(0).getButtonText();
        EXPECT_TRUE(cut.startsWith("Filter")) << cut;
        EXPECT_TRUE(cut.endsWith("...")) << cut;
        EXPECT_EQ(row.chip(1).getButtonText(), "Track: Bass") << "no short words: the whole words";
        EXPECT_EQ(row.chipWidths(), widths) << "the room a chip asks for is its whole words'";
        // The same count with other words changes in place, short words included.
        row.setEntries({{"Selected: Oscillator 1", "t", "tip", 0, "Oscillator 1"}, {"Track: Bass", "t", "tip", 0, {}}});
        EXPECT_EQ(row.texts(), "Selected: Oscillator 1 | Track: Bass");
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

namespace {
// One chip as drawn: what its button shows, the whole words it stands for, and the content words after the type prefix.
struct DrawnChip {
    juce::Button* button;
    juce::String whole, content;
};

bool startsWithTypePrefix(const juce::String& text) {
    for (const auto* prefix : {"Selected", "Clip", "Track", "Replying", "Preset", "Sample", "About"})
        if (text.startsWith(prefix))
            return true;
    return false;
}
} // namespace

// Guard of the bug kind chip-labels-cut the card chip, the reply chips and the selection chips together at
// the panel's width, with the real longest texts. A chip that has to be cut shows its content words, never only the
// type prefix, and its tooltip holds the whole words.
TEST_F(AIChatComponentTest, CutChipsOfAllThreeGroupsShowTheirContentNotTheTypePrefix) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    struct AppLook {
        AppLook() { juce::LookAndFeel::setDefaultLookAndFeel(&lf); }
        ~AppLook() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }
        synth::theme::AppLookAndFeel lf;
    } look;
    namespace sc = synth::selectionctx;
    const juce::String cardTitle = "Edit plan - 2 changes to Oscillator 2 and the Filter";
    const std::vector<std::pair<std::string, std::optional<sc::Part>>> selections{
        {"cards", sc::cardsPart({"Filter", "Reverb"})},
        {"clips", sc::clipsPart({{"Bass", "Bass", {17, 32}}})},
        {"tracks", sc::tracksPart({"Lead synth"})},
        {"preset", sc::presetPart("Warm analog pad with slow attack")},
        {"all", std::nullopt}};
    for (const auto& [name, part] : selections) {
        const bool all = !part.has_value();
        plan_rig::PlanRig rig;
        rig.chat->setSize(300, 700);
        sc::Snapshot snapshot;
        if (all) {
            sc::add(snapshot, sc::cardsPart({"Filter", "Reverb"}));
            sc::add(snapshot, sc::clipsPart({{"Bass", "Bass", {17, 32}}}));
            sc::add(snapshot, sc::tracksPart({"Lead synth", "Drums"}));
        } else
            sc::add(snapshot, part);
        rig.chat->setSelectionProvider([&snapshot] { return snapshot; });
        auto& words = rig.chat->wordRepliesForTesting();
        const juce::StringArray replies{"make the slow filter sweep wobble more at the drop",
                                        "fewer strings please, and a second chorus at the end"};
        words.add({1, {0, 3}, "add", replies[0]});
        words.add({1, {4, 7}, "the", replies[1]});
        auto& chips = rig.chat->selectionChips();
        if (all)
            chips.addPreset("Warm analog pad with slow attack");
        chips.poll();
        rig.chat->cardReplyForTesting().strip->show(cardTitle);
        rig.chat->resized();

        std::vector<DrawnChip> drawn;
        auto& strip = *rig.chat->cardReplyForTesting().strip;
        int total = 1;
        drawn.push_back({dynamic_cast<juce::Button*>(&strip.chip()), strip.text(), cardTitle});
        auto& replyRow = *words.chipRow;
        auto& selectRow = *chips.chipRow;
        total += replyRow.count() + selectRow.count();
        const auto replyWhole = juce::StringArray::fromLines(replyRow.texts().replace(" | ", "\n"));
        for (int i = 0; i < replyRow.shownCount(); ++i)
            drawn.push_back({&replyRow.chip(i), replyWhole[i], replyWhole[i]});
        const auto selectWhole = juce::StringArray::fromLines(selectRow.texts().replace(" | ", "\n"));
        std::vector<juce::String> contents;
        for (const auto& shown : chips.shown().parts)
            contents.push_back(shown.full);
        ASSERT_EQ((int)contents.size(), selectRow.count()) << name;
        for (int i = 0; i < selectRow.shownCount(); ++i)
            drawn.push_back({&selectRow.chip(i), selectWhole[i], contents[(size_t)i]});

        const juce::String where = juce::String(name);
        std::set<int> tops;
        int shown = 0;
        for (const auto& chip : drawn) {
            ASSERT_NE(chip.button, nullptr) << where;
            if (!chip.button->isVisible())
                continue;
            ++shown;
            tops.insert(chip.button->getY() + chip.button->getParentComponent()->getY());
            const auto text = chip.button->getButtonText();
            const bool cut = text != chip.whole;
            if (cut) {
                EXPECT_FALSE(startsWithTypePrefix(text)) << where << ": cut chip shows " << text;
                EXPECT_TRUE(chip.button->getTooltip().contains(chip.content))
                    << where << ": tooltip of " << chip.whole << " is " << chip.button->getTooltip();
                EXPECT_GE(text.upToLastOccurrenceOf("...", false, false).trim().length(), 8)
                    << where << ": " << text << " keeps too little of " << chip.content;
            }
        }
        EXPECT_LE(tops.size(), 2u) << where;
        EXPECT_GT(shown, 1) << where;
        EXPECT_GE(replyRow.shownCount() + selectRow.shownCount() + 1, 3) << where;
        // The chips not drawn are stated by the "+n" count.
        const int hiddenCount = total - shown;
        int stated = 0;
        for (auto* row : {&replyRow, &selectRow})
            for (auto* child : row->getChildren())
                if (auto* label = dynamic_cast<juce::Label*>(child);
                    label != nullptr && label->isVisible() && label->getText().startsWith("+"))
                    stated = label->getText().substring(1).getIntValue();
        EXPECT_EQ(stated, hiddenCount) << where;
    }
}
