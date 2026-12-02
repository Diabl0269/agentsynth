#include "StudioGlow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/ReadableText.h"
#include <cmath>

namespace synth::ui::studioglow {

using synth::theme::DepthLevel;

float depthScale(DepthLevel level) noexcept {
    switch (level) {
    case DepthLevel::Flat:
        return 0.0f;
    case DepthLevel::Soft:
        return 1.0f;
    case DepthLevel::Rich:
        return 1.6f;
    }
    return 1.0f;
}

namespace {
// A card's glow is faint at Soft, so the Depth factor alone barely shows at Rich: Rich also draws the band a little
// deeper and the border closer to the accent. The band's peak stays Soft's, since strength() already scales it: raising
// both washed the accent over the card's controls. Keyed on the level, so Soft never changes.
bool isRich(const synth::theme::Theme& theme) { return theme.treatment.depth == DepthLevel::Rich; }
} // namespace

float themeGain(const synth::theme::Theme& theme) noexcept {
    if (theme.id == "neon")
        return 1.4f;
    if (theme.id == "warm")
        return 0.9f;
    if (theme.id == "daylight")
        return 0.7f;
    return 1.0f;
}

float strength(const synth::theme::Theme& theme) {
    if (synth::ui::prefersReducedMotion())
        return 0.0f;
    return depthScale(theme.treatment.depth) * themeGain(theme);
}

juce::Colour nameColour(const synth::theme::Colors& colours, juce::Colour surface) {
    return synth::theme::contrastBetween(colours.accent2, surface) >= 3.0 ? colours.accent2 : colours.accent;
}

void paintTitleLine(juce::Graphics& g, juce::Rectangle<float> line, const synth::theme::Theme& theme) {
    const float s = strength(theme);
    if (s <= 0.0f)
        return;
    const float alpha = juce::jmin(1.0f, 0.7f * juce::jmin(1.0f, s));
    g.setGradientFill(juce::ColourGradient(theme.colors.accent.withAlpha(alpha), line.getX(), 0.0f,
                                           theme.colors.accent2.withAlpha(alpha), line.getRight(), 0.0f, false));
    g.fillRect(line);
}

void paintEdgeGlow(juce::Graphics& g, juce::Rectangle<float> card, float radius, const synth::theme::Theme& theme) {
    const float s = strength(theme);
    if (s <= 0.0f)
        return;
    const int kSteps = isRich(theme) ? 11 : 9;
    const float kReach = isRich(theme) ? 22.0f : 18.0f;
    const float peak = 0.09f;
    for (int i = 0; i < kSteps; ++i) {
        const float depth = (float)i / (float)kSteps; // 0 at the border
        const float fall = (1.0f - depth) * (1.0f - depth);
        g.setColour(theme.colors.accent.withAlpha(juce::jmin(1.0f, peak * s * fall)));
        const float inset = depth * kReach;
        g.drawRoundedRectangle(card.reduced(inset), juce::jmax(1.0f, radius - inset), kReach / (float)kSteps);
    }
}

void paintCardEdge(juce::Graphics& g, juce::Rectangle<float> body, float radius, const synth::theme::Theme& theme) {
    const float s = strength(theme);
    if (s <= 0.0f)
        return;
    const auto edge = theme.colors.border.interpolatedWith(theme.colors.accent, isRich(theme) ? 0.65f : 0.45f);
    g.setColour(edge);
    g.drawRoundedRectangle(body, radius, 1.0f);
    const auto white = theme.isDark ? juce::Colours::white : theme.colors.accent;
    g.setColour(white.withAlpha(juce::jmin(1.0f, 0.06f * s)));
    g.drawHorizontalLine(juce::roundToInt(body.getY()) + 1, body.getX() + radius, body.getRight() - radius);
}

void paintTextGlow(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, const juce::Font& font,
                   juce::Justification justification, juce::Colour colour, const synth::theme::Theme& theme) {
    const float s = strength(theme);
    if (s <= 0.0f || text.isEmpty())
        return;
    g.setFont(font);
    // Up to 24 copies stack in the same colour as the name, so each one is faint: a heavier copy turns the halo into a
    // solid block the letters disappear into.
    const float alpha = juce::jmin(1.0f, 0.012f * s);
    for (int dx = -2; dx <= 2; ++dx)
        for (int dy = -2; dy <= 2; ++dy) {
            if (dx == 0 && dy == 0)
                continue;
            g.setColour(colour.withAlpha(alpha));
            g.drawText(text, area.translated(dx, dy), justification, false);
        }
}

void paintLed(juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour colour, float level,
              const synth::theme::Theme& theme) {
    auto disc = [&](float r) { return juce::Rectangle<float>(r * 2.0f, r * 2.0f).withCentre(centre); };
    const float s = strength(theme);
    if (s > 0.0f)
        for (int i = 3; i >= 1; --i) {
            g.setColour(colour.withAlpha(juce::jmin(1.0f, 0.12f * level * s)));
            g.fillEllipse(disc(radius + (float)i));
        }
    g.setColour(colour.withAlpha(level));
    g.fillEllipse(disc(radius));
}

void GlowPulse::setPhase(float phase) {
    constexpr float kTwoPi = 6.2831853f;
    level_ = 0.55f + 0.45f * (0.5f - 0.5f * std::cos(kTwoPi * phase));
    if (onChange_)
        onChange_();
}

void GlowPulse::loop() {
    if (updater_ == nullptr)
        return;
    anim_.start(
        *updater_, kPeriodMs, [](float t) { return t; }, [this](float t) { setPhase(t); },
        [this] {
            if (updater_ != nullptr)
                loop();
        });
}

void GlowPulse::start(juce::VBlankAnimatorUpdater& updater, const synth::theme::Theme& theme,
                      std::function<void()> onChange) {
    onChange_ = std::move(onChange);
    if (updater_ != nullptr)
        return;
    if (strength(theme) <= 0.0f) {
        level_ = 1.0f;
        return;
    }
    updater_ = &updater;
    setPhase(0.0f);
    loop();
}

void GlowPulse::stop() {
    updater_ = nullptr;
    anim_.stop();
    level_ = 1.0f;
}

void GlowPulse::setPhaseForTesting(float phase) { setPhase(phase); }

} // namespace synth::ui::studioglow
