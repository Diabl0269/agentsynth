#pragma once

// The on-card layout editor's bar: Preset and Apply to (each opens a menu the editor builds) or a macro face's
// Rows / Columns switch and Header button, then Cancel and Done,
// drawn as a chip floating above the card's top edge (CardLayoutEditTab), which grows out of that edge and shrinks back
// into it (the shared grow of PopupMotion).
// docs/layout/module-card-layout.md#editing-a-layout.

#include "OnCardLayoutSource.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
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
    static constexpr int kArrangeWidth = 124;
    /** A face of several modules on the narrowest card has the switch and three buttons: they stand closer there. */
    static constexpr int kNarrowHeaderWidth = 54;
    static constexpr int kNarrowCancelWidth = 52;
    static constexpr int kNarrowDoneWidth = 42;
    static constexpr int kNarrowGap = 4;
    static constexpr int kGap = 6;
    /** The bar's width with all four buttons in it: it fits the narrowest card with the editor's margins. */
    static constexpr int kMinWidth = kPresetWidth + kApplyToWidth + kButtonWidth * 2 + kGap * 3 + 16;

    CardLayoutEditBar();

    std::function<void()> onPreset;
    std::function<void()> onApplyTo;
    std::function<void()> onHeader;
    std::function<void()> onCancel;
    std::function<void()> onDone;
    std::function<void(FaceArrangement)> onArrange;

    /** Hides Preset and Apply to, leaving Cancel and Done (a folded macro's face). */
    void setScopeButtonsShown(bool shown);
    /** The Header button left of Cancel (a folded macro's face): it opens the title strip's choices. */
    void setHeaderShown(bool shown);
    /** The Rows / Columns switch left of Header (a face of several modules). */
    void setArrangeShown(bool shown);
    /** Lights the side the face stands in; none lights neither. */
    void setArrangement(std::optional<FaceArrangement> arrangement);
    /** Every button now shown, with its gaps: wider than the narrowest card's margins once the switch is there. */
    int preferredWidth() const;

    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;

    juce::TextButton& getPresetButton() noexcept { return preset_; }
    juce::TextButton& getApplyToButton() noexcept { return applyTo_; }
    juce::TextButton& getCancelButton() noexcept { return cancel_; }
    juce::TextButton& getDoneButton() noexcept { return done_; }
    juce::TextButton& getHeaderButton() noexcept { return header_; }
    CardSegmentedSwitch& getArrangeSwitch() noexcept { return arrange_; }

private:
    void showPart(juce::Component& part, bool shown);

    juce::TextButton preset_{"Preset"};
    juce::TextButton applyTo_{"Apply to"};
    CardSegmentedSwitch arrange_{"Arrange", {"Rows", "Columns"}};
    juce::TextButton header_{"Header"};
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
    /** From the top of this component to the card's top edge, which is its height. */
    static constexpr int kRoom = kGlow + CardLayoutEditBar::kHeight + kCardGap;
    static constexpr float kGlowAlpha = 0.45f;

    explicit CardLayoutEditTab(CardLayoutEditBar& bar);

    /** The bar's size as a fraction of its resting size (1 = at rest, a little over 1 at the end of the grow's
     *  overshoot): the bar and its glow scale about the bottom centre of the card's top edge, so it grows out of that
     *  edge and shrinks back into it. The fade itself is the owner's. */
    void setGrow(float scale);
    float getGrow() const noexcept { return grow_; }
    /** Where the bar stands once it is fully in (this component's pixels). */
    juce::Rectangle<int> restingBarBounds() const;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    CardLayoutEditBar& bar_;
    float grow_ = 1.0f;
};

} // namespace synth::ui
