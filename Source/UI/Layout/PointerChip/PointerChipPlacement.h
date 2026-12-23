#pragma once

#include <juce_graphics/juce_graphics.h>

// PointerChipPlacement.h -- where a chip that rides beside the mouse pointer goes. A pure function, so both Draw
// surfaces (the shape windows' pen and the timeline lane's Draw box) follow one rule.
namespace synth::ui {

struct PointerChipPlacement {
    juce::Rectangle<int> bounds;
    /** Which of the candidate places was taken (0 = down-right); a change of it is a flip. */
    int spot = 0;
};

/** Places a chip of `size` for the pointer at `pointer`: down-right of it, else flipped up or left, else beside
 *  `avoid` (the previewed wave), always inside `area` and never over `avoid` or `cursor` (the pointer's own picture)
 *  while any place allows that; otherwise the place covering least. All in the same whole-pixel coordinates. */
PointerChipPlacement placePointerChip(juce::Point<int> size, juce::Point<int> pointer, juce::Rectangle<int> cursor,
                                      juce::Rectangle<int> avoid, juce::Rectangle<int> area);

} // namespace synth::ui
