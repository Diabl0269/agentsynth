#pragma once

// The small live waveform shown beside a cable being looked at: a tooltip-styled box with the cable's name over the
// card scope's own drawing (ScopeComponent), fed by the engine's cable probe. docs/layout/cables.md#cable-scope.

#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/ModuleViews/ScopeComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

class CableScopePopup
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    static constexpr int kWidth = 168;
    static constexpr int kHeight = 84;

    /** Starts hidden. `ring` must outlive it. */
    explicit CableScopePopup(VisualBuffer& ring);

    /** The cable's source as the box names it ("LFO 1 . CV"). */
    void setCaption(const juce::String& caption);
    /** Fades in or out (FadeVisibility). */
    void setShown(bool shown);
    /** Shown or fading in. */
    bool isShown() const { return fade_.isShown(); }

    /** Where the box goes in `area` (the view) for a cable looked at at `at`: above it, or below when there is no room,
     *  clear of `avoid` when that leaves it a place. */
    static juce::Rectangle<int> placeAt(juce::Point<int> at, juce::Rectangle<int> area,
                                        const std::vector<juce::Rectangle<int>>& avoid = {});

    /** For a cable looked at without a pointer: beside the first of `spots` (points on the wire, best first; never
     *  empty) that is in view and not behind `panel`; when the whole wire is behind it, past the panel's edge. */
    static juce::Rectangle<int> placeAlong(const std::vector<juce::Point<int>>& spots, juce::Rectangle<int> area,
                                           juce::Rectangle<int> panel);

    /** The waveform itself. */
    ScopeComponent& scope() noexcept { return scope_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
    void addTestModeState(juce::DynamicObject& into) const override;

private:
    VisualBuffer& ring_;
    juce::String caption_;
    ScopeComponent scope_;
    FadeVisibility fade_{this}; // last: it animates the finished box
};

} // namespace synth::ui
