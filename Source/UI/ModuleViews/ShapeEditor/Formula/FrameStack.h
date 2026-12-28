#pragma once

// FrameStack.h -- a drawn wavetable at a glance: its frames one behind the other, the one being drawn bright and at
// the front. A picture only; the strip beside it is where frames are chosen.
#include "FrameThumbs.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class FrameStack final : public juce::Component {
public:
    FrameStack();
    void setFrames(std::vector<wavetable::FramePtr> frames, int selected);
    void paint(juce::Graphics& g) override;

private:
    static constexpr int kMostDrawn = 16;

    FrameThumbs thumbs_;
    std::vector<wavetable::FramePtr> frames_;
    int selected_ = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FrameStack)
};

} // namespace synth::ui
