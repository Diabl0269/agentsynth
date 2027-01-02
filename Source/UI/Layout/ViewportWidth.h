#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** Lays out a viewport's content at the viewport's visible width. `layoutAt(width)` places the rows and gives the
 *  content its size; a new height can bring the vertical scrollbar up or take it away, which changes that width, so the
 *  layout runs again until the width it used is the one on screen. Every list sized to its viewport goes through here
 *  (ViewportWidthTests scans for a width read anywhere else). */
template <class LayoutAt>
void layoutAtVisibleWidth(juce::Viewport& viewport, LayoutAt&& layoutAt) {
    constexpr int kMostPasses = 3; // rows that get taller as they narrow can need a third; never loop on
    int width = juce::jmax(0, viewport.getMaximumVisibleWidth());
    for (int pass = 0; pass < kMostPasses; ++pass) {
        layoutAt(width);
        const int settled = juce::jmax(0, viewport.getMaximumVisibleWidth());
        if (settled == width)
            return;
        width = settled;
    }
}

} // namespace synth::ui
