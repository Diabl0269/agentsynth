#include "ThinkingDots.h"
#include "StudioGlow.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth {

ThinkingDots::ThinkingDots() {
    setInterceptsMouseClicks(false, false);
    setSize(kWidth + 2 * kPad, kDotSize + 6);
}

ThinkingDots::~ThinkingDots() { anim_.stop(); }

float ThinkingDots::levelAt(int index, float phase) {
    float p = phase - (float)(kStaggerMs * index / kCycleMs);
    p -= std::floor(p);
    const float rise = 0.4f;
    const float pulse = p < rise ? p / rise : 1.0f - (p - rise) / (1.0f - rise);
    return 0.35f + 0.65f * pulse;
}

void ThinkingDots::setPhase(float phase) {
    for (int i = 0; i < kDots; ++i)
        levels_[(size_t)i] = levelAt(i, phase);
    repaint();
}

void ThinkingDots::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const float cy = (float)getHeight() / 2.0f;
    for (int i = 0; i < kDots; ++i) {
        const float cx = (float)kPad + (float)(i * (kDotSize + kDotGap)) + (float)kDotSize / 2.0f;
        synth::ui::studioglow::paintLed(g, {cx, cy}, (float)kDotSize / 2.0f, theme.colors.accent, levels_[(size_t)i],
                                        theme);
    }
}

void ThinkingDots::loop() {
    if (updater_ == nullptr)
        return;
    anim_.start(
        *updater_, kCycleMs, [](float t) { return t; }, [this](float t) { setPhase(t); },
        [this] {
            if (updater_ != nullptr)
                loop();
        });
}

void ThinkingDots::startPulse(juce::VBlankAnimatorUpdater& updater) {
    if (synth::ui::prefersReducedMotion()) {
        updater_ = nullptr;
        anim_.stop();
        levels_ = {1.0f, 1.0f, 1.0f};
        repaint();
        return;
    }
    updater_ = &updater;
    setPhase(0.0f);
    loop();
}

void ThinkingDots::stopPulse(juce::VBlankAnimatorUpdater&) {
    updater_ = nullptr;
    anim_.stop();
    levels_ = {1.0f, 1.0f, 1.0f};
    repaint();
}

} // namespace synth
