// AIChatComponentEditWatchInputTests.cpp -- the note about an edit made meanwhile without a mouse or with less motion
// (docs/ai/edit-while-thinking.md): what a screen reader is told, Tab and Enter on Recalculate, and Reduce Motion.

#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AIChatComponentTestFixture.h"
#include "EditWatchRig.h"

using namespace edit_watch_rig;

TEST_F(AIChatComponentTest, TheWaitingNoteAndTheOfferAreSaidToAScreenReader) {
    WatchRig t;
    t.ask();
    t.turn(t.filter, "cutoff", 5000.0);
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.note(true) != nullptr; }));
    EXPECT_EQ(RecalculateNote::lastAnnouncementForTest(), t.note(true)->line());
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(RecalculateNote::lastAnnouncementForTest(), t.line());
    EXPECT_TRUE(t.line().contains("Filter")) << t.line();
}

TEST_F(AIChatComponentTest, TabReachesRecalculateAndEnterPressesIt) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere())
        GTEST_SKIP() << "needs a display and a native window for real key delivery";
    namespace keys = synth::test::real_keys;
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    WatchRig t;
    juce::Component host;
    host.setSize(400, 700);
    host.addAndMakeVisible(*t.rig.chat);
    host.addToDesktop(0);
    host.setVisible(true);
    struct Off {
        juce::Component& h;
        ~Off() { h.removeFromDesktop(); }
    } offDesktop{host};

    t.ask();
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    ASSERT_NE(t.note(), nullptr);
    auto& field = t.rig.chat->getInputFieldForTesting();
    ASSERT_TRUE(keys::takeFocus(field)) << "the caret is in the field";

    auto* recalculate = &t.note()->buttonForTesting();
    juce::StringArray visited;
    for (int i = 0; i < 30 && juce::Component::getCurrentlyFocusedComponent() != recalculate; ++i) {
        keys::deliver(field, juce::KeyPress(juce::KeyPress::tabKey));
        auto* now = juce::Component::getCurrentlyFocusedComponent();
        visited.add(now != nullptr ? now->getTitle() : juce::String("none"));
    }
    ASSERT_EQ(juce::Component::getCurrentlyFocusedComponent(), recalculate) << visited.joinIntoString(", ");
    EXPECT_TRUE(keys::deliver(*recalculate, keys::kReturn).handled);
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.provider->requests.size() == 2u; }));
}

// Both places the note sits in: under the thinking row, then inside the card.
TEST_F(AIChatComponentTest, UnderReduceMotionTheNoteFadesAndNeverSlides) {
    for (const bool reduced : {false, true}) {
        SCOPED_TRACE(reduced ? "Reduce Motion" : "full motion");
        FadeAnimateGuard animate(reduced ? synth::ui::AnimationMode::reduced : synth::ui::AnimationMode::full);
        WatchRig t;
        const auto slides = [&](bool waiting) {
            auto* note = t.note(waiting);
            ASSERT_NE(note, nullptr);
            const int start = note->getY();
            EXPECT_FLOAT_EQ(note->getAlpha(), 0.0f) << "not there in one frame";
            synth::ui::FadeVisibility::stepAllForTest(0.5f);
            EXPECT_GT(note->getAlpha(), 0.0f);
            EXPECT_LT(note->getAlpha(), 1.0f);
            synth::ui::FadeVisibility::stepAllForTest(1.0f);
            EXPECT_FLOAT_EQ(note->getAlpha(), 1.0f);
            EXPECT_EQ(start - note->getY(), reduced ? 0 : RecalculateNote::kSlide);
        };
        t.ask();
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        t.turn(t.filter, "cutoff", 5000.0);
        ASSERT_TRUE(synth::test::waitUntil([&] { return t.note(true) != nullptr; }));
        slides(/*waiting=*/true);
        t.deleteModule(t.filter);
        t.answer(t.filterPlan());
        slides(/*waiting=*/false);
    }
}
