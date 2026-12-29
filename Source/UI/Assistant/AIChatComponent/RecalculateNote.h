#pragma once

#include "SelectableChatText.h"
#include "ThinkingDots.h"
#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The note about an edit made while the AI was working: quiet under the thinking line ("You can keep working..."), and
// inside an edit plan card with Recalculate and its price. Its owner fades it, gives it heightFor(), and moves it by
// slideFor(). Recalculate is a Tab stop; the price is its description.
class RecalculateNote : public juce::Component {
public:
    enum class Kind { waiting, unusable, usable, recalculating };
    static constexpr int kSlide = 8;

    RecalculateNote();
    ~RecalculateNote() override;

    std::function<void()> onRecalculate;

    /** Says `text` to a screen reader. */
    static void announce(const juce::String& text);
    static juce::String lastAnnouncementForTest();

    /** `price` empty (a local model) shows none. */
    void setContent(Kind kind, const juce::String& line, const juce::String& price, const juce::String& priceTooltip);
    Kind kind() const { return kind_; }
    const juce::String& line() const { return line_; }
    int heightFor(int width) const;
    void setColours(const synth::theme::Colors& colours);

    /** How far below its place the note sits at fade `progress` (0 to 1); 0 under Reduce Motion, which only fades. */
    static int slideFor(float progress);

    void resized() override;
    void paint(juce::Graphics& g) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    juce::String price() const { return price_.getText(); }
    /** Recalculate takes the keyboard, when it is on screen. */
    void focusButton() {
        if (button_.isShowing())
            button_.grabKeyboardFocus();
    }

    juce::TextButton& buttonForTesting() { return button_; }
    juce::Label& priceForTesting() { return price_; }

private:
    bool offers() const { return kind_ == Kind::unusable || kind_ == Kind::usable; }
    juce::Font font() const;
    int textHeight(int width) const;

    Kind kind_ = Kind::waiting;
    juce::String line_;
    juce::Colour fill_, border_;
    SelectableChatText text_;
    juce::TextButton button_{"Recalculate"};
    juce::Label price_;
    juce::VBlankAnimatorUpdater updater_{this};
    ThinkingDots dots_;
};

} // namespace synth
