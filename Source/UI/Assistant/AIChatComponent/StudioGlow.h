#pragma once

#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_graphics/juce_graphics.h>

// The AI pane's Studio glow (docs/ai/chat-component.md#studio-glow): light only, never a change of shape or size.
// Every painter here draws nothing when strength() is 0, so Flat and reduced motion look exactly like the plain card.
namespace synth::ui::studioglow {

/** How much glow the Depth level allows: 0 Flat, 1 Soft (as drawn), 1.6 Rich. */
float depthScale(synth::theme::DepthLevel level) noexcept;

/** The theme's own loudness: Neon the loudest, Daylight the quietest, any other theme (a custom one) 1. */
float themeGain(const synth::theme::Theme& theme) noexcept;

/** depthScale times themeGain, and 0 under reduced motion or Animations Off. Message thread only. */
float strength(const synth::theme::Theme& theme);

/** The inside-edge glow of a card (a band about 18 px deep at 18% accent, strongest at the border); a card cannot paint
 *  outside its own bounds, so the halo sits just inside them. */
void paintEdgeGlow(juce::Graphics& g, juce::Rectangle<float> card, float radius, const synth::theme::Theme& theme);

/** The colour of the song name: accent-2 where it reads as text on `surface`, else the accent. */
juce::Colour nameColour(const synth::theme::Colors& colours, juce::Colour surface);

/** The 2 px accent to accent-2 line under the title bar, at about 0.7 opacity. */
void paintTitleLine(juce::Graphics& g, juce::Rectangle<float> line, const synth::theme::Theme& theme);

/** The card's border mixed 45% toward the accent, and the inner highlight just under its top edge. */
void paintCardEdge(juce::Graphics& g, juce::Rectangle<float> body, float radius, const synth::theme::Theme& theme);

/** `text` with a soft halo of `colour` behind it. */
void paintTextGlow(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, const juce::Font& font,
                   juce::Justification justification, juce::Colour colour, const synth::theme::Theme& theme);

/** An LED: a dot of `colour` at `level` (0 to 1) with a halo while the glow is on. */
void paintLed(juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour colour, float level,
              const synth::theme::Theme& theme);

/** The 1.6 s breathing of a running step or the row of the step running now: a loop that moves level() between 0.55
 *  and 1 on one shared phase. Not running (stopped, or reduced motion, or no glow at this Depth level) it holds 1, the
 *  steady look. The owner passes its updater and a repaint callback. */
class GlowPulse {
public:
    static constexpr double kPeriodMs = 1600.0;
    ~GlowPulse() { stop(); }

    /** Starts breathing when the theme's glow is on and motion is not reduced; otherwise leaves it steady. */
    void start(juce::VBlankAnimatorUpdater& updater, const synth::theme::Theme& theme, std::function<void()> onChange);
    void stop();
    bool isRunning() const { return updater_ != nullptr; }
    float level() const { return level_; }
    void setPhaseForTesting(float phase);

private:
    void loop();
    void setPhase(float phase);

    synth::ui::AnimationDriver anim_;
    juce::VBlankAnimatorUpdater* updater_ = nullptr;
    std::function<void()> onChange_;
    float level_ = 1.0f;
};

} // namespace synth::ui::studioglow
