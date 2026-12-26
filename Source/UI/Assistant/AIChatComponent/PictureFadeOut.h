#pragma once

#include "UI/Layout/FadeVisibility.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// A picture of how a part looked before its content changed, laid over it and faded out, so the new content never
// replaces the old in one frame. Add it as the last child of the part; take the picture before changing the content.
class PictureFadeOut : public juce::Component {
public:
    PictureFadeOut() {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
        setVisible(false);
    }

    /** Called each frame of the fade, for an owner that fades its new content in or moves with it. */
    std::function<void()> onFrame;

    void show(juce::Image was) {
        fade_.onFrame = [this] {
            if (onFrame)
                onFrame();
        };
        was_ = std::move(was);
        fade_.snapTo(true);
        toFront(false);
        repaint();
        fade_.setShown(false);
    }

    /** How strongly the owner paints the new content under the fading picture, so the two cross-fade. */
    float incoming() const { return isVisible() ? 1.0f - fade_.progress() : 1.0f; }

    // At its own size: a part whose height changed must not stretch the old picture.
    void paint(juce::Graphics& g) override { g.drawImageAt(was_, 0, 0); }

private:
    juce::Image was_;
    synth::ui::FadeVisibility fade_{this};
};

} // namespace synth
