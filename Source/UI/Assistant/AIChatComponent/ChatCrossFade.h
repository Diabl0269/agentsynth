#pragma once

#include "UI/Layout/FadeVisibility.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// A picture of what was there (a notice), fading out over the reply that took its place while the reply fades in.
// A child of the message list, deleted with it on the next redraw; off screen or with motion off it lands at once.
class ChatCrossFade : public juce::Component {
public:
    ChatCrossFade(juce::Image was, juce::Component& incoming)
        : was_(std::move(was))
        , out_{this}
        , in_{&incoming} {
        setComponentID("chatCrossFade");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void start(juce::Component& incoming) {
        setVisible(true);
        incoming.setVisible(false);
        in_.setShown(true);
        out_.setShown(false);
    }
    void paint(juce::Graphics& g) override { g.drawImage(was_, getLocalBounds().toFloat()); }

private:
    juce::Image was_;
    synth::ui::FadeVisibility out_, in_;
};

} // namespace synth
