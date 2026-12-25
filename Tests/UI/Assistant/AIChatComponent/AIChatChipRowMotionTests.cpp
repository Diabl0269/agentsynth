// AIChatChipRowMotionTests.cpp -- no context chip comes or goes in one frame (docs/ai/chat-pins.md): an added chip
// slides up 8 px while it fades in, a removed one fades out before the others glide into the gap, and a selected chip
// that is pinned fills where it stands. Under Reduce Motion nothing slides or glides.

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/ChatChipRow.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

namespace {

using synth::ChatChipRow;

constexpr int kWidth = 100;

// Chips of one width side by side, rising into place as the chat's context chips do.
struct MotionRig {
    explicit MotionRig(synth::ui::AnimationMode mode)
        : animate(mode) {
        juce::LookAndFeel::setDefaultLookAndFeel(&lf);
        row = std::make_unique<ChatChipRow>(
            ChatChipRow::Look{"row", "Row", "chip", "remove", "more", "Remove", nullptr, /*riseFromBelow=*/true});
        parent.setSize(400, 60);
        parent.setVisible(true);
        parent.addChildComponent(*row);
        row->setSize(400, ChatChipRow::kHeight);
    }
    ~MotionRig() {
        row.reset();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    static ChatChipRow::Entry pinned(const juce::String& name) {
        ChatChipRow::Entry entry{name, name, name};
        entry.key = name;
        entry.style = ChatChipRow::Style::pinned;
        return entry;
    }
    void show(const std::vector<ChatChipRow::Entry>& entries) {
        row->setEntries(entries);
        std::vector<juce::Rectangle<int>> places;
        for (int i = 0; i < row->count(); ++i)
            places.push_back({i * (kWidth + ChatChipRow::kChipGap), 0, kWidth, ChatChipRow::kHeight});
        row->play(row->setLayout(places, {}, 0));
    }
    // The first chips, with the row's own fade finished.
    void start(const std::vector<ChatChipRow::Entry>& entries) {
        show(entries);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        synth::ui::FadeAmount::stepAllForTest(1.0f);
        row->stepChangeForTesting(1.0f);
    }
    juce::Button& chip(int i) { return row->chip(i); }

    FadeAnimateGuard animate;
    synth::theme::AppLookAndFeel lf;
    juce::Component parent;
    std::unique_ptr<ChatChipRow> row;
};

} // namespace

TEST_F(AIChatComponentTest, AnAddedChipSlidesUpEightPixelsWhileItFadesIn) {
    MotionRig rig(synth::ui::AnimationMode::full);
    rig.start({MotionRig::pinned("Bass")});
    rig.show({MotionRig::pinned("Bass"), MotionRig::pinned("Lead")});
    EXPECT_FLOAT_EQ(rig.chip(1).getAlpha(), 0.0f) << "not there in one frame";
    EXPECT_EQ(rig.chip(1).getY(), 8) << "it starts 8 px below its place";
    rig.row->stepChangeForTesting(0.25f);
    EXPECT_GT(rig.chip(1).getAlpha(), 0.0f);
    EXPECT_LT(rig.chip(1).getAlpha(), 1.0f);
    EXPECT_GT(rig.chip(1).getY(), 0);
    EXPECT_LT(rig.chip(1).getY(), 8);
    EXPECT_EQ(rig.chip(0).getBounds().getPosition(), juce::Point<int>(0, 0)) << "the chip there already stays";
    EXPECT_FLOAT_EQ(rig.chip(0).getAlpha(), 1.0f);
    rig.row->stepChangeForTesting(1.0f);
    EXPECT_EQ(rig.chip(1).getY(), 0);
    EXPECT_FLOAT_EQ(rig.chip(1).getAlpha(), 1.0f);
}

TEST_F(AIChatComponentTest, ARemovedChipFadesOutAndThenTheOthersGlideIntoTheGap) {
    MotionRig rig(synth::ui::AnimationMode::full);
    rig.start({MotionRig::pinned("Bass"), MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    const int was = rig.chip(1).getX();
    rig.show({MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    EXPECT_EQ(rig.row->leavingCount(), 1) << "the removed chip is still drawn, fading";
    EXPECT_EQ(rig.chip(0).getX(), was) << "nothing moves in the first frame";
    rig.row->stepChangeForTesting(0.2f);
    EXPECT_EQ(rig.chip(0).getX(), was) << "it waits for the leaving chip";
    rig.row->stepChangeForTesting(0.6f);
    EXPECT_GT(rig.chip(0).getX(), 0) << "then glides";
    EXPECT_LT(rig.chip(0).getX(), was);
    EXPECT_FLOAT_EQ(rig.chip(0).getAlpha(), 1.0f);
    rig.row->stepChangeForTesting(1.0f);
    EXPECT_EQ(rig.chip(0).getX(), 0);
    EXPECT_EQ(rig.chip(1).getX(), was);
}

TEST_F(AIChatComponentTest, ASelectedChipThatIsPinnedFillsWhereItStands) {
    MotionRig rig(synth::ui::AnimationMode::full);
    ChatChipRow::Entry selected{"Selected: Bass", "Selected: Bass", "tip"};
    selected.key = "selection";
    selected.pinKey = "Bass";
    selected.style = ChatChipRow::Style::selected;
    rig.start({selected});
    auto* chip = &rig.chip(0);
    const auto bounds = chip->getBounds();
    const auto fill = [chip] { return chip->findColour(juce::TextButton::buttonColourId); };
    const auto dashed = fill();
    rig.show({MotionRig::pinned("Bass")});
    ASSERT_EQ(&rig.chip(0), chip) << "the same chip, not a new one";
    EXPECT_EQ(fill(), dashed) << "the first frame is unchanged";
    synth::ui::FadeAmount::stepAllForTest(0.5f);
    const auto between = fill();
    EXPECT_NE(between, dashed);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_NE(fill(), between) << "the accent fills in over the fade";
    rig.row->stepChangeForTesting(1.0f);
    EXPECT_EQ(chip->getBounds(), bounds);
    EXPECT_FLOAT_EQ(chip->getAlpha(), 1.0f);
}

TEST_F(AIChatComponentTest, UnderReduceMotionChipsOnlyFade) {
    MotionRig rig(synth::ui::AnimationMode::reduced);
    rig.start({MotionRig::pinned("Bass"), MotionRig::pinned("Lead")});
    rig.show({MotionRig::pinned("Bass"), MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    rig.row->stepChangeForTesting(0.5f);
    EXPECT_EQ(rig.chip(2).getY(), 0) << "an added chip does not slide";
    EXPECT_GT(rig.chip(2).getAlpha(), 0.0f);
    EXPECT_LT(rig.chip(2).getAlpha(), 1.0f);
    rig.row->stepChangeForTesting(1.0f);

    rig.show({MotionRig::pinned("Lead"), MotionRig::pinned("Pad")});
    EXPECT_GE(rig.row->leavingCount(), 1);
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ(rig.chip(i).getX(), i * (kWidth + ChatChipRow::kChipGap)) << "nothing glides";
        EXPECT_FLOAT_EQ(rig.chip(i).getAlpha(), 0.0f) << "it fades in at its new place";
    }
}
