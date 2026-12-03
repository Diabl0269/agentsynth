#pragma once

#include "UI/Layout/SpaceClaimingButton.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The finished song card's Play button: a round accent button with a play triangle, glowing in the accent while the
// Studio glow is on. A press (a click, Space or Return with the button focused) plays the song from the start.
class SongPlayButton : public synth::ui::SpaceClaimingButton<juce::Button> {
public:
    static constexpr int kSize = 32;

    SongPlayButton();
    void paintButton(juce::Graphics& g, bool hot, bool down) override;
};

} // namespace synth
