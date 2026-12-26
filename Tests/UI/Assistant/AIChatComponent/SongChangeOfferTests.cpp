// The box under a song card's steps where a change is offered: its words reach a screen reader once and whole, its
// buttons are real Tab stops that answer the question they were drawn for, and nothing in it is cut or pops.
#include "UI/Assistant/AIChatComponent/SongChangeOffer.h"
#include <gtest/gtest.h>

using synth::SongChangeOffer;
using synth::SongChangeOfferView;
using Action = SongChangeOfferView::Action;

namespace {

SongChangeOfferView offered() {
    SongChangeOfferView view;
    view.shown = true;
    view.serial = 4;
    view.request = "no keys, darker drop";
    view.rows = {{"Remove", "Keys"},
                 {"Add", "Choir"},
                 {"Redo", "The notes of Kit, Bass, Lead and a very long second lead name that needs two lines"},
                 {"Keep", "Pad, and every sound"}};
    view.primary = juce::String::fromUTF8("Change it \xC2\xB7 2 more uses");
    view.primaryTooltip = "Change the song and keep every part that still fits";
    view.secondary = "Keep as is";
    view.secondaryTooltip = "Drop this change";
    return view;
}

void lay(SongChangeOffer& box, int width) { box.setSize(width, box.heightFor(width)); }

} // namespace

TEST(SongChangeOffer, SaysEveryRowAndButtonInOrder) {
    const auto spoken = offered().spoken();
    int at = -1;
    for (const char* part : {"Remove", "Keys", "Add", "Choir", "Redo", "Keep"}) {
        const int found = spoken.indexOf(juce::jmax(0, at), part);
        EXPECT_GE(found, 0) << part << " in: " << spoken;
        at = found;
    }
}

TEST(SongChangeOffer, APressAnswersTheQuestionThatIsShown) {
    SongChangeOffer box;
    box.setView(offered());
    lay(box, 300);
    std::vector<std::pair<int, Action>> pressed;
    box.onAction = [&](int serial, Action action) { pressed.push_back({serial, action}); };
    box.buttonForTesting(Action::primary).onClick();
    box.buttonForTesting(Action::secondary).onClick();
    ASSERT_EQ(pressed.size(), 2u);
    EXPECT_EQ(pressed[0], (std::pair<int, Action>{4, Action::primary}));
    EXPECT_EQ(pressed[1], (std::pair<int, Action>{4, Action::secondary}));
}

TEST(SongChangeOffer, ButtonsAreTabStopsWithATooltipAndFitAtEveryChatWidth) {
    for (const int width : {220, 300, 420}) {
        SongChangeOffer box;
        auto view = offered();
        view.middle = "Replace all";
        view.middleTooltip = "Drop what you changed";
        box.setView(view);
        box.setVisible(true);
        lay(box, width);
        juce::Rectangle<int> last;
        for (const auto action : {Action::primary, Action::middle, Action::secondary}) {
            auto& button = box.buttonForTesting(action);
            EXPECT_TRUE(button.isVisible());
            EXPECT_TRUE(button.getWantsKeyboardFocus());
            EXPECT_TRUE(button.getTooltip().isNotEmpty());
            EXPECT_TRUE(box.getLocalBounds().contains(button.getBounds())) << width;
            EXPECT_FALSE(button.getBounds().intersects(last)) << width;
            last = button.getBounds();
        }
    }
}

TEST(SongChangeOffer, ALongRowMakesTheBoxTaller) {
    SongChangeOffer box;
    box.setView(offered());
    EXPECT_GT(box.heightFor(220), box.heightFor(600)) << "the long Redo row wraps, never cut";
}

TEST(SongChangeOffer, AButtonWithNoWordsIsGoneAndADisabledOneStaysReadable) {
    SongChangeOffer box;
    auto view = offered();
    view.primaryEnabled = false;
    view.secondary = {};
    box.setView(view);
    lay(box, 300);
    EXPECT_TRUE(box.buttonForTesting(Action::primary).isVisible());
    EXPECT_FALSE(box.buttonForTesting(Action::primary).isEnabled());
    EXPECT_FALSE(box.buttonForTesting(Action::secondary).isVisible());
    EXPECT_FALSE(box.buttonForTesting(Action::middle).isVisible());
}
