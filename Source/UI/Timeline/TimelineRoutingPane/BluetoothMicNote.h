#pragma once

#include "UI/Layout/FadeVisibility.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The routing pane's line under the audio Input row when every microphone on offer is Bluetooth: the same words as
// Settings > Audio, in the warning colour, fading in and out.
namespace synth::ui {

class BluetoothMicNote : public juce::Label {
public:
    BluetoothMicNote();

    /** Called on every fade frame, so the owner lays out again. */
    void onFadeFrame(std::function<void()> frame) { fade_.onFrame = std::move(frame); }
    void setShown(bool shown) { fade_.setShown(shown); }
    /** Places the note under `y` after `gap`, taking `share` and its own fade of the height; returns the next y. */
    int layoutBelow(int x, int y, int width, int gap, float share);

    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;

private:
    FadeVisibility fade_{this};
};

} // namespace synth::ui
