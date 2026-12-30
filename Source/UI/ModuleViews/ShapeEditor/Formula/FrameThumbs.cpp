#include "FrameThumbs.h"
#include <algorithm>

namespace synth::ui {

const std::vector<float>& FrameThumbs::of(const wavetable::FramePtr& frame) {
    auto& values = made_[frame];
    if (values.empty()) {
        const auto cycle = frame->cycle();
        for (int i = 0; i < kPoints; ++i)
            values.push_back(cycle[(size_t)i * (cycle.size() - 1) / (size_t)(kPoints - 1)]);
    }
    return values;
}

void FrameThumbs::keepOnly(const std::vector<wavetable::FramePtr>& frames) {
    std::erase_if(
        made_, [&](const auto& entry) { return std::find(frames.begin(), frames.end(), entry.first) == frames.end(); });
}

juce::Path FrameThumbs::path(const std::vector<float>& values, juce::Rectangle<float> area) {
    juce::Path p;
    for (size_t i = 0; i < values.size(); ++i) {
        const juce::Point<float> at(area.getX() + area.getWidth() * (float)i / (float)(values.size() - 1),
                                    area.getCentreY() - 0.5f * area.getHeight() * values[i]);
        i == 0 ? p.startNewSubPath(at) : p.lineTo(at);
    }
    return p;
}

} // namespace synth::ui
