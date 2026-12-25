#pragma once

#include "UI/Layout/FocusRegion.h"
#include "UI/Layout/UIAnimation.h"

namespace synth::ui {

// A focus-region root whose outline eases out (110 ms, 80 ms under Reduce Motion, ShownFade in UIAnimation.h) instead
// of popping when the keys go elsewhere (a popover opening over the panel takes them). It appears at once, as every
// other root's does: the keys arriving must show their landing in the first frame. Member of the root; its
// paintOverChildren calls `paint`. The fade starts from that paint, which MainComponent triggers on every focus change
// (see above), so the first frame of a fade-out is still the full outline.
class FocusRegionOutlineFade {
public:
    explicit FocusRegionOutlineFade(juce::Component& root)
        : root_(root)
        , fade_(root) {
        fade_.onFrame = [this] { root_.repaint(); };
    }

    void paint(juce::Graphics& g) {
        const float want = (root_.hasKeyboardFocus(true) || regionOutlinesShownForTest()) ? 1.0f : 0.0f;
        if (want != wanted_) {
            wanted_ = want;
            if (want > 0.0f)
                fade_.jumpTo(1.0f);
            else
                fade_.fadeTo(0.0f, kOutMs, [](float t) { return t; });
        }
        paintFocusRegionOutline(root_, g, fade_.alpha());
    }

    ShownFade& fadeForTest() { return fade_; }

private:
    static constexpr double kOutMs = 110.0;
    juce::Component& root_;
    ShownFade fade_;
    float wanted_ = 0.0f;
};

} // namespace synth::ui
