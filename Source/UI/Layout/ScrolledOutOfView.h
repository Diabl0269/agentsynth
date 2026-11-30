#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** True when an ancestor's bounds clip `component` away entirely: a card panned off the canvas, or one outside any
 *  scrolled or zoomed view. A display that is out of view skips its per-tick work (`rendering.md`, "Animations skip
 *  what is out of view") and catches up on the first tick after it is back, so nothing off screen costs a frame.
 *  A component with no parent, or one whose ancestors have not been laid out yet (an empty box), is never clipped.
 *  Defined in `EdgeScrollPump.cpp`. A wide header declares it itself instead of including this one (header reach). */
bool isScrolledOutOfView(const juce::Component& component);

} // namespace synth::ui
