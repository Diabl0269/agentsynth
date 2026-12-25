// EQClashLabel.h -- one clash's name on the EQ window's plot, and the tip that explains it.
#pragma once

#include "EQCompareLabels.h"
#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** "Vocal, 2.6 kHz" in a pill with the clash's red edge and the channel's colour. A Tab stop. */
class EQClashLabel : public juce::Component {
public:
    explicit EQClashLabel(std::int64_t labelKey);

    static constexpr int kHeight = 20;
    /** Room around the pill for its ring. */
    static constexpr int kRingRoom = 3;
    static float widthFor(const juce::String& text);

    void show(const juce::String& text, juce::Colour channel, float hz, const juce::String& spoken);
    const juce::String& getText() const noexcept { return text_; }
    std::int64_t key() const noexcept { return key_; }
    float frequencyHz() const noexcept { return hz_; }

    std::function<void()> onAddBand;
    std::function<void(int direction)> onStep;
    std::function<void()> onHotChanged; // the pointer or the focus came or went

    void paint(juce::Graphics& g) override;
    bool hitTest(int x, int y) override;
    /** The pointer is on it. */
    bool isPointedAt() const noexcept { return pointedAt_; }
    void mouseEnter(const juce::MouseEvent&) override { setPointedAt(true); }
    void mouseExit(const juce::MouseEvent&) override { setPointedAt(false); }
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType) override { onHotChanged(); }
    void focusLost(FocusChangeType) override { onHotChanged(); }
    bool keyPressed(const juce::KeyPress& key) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void setPointedAt(bool now) {
        pointedAt_ = now;
        onHotChanged();
    }
    juce::Rectangle<float> pill() const { return getLocalBounds().toFloat().reduced((float)kRingRoom); }

    const std::int64_t key_;
    juce::String text_;
    juce::Colour channel_;
    float hz_ = 0.0f;
    bool pointedAt_ = false;
};

/** What a clash is, beside it. It takes no mouse and no focus. */
class EQClashTip : public juce::Component {
public:
    EQClashTip();
    static constexpr int kWidth = 200;

    /** Shows `text` beside `target`, inside the parent; an empty text hides it. */
    void say(const juce::String& text, juce::Rectangle<float> target);
    const juce::String& getText() const noexcept { return text_; }
    bool isShown() const { return tipFade_.isShown(); }
    void paint(juce::Graphics& g) override;

private:
    juce::TextLayout layoutFor(juce::Colour colour) const;
    juce::String text_;
    FadeVisibility tipFade_{this};
};

} // namespace synth::ui
