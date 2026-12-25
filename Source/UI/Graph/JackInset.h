#pragma once

// JackInset.h (docs/layout/module-card.md, "Jacks"): how far in from a card's own edge a jack's dot centre sits, and
// where its label starts. One number for both sides, so an input jack on the left and an output jack on the right
// are exactly the same distance from their edge; every place that paints, hit-tests, wires or previews a jack reads
// it from here (ModuleComponent::getPortCenter / getMidiPortCenter / paint, the hosted-outputs strip, the macro
// card's add-port hint and the drag ghost's estimatePortCenter), so the two sides cannot drift apart.

#include <juce_graphics/juce_graphics.h>

namespace synth::ui {

/** A jack dot's centre, in from the card edge it sits on (left edge for an input, right edge for an output). */
inline constexpr int kJackInset = 14;

/** The dot centre's x for an input (left edge) or an output (right edge) jack of a card `width` wide. */
constexpr int jackCentreX(int width, bool isInput) noexcept { return isInput ? kJackInset : width - kJackInset; }

/** The gap between a jack dot's edge (radius 5) and its label, the same on both sides. It leaves room for the keyboard
 *  focus ring (radius 10, stroke 1.6: 10.8 from the dot's centre) round the jack between the dot and the name. */
inline constexpr int kJackLabelGap = 7;

/** A label's width and height beside a jack (audio jacks; text is vertically centred on the dot's row). The width
 *  holds the longest port name whole and stops short of a second input column's dot. */
inline constexpr int kJackLabelWidth = 85;
inline constexpr int kJackLabelHeight = 20;

/** Where an audio jack's label is drawn: to the right of an input dot, to the left of an output dot. */
inline juce::Rectangle<int> jackLabelBounds(juce::Point<int> centre, bool isInput) noexcept {
    constexpr int kDotRadius = 5;
    const int x =
        isInput ? centre.x + kDotRadius + kJackLabelGap : centre.x - kDotRadius - kJackLabelGap - kJackLabelWidth;
    return {x, centre.y - kJackLabelHeight / 2, kJackLabelWidth, kJackLabelHeight};
}

/** A Right input jack's label while it plays what Left plays (no cable of its own): "Audio R" becomes
 * "Audio R (follows L)". Audio Output, every Dual I/O module with a stereo input pair, one wording. */
inline juce::String followsLeftLabel(const juce::String& base) { return base + " (follows L)"; }

/** The hover text of a Right input jack that borrows Left while it has no cable of its own. */
inline juce::String rightFollowsLeftTooltip() { return "Right - plays what Left plays until a cable lands here"; }

/** The label beside Audio Output input jack `jack`; `rightFollowsLeft` is the engine's normalling. */
inline juce::String audioOutputJackLabel(int jack, bool rightFollowsLeft) {
    if (jack == 0)
        return "L / Mono";
    if (jack == 1)
        return rightFollowsLeft ? followsLeftLabel("Right") : "Right";
    return "In " + juce::String(jack);
}

} // namespace synth::ui
