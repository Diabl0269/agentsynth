#pragma once

#include "UI/Layout/IconButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// HeaderMoreButton.h: the overflow button of the piano roll's and the drum machine's headers. Message thread only.
namespace synth::ui {

/** The end of a narrow clip editor header: a dots button whose menu holds the controls that do not fit, so none is
 *  silently gone. Shown only while the header lays it out. Return opens it; Space stays the transport's. */
class HeaderMoreButton final : public IconButton {
public:
    HeaderMoreButton();

    /** Fills the menu at each press with the controls that are off the header. */
    std::function<void(juce::PopupMenu&)> fill;

    /** 0 to 1: shows the dot of a suggested control that sits in the menu. */
    void setSuggested(float amount);

    bool keyPressed(const juce::KeyPress& key) override;
    void paintOverChildren(juce::Graphics& g) override;
    /** The menu a press opens, for tests (showMenuAsync does not run headlessly). */
    juce::PopupMenu buildMenu() const;
    float suggestedForTest() const noexcept { return suggested_; }

private:
    float suggested_ = 0.0f;
};

} // namespace synth::ui
