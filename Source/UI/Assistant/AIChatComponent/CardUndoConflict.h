#pragma once

#include "CardUndoState.h"
#include "SelectableChatText.h"
#include "UI/Layout/TextLinkButton.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The question a card asks when an Undo would overwrite a setting the user moved by hand after the change:
// "Undo this change? / You moved Filter 1 cutoff after this change. / Undo the rest and keep yours, or put everything
// back?" with Cancel (a link), "Undo, keep mine" (outlined) and "Undo all" (accent). Owned by the card, which fades it
// in and out and gives it the height heightFor() says. Each button is a Tab stop in that order.
class CardUndoConflict : public juce::Component {
public:
    CardUndoConflict();

    std::function<void()> onCancel, onKeepMine, onUndoAll;

    // Words the question for these places (the first few named, then a count).
    void setConflicts(const std::vector<planrevert::Conflict>& conflicts);
    void applyColours(const juce::Component& themed);
    int heightFor(int width) const;
    // Puts the keyboard on the first button (Cancel), so the question is answered from where Undo was pressed.
    void focusFirstButton();
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override; // Escape is Cancel

private:
    SelectableChatText titleText, bodyText, askText;
    synth::ui::TextLinkButton cancelButton{"Cancel", juce::Justification::centredLeft,
                                           synth::ui::TextLinkRole::Secondary};
    juce::TextButton keepMineButton, undoAllButton;
    juce::String body, ask;
};

} // namespace synth
