// EQHintLine.h -- the line under the EQ window's curve: what the mouse and keys do for the current selection,
// cross-fading as the selection changes, with an "All keys" link at its right end that opens the full list.
#pragma once

#include "EQCurveComponent.h"
#include "EQHints.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/UIAnimation.h"
#include <memory>

namespace synth::ui {

class EQHintLine
    : public juce::Component
    , private EQCurveComponent::Listener
    , private juce::ChangeListener
    , private juce::KeyListener {
public:
    static constexpr int kHeight = 22;
    static constexpr double kFadeMs = 130.0;

    /** `curve` must outlive this. Keys the open list does not use go to this line's parent. */
    explicit EQHintLine(EQCurveComponent& curve);
    ~EQHintLine() override;

    /** Re-reads the curve's ShortcutManager and follows its rebinds. Call after setting or changing it. */
    void followShortcuts();

    const EqHint& getHint() const noexcept { return shown_; }
    juce::Button& getAllKeysLink() noexcept { return *link_; }
    PopoverSlot& getKeyListSlot() noexcept { return keyList_; }
    /** How far the cross-fade to getHint() has run: 1 at rest. */
    float getFadeProgress() const noexcept { return progress_; }
    /** Tests: cross-fade as if on screen, and step its clock. */
    void forceAnimateForTest() noexcept { forceAnimate_ = true; }
    void stepFadeForTest(double ms) { fade_.stepForTest(ms); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void eqCurveChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    bool keyPressed(const juce::KeyPress& key, juce::Component* originating) override;
    using juce::Component::keyPressed;
    void show(EqHint next);
    void openKeyList();
    void paintHint(juce::Graphics& g, const EqHint& hint, float alpha) const;

    EQCurveComponent& curve_;
    juce::ChangeBroadcaster* watched_ = nullptr;
    EqHint shown_;
    EqHint leaving_;
    float progress_ = 1.0f;
    bool forceAnimate_ = false;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver fade_;
    int linkWidth() const;
    std::unique_ptr<juce::Button> link_;
    PopoverSlot keyList_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EQHintLine)
};

} // namespace synth::ui
