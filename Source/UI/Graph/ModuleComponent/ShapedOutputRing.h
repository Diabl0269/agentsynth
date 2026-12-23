#pragma once

// ShapedOutputRing: the thin ring round an output jack whose modulation cables have a bent response curve (or, on a
// Macros card, whose knob has a bent curve of its own). One per card. The editor's tick tells it, per output channel,
// how many bent AttenuverterChain cables leave that jack and whether the knob's own curve is bent (set()); it fades
// each ring in and out through a FadeAmount and paints them over the card's picture (its live layer).
// docs/layout/cables.md.

#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>

namespace synth::ui {

/** What bends the curves leaving one output jack. */
struct ShapedOutput {
    int cables = 0;        ///< AttenuverterChain cables from the jack whose curve is not straight
    bool knobBent = false; ///< a Macros knob's own curve is not straight
    bool shaped() const noexcept { return cables > 0 || knobBent; }
    bool operator==(const ShapedOutput& o) const noexcept { return cables == o.cables && knobBent == o.knobBent; }
};

class ShapedOutputRing {
public:
    static constexpr float kRadius = 7.5f; ///< the ring's centre line, round the jack's dot
    static constexpr float kStroke = 1.6f;

    /** `card` is repainted (its live layer) on each frame of a fade. */
    explicit ShapedOutputRing(juce::Component& card);
    ~ShapedOutputRing();

    /** Takes the jack's state now (a channel absent from `now` has none) and starts the fades; true when any changed.
     *  `enabled` false (the "Show shaped outputs" preference) fades every ring out. */
    bool set(const std::map<int, ShapedOutput>& now, bool enabled);

    /** Where a channel's jack dot is, in the card, for the fade's repaint area. */
    std::function<juce::Rectangle<int>(int channel)> jackArea;
    /** Called on each frame of a fade with the area to repaint (the card's live layer). */
    std::function<void(juce::Rectangle<int>)> repaintLive;

    /** True while any ring is showing or fading. */
    bool drawsAnything() const noexcept;
    /** The ring's opacity, 0 when it has none. */
    float alphaFor(int channel) const;
    const ShapedOutput& stateFor(int channel) const;
    /** The hover text of a jack with a ring; empty when it has none. */
    juce::String tooltipFor(int channel) const;
    static juce::String tooltipText(const ShapedOutput& state);

    /** Strokes every ring at its alpha; `centreOf` gives a channel's jack centre in the card. */
    void paint(juce::Graphics& g, juce::Colour ink, const std::function<juce::Point<float>(int)>& centreOf) const;

    /** Test mode: `shapedCables`, `shapedKnobs`, `ringAlpha` (the strongest, 3 decimals) and `rings` ("channel:alpha").
     */
    void addState(juce::DynamicObject& into) const;

private:
    struct Entry {
        ShapedOutput state;
        std::unique_ptr<FadeAmount> fade;
    };
    juce::Component& card_;
    std::map<int, Entry> entries_;
    bool enabled_ = true;
    bool lastEnabledSeen_ = true;
};

} // namespace synth::ui
