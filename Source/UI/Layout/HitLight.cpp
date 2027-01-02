// Concern: the hit light's timing, its painting, and the per-frame watch of the hit counters.
#include "UI/Layout/HitLight.h"
#include "Modules/DrumKit/DrumPadHits.h"
#include "UI/Layout/PlaybackFlash.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/ReadableText.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

bool isScrolledOutOfView(const juce::Component& component);

namespace {

// The softest hit still shows; velocity makes up the rest.
constexpr float kFloorBrightness = 0.35f;
// How far the fill goes toward the light at full brightness. The rim carries the rest.
constexpr float kMaxFillMix = 0.85f;
constexpr float kRimWidth = 1.5f;
constexpr int kLevelSteps = 64; // a repaint only when the drawn level really moved
// A screen that stopped drawing for longer than this (a minimised window) takes the hits it missed as seen.
constexpr double kMissedFramesMs = 1000.0;

std::function<double()>& testClock() {
    static std::function<double()> clock;
    return clock;
}

bool& pollOffScreen() {
    static bool poll = false;
    return poll;
}

double nowMs() { return testClock() ? testClock()() : juce::Time::getMillisecondCounterHiRes(); }

} // namespace

// The light is information, not decoration: Animations Off keeps it, flat and without a fade.
HitLightTiming HitLightTiming::forMotion() {
    if (animationsOff())
        return {150.0, 0.0};
    if (prefersReducedMotion())
        return {60.0, 80.0};
    return {0.0, 200.0};
}

void HitLevel::strike(float velocity, double now) {
    const float lit = kFloorBrightness + (1.0f - kFloorBrightness) * juce::jlimit(0.0f, 1.0f, velocity);
    peak_ = std::max(at(now), lit);
    startMs_ = now;
    scale_ = (double)motionFilmScale();
    timing_ = HitLightTiming::forMotion();
}

float HitLevel::at(double now) const noexcept {
    if (peak_ <= 0.0f)
        return 0.0f;
    const double elapsed = (now - startMs_) / scale_;
    if (elapsed < timing_.holdMs)
        return peak_;
    if (timing_.fadeMs <= 0.0)
        return 0.0f;
    const double t = (elapsed - timing_.holdMs) / timing_.fadeMs;
    return t >= 1.0 ? 0.0f : peak_ * (float)(1.0 - t);
}

juce::Colour hitLightFill(juce::Colour base, juce::Colour light, std::initializer_list<juce::Colour> texts,
                          float level) {
    const auto reads = [&](juce::Colour fill) {
        for (const auto text : texts) {
            const double before = synth::theme::contrastBetween(text, base);
            // Text that already reads keeps AA; a fainter accent may lose only a little of what it had.
            const double need =
                before >= synth::theme::kReadableTextContrast ? synth::theme::kReadableTextContrast : before * 0.85;
            if (synth::theme::contrastBetween(text, fill) < need)
                return false;
        }
        return true;
    };
    float mix = 0.0f;
    constexpr int kTries = 17;
    for (int i = 1; i <= kTries; ++i) {
        const float next = kMaxFillMix * (float)i / (float)kTries;
        if (!reads(base.interpolatedWith(light, next)))
            break;
        mix = next;
    }
    return base.interpolatedWith(light, mix * juce::jlimit(0.0f, 1.0f, level));
}

void paintHitLight(juce::Graphics& g, juce::Rectangle<float> shape, float corner, juce::Colour base, juce::Colour light,
                   std::initializer_list<juce::Colour> texts, float level) {
    if (level <= 0.0f)
        return;
    g.setColour(hitLightFill(base, light, texts, level));
    g.fillRoundedRectangle(shape, corner);
    g.setColour(light.withMultipliedAlpha(juce::jlimit(0.0f, 1.0f, level)));
    g.drawRoundedRectangle(shape.reduced(kRimWidth * 0.5f), corner, kRimWidth);
}

HitLights::HitLights(juce::Component& host)
    : host_(host)
    , frames_(std::make_unique<juce::VBlankAttachment>(&host, [this] { poll(); })) {}

void HitLights::setClockForTest(std::function<double()> clock) { testClock() = std::move(clock); }

void HitLights::setPollOffScreenForTest(bool poll) { pollOffScreen() = poll; }

bool HitLights::watching() const { return pollOffScreen() || (host_.isShowing() && !isScrolledOutOfView(host_)); }

void HitLights::report(int key, Entry& entry, double now) {
    const float level = entry.light.at(now);
    if (level <= 0.0f)
        entry.light.clear();
    const int drawn = (int)std::ceil(level * (float)kLevelSteps);
    if (drawn == entry.drawn)
        return;
    entry.drawn = drawn;
    if (onChanged)
        onChanged(key);
}

void HitLights::rebaseline() {
    const double now = nowMs();
    if (read)
        read([this](int key, std::uint32_t word) {
            auto& entry = entries_[key];
            entry.word = word;
            entry.seen = true;
        });
    for (auto& [key, entry] : entries_) {
        entry.light.clear();
        report(key, entry, now);
    }
}

void HitLights::strike(int key, float velocity) {
    auto& entry = entries_[key];
    const double now = nowMs();
    entry.light.strike(velocity, now);
    entry.fromPlayback = false;
    report(key, entry, now);
}

float HitLights::level(int key) const {
    const auto found = entries_.find(key);
    return found != entries_.end() ? found->second.light.at(nowMs()) : 0.0f;
}

std::vector<int> HitLights::litKeys() const {
    std::vector<int> lit;
    for (const auto& [key, entry] : entries_)
        if (entry.light.at(nowMs()) > 0.0f)
            lit.push_back(key);
    return lit;
}

void HitLights::poll() {
    const double now = nowMs();
    const bool gap = lastPollMs_ > 0.0 && now - lastPollMs_ > kMissedFramesMs;
    lastPollMs_ = now;
    if (gap || !watching()) {
        rebaseline();
        return;
    }
    if (read)
        read([this, now](int key, std::uint32_t word) {
            auto& entry = entries_[key];
            if (playbackFlashes() && entry.seen && word != entry.word && word != 0) {
                entry.light.strike(synth::drums::padHitVelocity(word), now);
                entry.fromPlayback = true;
            }
            entry.word = word;
            entry.seen = true;
        });
    for (auto& [key, entry] : entries_) {
        if (entry.fromPlayback && !playbackFlashes())
            entry.light.clear();
        report(key, entry, now);
    }
}

} // namespace synth::ui
