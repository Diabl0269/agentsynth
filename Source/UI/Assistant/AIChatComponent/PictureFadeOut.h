#pragma once

#include "UI/Layout/FadeVisibility.h"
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

    void show(juce::Image was) {
        was_ = std::move(was);
        fade_.snapTo(true);
        toFront(false);
        repaint();
        fade_.setShown(false);
    }

    void paint(juce::Graphics& g) override { g.drawImage(was_, getLocalBounds().toFloat()); }

private:
    juce::Image was_;
    synth::ui::FadeVisibility fade_{this};
};

} // namespace synth
