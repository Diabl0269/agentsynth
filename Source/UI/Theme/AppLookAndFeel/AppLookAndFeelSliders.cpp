#include "AppLookAndFeel.h"
#include "KnobPainter.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/BipolarMark.h"

namespace synth::theme {

// Concern: rotary slider drawing (the linear slider / fader lives in AppLookAndFeelFader.cpp). The
// knob itself is painted by paintKnob() in AppLookAndFeelKnobStyles.cpp.

juce::Colour AppLookAndFeel::knobValueColour(const juce::Component& knob) const {
    if (const auto& own = knob.getProperties()[synth::theme::kKnobValueColourProperty]; !own.isVoid())
        return juce::Colour((juce::uint32)(int)own);
    if (!knobAppearance.colourByFamily)
        return theme.colors.accent;
    for (const auto* c = &knob; c != nullptr; c = c->getParentComponent()) {
        const auto& family = c->getProperties()[kKnobFamilyProperty];
        if (!family.isVoid())
            return familyHue(theme.colors, (int)family);
    }
    return theme.colors.accent;
}

namespace {
std::optional<synth::theme::KnobStyle> ancestorStyle(const juce::Component& control, const char* property) {
    for (const auto* c = &control; c != nullptr; c = c->getParentComponent()) {
        const auto& value = c->getProperties()[property];
        if (!value.isVoid())
            return (synth::theme::KnobStyle)(int)value;
    }
    return std::nullopt;
}
} // namespace

synth::theme::KnobStyle AppLookAndFeel::knobStyleFor(const juce::Component& control) const {
    return ancestorStyle(control, synth::theme::kKnobStyleProperty).value_or(knobAppearance.style);
}

synth::theme::KnobStyle AppLookAndFeel::faderStyleFor(const juce::Component& control) const {
    return ancestorStyle(control, synth::theme::kFaderStyleProperty).value_or(knobAppearance.faderStyle);
}

// A range counts as symmetric when its ends are within 1% of the span of mirroring each other, so a
// float range like -1..1 and an int range like -4..4 both qualify; 0..100 and -12..24 do not.
float knobOriginFor(const juce::Slider& slider) {
    const double min = slider.getMinimum();
    const double max = slider.getMaximum();
    if (!(min < 0.0 && max > 0.0) || std::abs(min + max) > 0.01 * (max - min))
        return 0.0f;
    return juce::jlimit(0.0f, 1.0f, (float)slider.getNormalisableRange().convertTo0to1(0.0));
}

// A control whose polarity is the user's own choice (kBipolarMarkProperty) moves its arc's start from the sweep's
// start to 12 o'clock as its mark fades in, and shows a centre tick across the top of the track in the text colour
// (a Classic knob's own faint tick sits inside the track, so this one reads apart from it). Ring and Analog draw
// discrete parts that a moving origin would switch in one frame (the zero LED, the -5 / 0 / +5 scale), so mid-fade
// they cross-fade from the unipolar picture to the bipolar one instead. A range that is symmetric already keeps
// its own centred arc.
void paintKnobWithBipolarMark(juce::Graphics& g, const Theme& theme, KnobStyle style, juce::Rectangle<float> bounds,
                              float pos01, juce::Colour valueColour, float rangeOrigin01, float mark) {
    if (mark <= 0.0f || rangeOrigin01 > 0.0f) {
        paintKnob(g, theme, style, bounds, pos01, valueColour, rangeOrigin01);
        return;
    }
    const bool discrete = style == KnobStyle::Ring || style == KnobStyle::Analog;
    if (discrete && mark < 1.0f) {
        g.beginTransparencyLayer(1.0f - mark);
        paintKnob(g, theme, style, bounds, pos01, valueColour, 0.0f);
        g.endTransparencyLayer();
        g.beginTransparencyLayer(mark);
        paintKnob(g, theme, style, bounds, pos01, valueColour, 0.5f);
        g.endTransparencyLayer();
    } else {
        paintKnob(g, theme, style, bounds, pos01, valueColour, discrete ? 0.5f : 0.5f * mark);
    }
    paintBipolarCentreTick(g, theme, bounds, mark);
}

juce::Line<float> bipolarCentreTick(const Theme& theme, juce::Rectangle<float> knobBounds) {
    const float size = juce::jmin(knobBounds.getWidth(), knobBounds.getHeight());
    const auto centre = knobBounds.getCentre();
    const float outer = size * 0.5f - 0.5f;
    const float inner = size * 0.5f - theme.metrics.knobTrackWidth * 2.0f - 2.0f;
    return {centre.x, centre.y - outer, centre.x, centre.y - inner};
}

void paintBipolarCentreTick(juce::Graphics& g, const Theme& theme, juce::Rectangle<float> knobBounds, float mark) {
    if (mark <= 0.0f)
        return;
    g.setColour(theme.colors.textPrimary.withMultipliedAlpha(mark));
    g.drawLine(bipolarCentreTick(theme, knobBounds), 1.6f);
}

void AppLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                                      float sliderPosProportional, float /*rotaryStartAngle*/, float /*rotaryEndAngle*/,
                                      juce::Slider& slider) {
    auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const float size = juce::jmin(bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();

    // A disabled or dimmed (greyed out) knob paints whole at reduced alpha, as a fader does; the focus
    // ring stays outside the layer at full strength.
    const bool disabled = paintsDimmed(slider);
    if (disabled)
        g.beginTransparencyLayer(kDisabledControlAlpha);

    paintKnobWithBipolarMark(g, theme, knobStyleFor(slider), bounds, sliderPosProportional, knobValueColour(slider),
                             knobOriginFor(slider), bipolarMarkOf(slider));

    if (disabled)
        g.endTransparencyLayer();

    // Keyboard focus ring around the whole knob.
    synth::ui::paintFocusRing(g, juce::Rectangle<float>(size, size).withCentre(centre), slider, size * 0.5f);
}

} // namespace synth::theme
