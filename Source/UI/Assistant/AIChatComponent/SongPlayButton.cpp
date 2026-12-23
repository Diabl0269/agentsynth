#include "SongPlayButton.h"
#include "StudioGlow.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"

namespace synth {

SongPlayButton::SongPlayButton()
    : SpaceClaimingButton<juce::Button>("Play song") {
    setComponentID("songPlay");
    setTitle("Play song");
    setTooltip("Play the song from the start");
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SongPlayButton::paintButton(juce::Graphics& g, bool hot, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& c = theme.colors;
    const auto area = getLocalBounds().toFloat().reduced(3.0f);
    const float glow = synth::ui::studioglow::strength(theme);
    if (glow > 0.0f)
        for (int i = 3; i >= 1; --i) {
            g.setColour(c.accent.withAlpha(juce::jmin(1.0f, 0.12f * glow)));
            g.fillEllipse(area.expanded((float)i));
        }
    auto fill = c.accent;
    if (down)
        fill = fill.darker(0.15f);
    else if (hot)
        fill = fill.brighter(0.12f);
    g.setColour(fill);
    g.fillEllipse(area);
    const auto ink = synth::theme::readableTextOn(fill, c.textPrimary);
    const auto mid = area.getCentre().translated(1.0f, 0.0f);
    juce::Path tri;
    const float r = area.getWidth() * 0.22f;
    tri.addTriangle(mid.x - r * 0.8f, mid.y - r, mid.x - r * 0.8f, mid.y + r, mid.x + r * 1.1f, mid.y);
    g.setColour(ink);
    g.fillPath(tri);
    synth::ui::paintFocusRing(g, area.expanded(1.0f), *this, area.getWidth() / 2.0f);
}

} // namespace synth
