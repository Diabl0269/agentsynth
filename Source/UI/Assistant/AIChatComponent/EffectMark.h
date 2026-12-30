#pragma once

#include "AI/PlanRevert/PlanPlacement.h"
#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The mark at the start of an effect line: + added, ~ changed, - removed. The shapes tell them apart without colour,
// and removed is a solid block so it stands out from the two tinted outlines.
namespace synth::effectmark {

constexpr int kSize = 14;

inline const char* word(planplace::Effect effect) {
    return effect == planplace::Effect::added ? "added" : effect == planplace::Effect::removed ? "removed" : "changed";
}

/** The mark's colour: the fill for removed, the outline and sign for the other two. */
inline juce::Colour hue(planplace::Effect effect, const theme::Colors& c) {
    return effect == planplace::Effect::added     ? c.hueGreen
           : effect == planplace::Effect::removed ? c.error
                                                  : c.hueAmber;
}

/** The sign's colour: on a removed mark whichever of the background and white reads better on the fill. */
inline juce::Colour ink(planplace::Effect effect, const theme::Colors& c) {
    if (effect != planplace::Effect::removed)
        return hue(effect, c);
    const auto gap = [&](juce::Colour x) {
        return std::abs(x.getPerceivedBrightness() - c.error.getPerceivedBrightness());
    };
    return gap(c.bg0) > gap(juce::Colours::white) ? c.bg0 : juce::Colours::white;
}

inline void paintSign(juce::Graphics& g, juce::Point<float> mid, float arm, planplace::Effect effect,
                      juce::Colour colour) {
    juce::Path sign;
    if (effect == planplace::Effect::changed) {
        sign.startNewSubPath(mid.x - arm, mid.y + 1.0f);
        sign.cubicTo(mid.x - arm * 0.4f, mid.y - arm * 0.9f, mid.x + arm * 0.4f, mid.y + arm * 0.9f, mid.x + arm,
                     mid.y - 1.0f);
    } else {
        sign.startNewSubPath(mid.x - arm, mid.y);
        sign.lineTo(mid.x + arm, mid.y);
        if (effect == planplace::Effect::added) {
            sign.startNewSubPath(mid.x, mid.y - arm);
            sign.lineTo(mid.x, mid.y + arm);
        }
    }
    g.setColour(colour);
    g.strokePath(sign, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

inline void paint(juce::Graphics& g, juce::Rectangle<float> box, planplace::Effect effect, const theme::Colors& c,
                  float alpha) {
    const auto colour = hue(effect, c).withMultipliedAlpha(alpha);
    const bool solid = effect == planplace::Effect::removed;
    g.setColour(solid ? colour : colour.withMultipliedAlpha(0.16f));
    g.fillRoundedRectangle(box, 4.0f);
    g.setColour(colour);
    g.drawRoundedRectangle(box.reduced(0.5f), 3.5f, 1.0f);

    paintSign(g, box.getCentre(), box.getWidth() * 0.26f, effect, ink(effect, c).withMultipliedAlpha(alpha));
}

inline const char* groupWord(planplace::Effect effect) {
    return effect == planplace::Effect::added ? "Added" : effect == planplace::Effect::removed ? "Removed" : "Updated";
}

inline juce::Font countFont() { return juce::Font(10.5f, juce::Font::bold); }

/** The width of a count mark: the sign, then the number. */
inline int countWidth(int count) {
    return 21 + juce::GlyphArrangement::getStringWidthInt(countFont(), juce::String(count));
}

/** A group's mark with its number of changes, 16 px tall. The number is the hue mixed towards the text colour, so it
 *  reads in every theme. */
inline void paintCount(juce::Graphics& g, juce::Rectangle<float> box, planplace::Effect effect, int count,
                       const theme::Colors& c) {
    const bool solid = effect == planplace::Effect::removed;
    g.setColour(solid ? hue(effect, c) : hue(effect, c).withMultipliedAlpha(0.16f));
    g.fillRoundedRectangle(box, 4.0f);
    g.setColour(hue(effect, c));
    g.drawRoundedRectangle(box.reduced(0.5f), 3.5f, 1.0f);
    const auto text = solid ? ink(effect, c) : hue(effect, c).interpolatedWith(c.textPrimary, 0.45f);
    paintSign(g, {box.getX() + 8.0f, box.getCentreY()}, 3.0f, effect, text);
    g.setColour(text);
    g.setFont(countFont());
    g.drawText(juce::String(count), box.withTrimmedLeft(15.0f).withTrimmedRight(4.0f), juce::Justification::centred,
               false);
}

} // namespace synth::effectmark
