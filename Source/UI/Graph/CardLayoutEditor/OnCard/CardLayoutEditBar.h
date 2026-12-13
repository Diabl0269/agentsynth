#pragma once

// The on-card layout editor's bar: Preset and Apply to (each opens a menu the editor builds), then Cancel and Done,
// drawn as a chip floating above the card's top edge (CardLayoutEditTab), which fades in with a small rise.
// docs/layout/module-card-layout.md#editing-a-layout.

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class CardLayoutEditBar final : public juce::Component {
public:
    static constexpr int kButtonHeight = 22;
    static constexpr int kHeight = 30;
    static constexpr float kCornerRadius = 10.0f;
    static constexpr float kStroke = 1.5f;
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

    /** Hides Preset and Apply to, leaving Cancel and Done (a folded macro's face). */
    void setScopeButtonsShown(bool shown);
    /** kMinWidth, or just Cancel and Done's. */
    int preferredWidth() const;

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

/** The room above the card the bar floats in: it places the bar and draws its glow, which fades out before the card's
 *  top edge and this component's sides. Only the bar answers the mouse. The bar must outlive it. */
class CardLayoutEditTab final : public juce::Component {
public:
    /** Room above the bar for its glow. */
    static constexpr int kGlow = 16;
    /** Between the bar's foot and the card's top edge. */
    static constexpr int kCardGap = 4;
    /** How far the bar rises while it fades in: never more than the gap, so it never overlaps the card. */
    static constexpr int kRise = kCardGap;
    /** From the top of this component to the card's top edge, which is its height. */
    static constexpr int kRoom = kGlow + CardLayoutEditBar::kHeight + kCardGap;
    static constexpr float kGlowAlpha = 0.45f;

    explicit CardLayoutEditTab(CardLayoutEditBar& bar);

    /** 0: the bar stands kRise below its place; 1: at rest. The fade itself is the owner's. */
    void setShown(float shown);
    float getShown() const noexcept { return shown_; }
    /** Where the bar stands once it is fully in (this component's pixels). */
    juce::Rectangle<int> restingBarBounds() const;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    CardLayoutEditBar& bar_;
    float shown_ = 1.0f;
};

} // namespace synth::ui
