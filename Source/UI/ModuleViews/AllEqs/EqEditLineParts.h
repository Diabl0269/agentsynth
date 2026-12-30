// EqEditLineParts.h -- the two kinds of control on the line above the All EQs curve: its buttons and a compared
// channel's chip with the cross that unticks it.
#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** A button of the line. Its text is the button text; idealWidth() follows it. */
class EqLineButton : public juce::Button {
public:
    enum class Style {
        Name,   // the edited EQ: accent border and fill
        Filled, // Pick tracks, + Track, Swap
        Bare    // +N
    };
    enum class Icon { None, Compare, Swap };

    EqLineButton(const juce::String& componentId, Style style);

    void setIcon(Icon icon) { icon_ = icon; }
    void setChevron(bool chevron) { chevron_ = chevron; }
    /** The EQ card's tighter cut: 11.5 px words, 8 px sides, and words that a narrowing button clips, not elides. */
    void setCompact() { compact_ = true; }
    /** How far a Filled button shows the accent border and fill of "something is on", 0 to 1. */
    void setLit(float amount);
    float lit() const noexcept { return lit_; }
    /** Off: it shows and reads, and takes neither presses nor the keyboard (the name while the list is shown). */
    void setPressable(bool pressable);
    bool isPressable() const noexcept { return pressable_; }
    int idealWidth() const;

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    juce::Font font() const;

    const Style style_;
    Icon icon_ = Icon::None;
    bool chevron_ = false;
    bool pressable_ = true;
    bool compact_ = false;
    float lit_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqLineButton)
};

/** One compared channel: dot, name and a cross. */
class EqLineChip : public juce::Component {
public:
    explicit EqLineChip(const juce::String& strip);

    /** An empty name keeps the last one: a channel on its way out has none any more. */
    void setChannel(const juce::String& name, juce::Colour colour);
    const juce::String& name() const noexcept { return name_; }
    juce::Button& removeButton() noexcept;
    int idealWidth() const;

    std::function<void()> onRemove;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class Cross;

    std::unique_ptr<juce::Button> cross_;
    juce::String name_;
    juce::Colour colour_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EqLineChip)
};

} // namespace synth::ui
