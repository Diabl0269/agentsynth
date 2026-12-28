#include "FrameStack.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

FrameStack::FrameStack() {
    setComponentID("formulaFrameStack");
    setInterceptsMouseClicks(false, false);
    setAccessible(false); // the strip says which frame of how many
}

void FrameStack::setFrames(std::vector<wavetable::FramePtr> frames, int selected) {
    if (frames == frames_ && selected == selected_)
        return;
    frames_ = std::move(frames);
    selected_ = selected;
    thumbs_.keepOnly(frames_);
    repaint();
}

// The first frame is at the front (bottom left), the last at the back (top right). Past kMostDrawn only every so many
// are drawn, the chosen one always.
void FrameStack::paint(juce::Graphics& g) {
    const auto& theme = theme::themeOf(*this);
    g.setColour(theme.colors.bg0);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
    const int count = (int)frames_.size();
    if (count == 0)
        return;
    const auto area = getLocalBounds().toFloat().reduced(10.0f, 12.0f);
    const int every = juce::jmax(1, (count + kMostDrawn - 1) / kMostDrawn);
    const float depth = count > 1 ? 1.0f : 0.0f;
    const float waveW = area.getWidth() * (1.0f - 0.28f * depth);
    const float waveH = area.getHeight() * (1.0f - 0.55f * depth);
    const auto placeOf = [&](int i) {
        const float back = count > 1 ? (float)i / (float)(count - 1) : 0.0f;
        return juce::Rectangle<float>(area.getX() + back * (area.getWidth() - waveW),
                                      area.getBottom() - waveH - back * (area.getHeight() - waveH), waveW, waveH);
    };
    for (int i = count - 1; i >= 0; --i) {
        if (i == selected_ || i % every != 0)
            continue;
        const float back = count > 1 ? (float)i / (float)(count - 1) : 0.0f;
        g.setColour(theme.colors.accent.withAlpha(0.45f - 0.27f * back));
        g.strokePath(FrameThumbs::path(thumbs_.of(frames_[(size_t)i]), placeOf(i)), juce::PathStrokeType(1.0f));
    }
    const int chosen = juce::jlimit(0, count - 1, selected_);
    g.setColour(theme.colors.accent);
    g.strokePath(FrameThumbs::path(thumbs_.of(frames_[(size_t)chosen]), placeOf(chosen)), juce::PathStrokeType(2.0f));
}

} // namespace synth::ui
