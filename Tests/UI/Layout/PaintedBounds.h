#pragma once

#include <algorithm>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// What a control really paints, measured in pixels: `root` painted with it and without it.
namespace synth::test {

inline juce::Image paintedTop(juce::Component& root, int height) {
    juce::Image img(juce::Image::ARGB, root.getWidth(), height, true, juce::SoftwareImageType());
    juce::Graphics g(img);
    root.paintEntireComponent(g, false);
    return img;
}

// The smallest box holding every pixel that differs between `a` and `b`; empty when none does.
inline juce::Rectangle<int> changedBounds(const juce::Image& a, const juce::Image& b) {
    int left = a.getWidth(), top = a.getHeight(), right = -1, bottom = -1;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
    return right < 0 ? juce::Rectangle<int>()
                     : juce::Rectangle<int>::leftTopRightBottom(left, top, right + 1, bottom + 1);
}

// Everything `control` paints in the top `height` rows of `root` while `mark` is on (a ring), in root's coordinates.
inline juce::Rectangle<int> paintedBounds(juce::Component& root, juce::Component& control, int height,
                                          const std::function<void(bool)>& mark) {
    mark(true);
    const auto with = paintedTop(root, height);
    mark(false);
    control.setAlpha(0.0f); // still laid out and visible to the layout, but paints nothing
    const auto without = paintedTop(root, height);
    control.setAlpha(1.0f);
    return changedBounds(with, without);
}

} // namespace synth::test
