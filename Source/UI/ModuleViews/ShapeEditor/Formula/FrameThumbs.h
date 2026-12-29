#pragma once

// FrameThumbs.h -- a small line picture of each frame of a drawn wavetable, worked out once per frame and kept while
// the frame is on show. The frame strip and the stacked picture draw from it.
#include "Modules/WavetableOscillatorModule/DrawnTable.h"
#include <juce_graphics/juce_graphics.h>
#include <unordered_map>

namespace synth::ui {

class FrameThumbs {
public:
    static constexpr int kPoints = 64;

    /** kPoints values from -1 to 1, first to last. */
    const std::vector<float>& of(const wavetable::FramePtr& frame);
    /** Forgets every frame but these. */
    void keepOnly(const std::vector<wavetable::FramePtr>& frames);

    static juce::Path path(const std::vector<float>& values, juce::Rectangle<float> area);

private:
    std::unordered_map<wavetable::FramePtr, std::vector<float>> made_;
};

} // namespace synth::ui
