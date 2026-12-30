// EQSuggestControls.h -- the Suggest button and the row of a suggestion, which outlive the EQ they work on: the toolbar
// keeps them and every EQSuggest borrows them. docs/layout/visualizers.md#suggesting-bands.
#pragma once

#include "EQSuggestBar.h"
#include "EQSuggestButton.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>

namespace synth::ui {

/** Whoever lays this out adds `button` and `bar` as children; both stay where they are while EQSuggests come and go. */
struct EQSuggestControls {
    /** The row and the space above it. */
    static constexpr int kBarRoom = EQSuggestBar::kHeight + 6;

    EQSuggestControls();

    /** Slides the row in or out. A row holding the keys hands them to the button first. */
    void showBar(bool shown);
    /** How much height the row takes now. */
    int barRoom() const;
    /** Lets go of everything an EQSuggest put on these and leaves the button idle and the row on its way out. */
    void release();

    EQSuggestButton button;
    EQSuggestBar bar;
    FadeVisibility barFade{&bar};
    /** barRoom() changed: lay out again. */
    std::function<void()> onBarRoomChanged;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQSuggestControls)
};

} // namespace synth::ui
