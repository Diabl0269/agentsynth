#pragma once

#include "UI/Theme/Theme.h"
#include <juce_graphics/juce_graphics.h>
#include <vector>

// The 1 px edge of a button, combo box or mixer strip: docs/layout/theming.md#buttons.
namespace synth::theme {

/** The edge colour of a control whose own fill is `fill`: 3:1 (WCAG 1.4.11) against every surface a control sits on
 *  (window, canvas, panel, raised panel, selected strip) and every colour in `alsoOn`, and against `fill` too where one
 *  colour can do both. A lit fill that already stands out from all of those is its own edge. */
juce::Colour controlEdge(const Colors& colours, juce::Colour fill, const std::vector<juce::Colour>& alsoOn = {});

} // namespace synth::theme
