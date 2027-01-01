#include "UI/Theme/ControlEdge.h"

#include "UI/Mixer/MixerStripText.h"
#include "UI/Theme/ReadableText.h"

namespace synth::theme {

namespace {
// A little over WCAG 1.4.11's 3:1, so the anti-aliased apex of a pill end still measures 3:1.
constexpr double kControlEdgeContrast = 3.1;

double worstAgainst(juce::Colour edge, const std::vector<juce::Colour>& fills) {
    double worst = 1000.0;
    for (const auto fill : fills)
        worst = juce::jmin(worst, contrastBetween(edge, fill));
    return worst;
}
} // namespace

juce::Colour controlEdge(const Colors& c, juce::Colour fill, const std::vector<juce::Colour>& alsoOn) {
    // The contrast math ignores alpha, and several themes' surfaces are translucent: everything is composited first.
    const auto window = c.bg0.withAlpha(1.0f);
    const auto surface = window.overlaidWith(c.surface);
    std::vector<juce::Colour> grounds{window, window.overlaidWith(c.bg1), surface, window.overlaidWith(c.surfaceHi),
                                      surface.overlaidWith(c.accent.withAlpha(synth::ui::kSelectionWashAlpha))};
    for (const auto extra : alsoOn)
        grounds.push_back(window.overlaidWith(extra));

    const auto own = surface.overlaidWith(fill);
    if (worstAgainst(own, grounds) >= kControlEdgeContrast)
        return own;
    auto everything = grounds;
    everything.push_back(own);
    const auto both = nudgeToContrast(c.border, everything, kControlEdgeContrast);
    if (worstAgainst(both, everything) >= kControlEdgeContrast)
        return both;
    // A mid-tone fill no single colour can clear on both sides: the edge is read against what the control sits on.
    return nudgeToContrast(c.border, grounds, kControlEdgeContrast);
}

} // namespace synth::theme
