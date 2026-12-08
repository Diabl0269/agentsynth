#pragma once

// The on-card layout editor's bar: Preset and Apply to (each opens a menu the editor builds), then Cancel and Done,
// drawn as a tab on the card's top edge (CardLayoutEditTab), which slides out from behind it.
// docs/layout/module-card-layout.md#editing-a-layout.

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class CardLayoutEditBar final : public juce::Component {
public:
    static constexpr int kButtonHeight = 22;
    /** How far the bar reaches below the card's top edge, covering under the tab every line the card draws there:
     *  its body outline (kCardBodyInset in) and the selection's inner ring. */
    static constexpr int kJoin = 5;
    /** The tab above the card's top edge, then the join. */
    static constexpr int kTabHeight = 30;
    static constexpr int kHeight = kTabHeight + kJoin;
    static constexpr float kCornerRadius = 10.0f;
    static constexpr int kButtonWidth = 56;
    static constexpr int kPresetWidth = 52;
    static constexpr int kApplyToWidth = 60;
    static constexpr int kGap = 6;
    /** The bar's width with all four buttons in it: it fits the narrowest card with the editor's margins. */
    static constexpr int kMinWidth = kPresetWidth + kApplyToWidth + kButtonWidth * 2 + kGap * 3 + 16;

    CardLayoutEditBar();

    std::function<void()> onPreset;
    std::function<void()> onApplyTo;
    std::function<void()> onCancel;
    std::function<void()> onDone;

    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;

    juce::TextButton& getPresetButton() noexcept { return preset_; }
    juce::TextButton& getApplyToButton() noexcept { return applyTo_; }
    juce::TextButton& getCancelButton() noexcept { return cancel_; }
    juce::TextButton& getDoneButton() noexcept { return done_; }

private:
    juce::TextButton preset_{"Preset"};
    juce::TextButton applyTo_{"Apply to"};
    juce::TextButton cancel_{"Cancel"};
    juce::TextButton done_{"Done"};
};

/** The room above the card the bar slides in: it clips the bar at the card's top edge, draws the tab's outline (the
 *  card's accent outline carried round the tab, open under it) and its glow. Only the bar answers the mouse. The bar
 *  must outlive it. */
class CardLayoutEditTab final : public juce::Component {
public:
    /** Room above the tab for its glow. */
    static constexpr int kGlow = 16;
    /** From the top of this component to the card's top edge. */
    static constexpr int kRoom = kGlow + CardLayoutEditBar::kTabHeight;
    static constexpr int kHeight = kRoom + CardLayoutEditBar::kJoin;
    static constexpr float kGlowAlpha = 0.45f;
    static constexpr float kStroke = 1.5f;

    explicit CardLayoutEditTab(CardLayoutEditBar& bar);

    /** 0: the bar is wholly behind the card's top edge; 1: the tab stands on it. */
    void setShown(float shown);
    float getShown() const noexcept { return shown_; }
    /** Where the bar stands once the tab is fully out (this component's pixels). */
    juce::Rectangle<int> restingBarBounds() const;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    juce::Path outline() const;

    CardLayoutEditBar& bar_;
    float shown_ = 1.0f;
};

} // namespace synth::ui
