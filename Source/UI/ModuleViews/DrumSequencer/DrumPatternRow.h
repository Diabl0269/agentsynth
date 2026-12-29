#pragma once

#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/**
 * The Drum Sequencer's eight pattern slots: the picked one is lit, one with no hits is faint, and the one that plays
 * has an outline (it differs from the picked one until the playing pattern ends, and while a cable picks). One Tab
 * stop: Left, Right, Home and End move, Return picks. docs/modules/drum-sequencer.md#the-card.
 */
class DrumPatternRow
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    static constexpr int kSlots = 8;
    static constexpr int kSlotSize = 24;
    static constexpr int kSlotGap = 2;
    static constexpr int kWidth = kSlots * kSlotSize + (kSlots - 1) * kSlotGap;

    DrumPatternRow();
    ~DrumPatternRow() override;

    /** The picked slot, the one that plays (-1 for none), and a bit for each slot that holds hits. */
    void setState(int picked, int playing, int filledMask);
    int getPicked() const noexcept { return picked_; }
    int getPlaying() const noexcept { return playing_; }
    int getFocusedSlot() const noexcept { return focused_; }
    juce::Rectangle<int> slotBounds(int slot) const noexcept;

    /** A click or Return on a slot. */
    std::function<void(int slot)> onPick;

    juce::String getTooltip() override;
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int slotAt(juce::Point<int> p) const noexcept;
    void moveTo(int slot);
    juce::String describe(int slot) const;

    int picked_ = 0;
    int leaving_ = -1; // the slot the light is fading off
    int playing_ = -1;
    int filled_ = 0;
    int focused_ = 0;
    int hovered_ = -1;
    float lit_ = 1.0f; // how far the light has reached the picked slot
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver litAnim_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumPatternRow)
};

} // namespace synth::ui
