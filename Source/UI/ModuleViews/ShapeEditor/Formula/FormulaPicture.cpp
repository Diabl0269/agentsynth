#include "FormulaPicture.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

FormulaPicture::FormulaPicture()
    : target_((size_t)kSamples, 0.0f)
    , drawn_(target_) {
    setComponentID("formulaPicture");
    setInterceptsMouseClicks(false, false);
    setAccessible(false); // the field and the line under it say what the picture shows
}

void FormulaPicture::setCurve(std::vector<float> values) {
    if (values.size() != (size_t)kSamples || values == target_)
        return;
    target_ = std::move(values);
    from_ = drawn_; // where the last ease had got to, so typing on never jumps
    const double ms = motionMs(kEaseMs, 0.0);
    if (ms <= 0.0 || !isShowing()) {
        ease_.stop();
        drawn_ = target_;
        repaint();
        return;
    }
    if (!vblank_.has_value())
        vblank_.emplace(this);
    ease_.start(
        *vblank_, ms, easeOutCubic,
        [this](float t) {
            for (size_t i = 0; i < drawn_.size(); ++i)
                drawn_[i] = lerp(from_[i], target_[i], t);
            repaint();
        },
        [this] {
            drawn_ = target_;
            repaint();
        });
}

void FormulaPicture::paint(juce::Graphics& g) {
    const auto& theme = theme::themeOf(*this);
    const auto frame = getLocalBounds().toFloat().reduced(0.5f);
    constexpr float kCorner = 5.0f;
    g.setColour(theme.colors.bg0);
    g.fillRoundedRectangle(frame, kCorner);

    const auto plot = getLocalBounds().toFloat().reduced(1.0f, 5.0f);
    g.setColour(theme.colors.border);
    g.fillRect(juce::Rectangle<float>(plot.getX(), plot.getCentreY() - 0.5f, plot.getWidth(), 1.0f));
    g.fillRect(juce::Rectangle<float>(plot.getCentreX() - 0.5f, frame.getY(), 1.0f, frame.getHeight()));

    juce::Path curve;
    for (int i = 0; i < kSamples; ++i) {
        const float x = plot.getX() + plot.getWidth() * (float)i / (float)(kSamples - 1);
        const float y = plot.getCentreY() - 0.5f * plot.getHeight() * drawn_[(size_t)i];
        if (i == 0)
            curve.startNewSubPath(x, y);
        else
            curve.lineTo(x, y);
    }
    g.setColour(theme.colors.accent);
    g.strokePath(curve, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved));

    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(frame, kCorner, 1.0f);
}

} // namespace synth::ui
