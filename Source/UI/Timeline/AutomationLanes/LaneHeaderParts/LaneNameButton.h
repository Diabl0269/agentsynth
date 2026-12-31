#pragma once

#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class NameFade;

// The name on a timeline lane header (an automation lane's parameter, a mod lane's source) as a real button: a Tab stop
// with an accent ring, Return presses it at once (Space is the transport's), and its screen-reader name and tooltip say
// what a press does. It takes no mouse events of its own: the header that holds it handles the press so a drag from the
// name still reorders the lane, and tells the button when the pointer is over it (setHovered, a border in the accent
// colour) and when a click landed on it (triggerClick).
class LaneNameButton : public juce::Button {
public:
    LaneNameButton();
    ~LaneNameButton() override;

    /** Sets the name; the owner re-lays the button out at its new width (wire onPreferredWidthChanged). */
    void setName(const juce::String& text);
    /** The screen-reader name and the tooltip: what a press does ("Change source of LFO 1 on Cutoff"). */
    void setActionText(const juce::String& accessibleName, const juce::String& tooltip);
    /** The width the name needs at the button's font, padding included. */
    int getPreferredWidth() const;
    void setHovered(bool hovered);
    bool isHovered() const noexcept { return hovered_; }
    /** Lands a name change that is still fading. */
    void finishNameFade();

    /** Fires from setName when the name now needs a different width than before. */
    std::function<void()> onPreferredWidthChanged;

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool keyPressed(const juce::KeyPress& key) override;

    static constexpr int kPadding = 6; // px of space each side of the name inside the button
    static constexpr float kFontSize = 11.0f;

private:
    juce::Font font() const;

    std::unique_ptr<NameFade> fade_; // the name: a changed one fades out, then in
    FadeAmount hoverFade_{*this};    // the border: fades in and out with the hover
    bool hovered_ = false;
};

} // namespace synth::ui
