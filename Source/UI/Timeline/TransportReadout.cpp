#include "UI/Timeline/TransportReadout.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

TimeDisplayMode nextTimeDisplayMode(TimeDisplayMode mode) noexcept {
    switch (mode) {
    case TimeDisplayMode::Bars:
        return TimeDisplayMode::Time;
    case TimeDisplayMode::Time:
        return TimeDisplayMode::Both;
    case TimeDisplayMode::Both:
        break;
    }
    return TimeDisplayMode::Bars;
}

juce::String timeDisplayModeToString(TimeDisplayMode mode) {
    switch (mode) {
    case TimeDisplayMode::Bars:
        return "bars";
    case TimeDisplayMode::Time:
        return "time";
    case TimeDisplayMode::Both:
        return "both";
    }
    return "bars";
}

TimeDisplayMode timeDisplayModeFromString(const juce::String& text) {
    if (text == "time")
        return TimeDisplayMode::Time;
    if (text == "both")
        return TimeDisplayMode::Both;
    return TimeDisplayMode::Bars;
}

juce::String timeDisplayModeName(TimeDisplayMode mode) {
    switch (mode) {
    case TimeDisplayMode::Bars:
        return "Bars and beats";
    case TimeDisplayMode::Time:
        return "Time";
    case TimeDisplayMode::Both:
        return "Both bars and time";
    }
    return "Bars and beats";
}

bool timeDisplayShowsClock(TimeDisplayMode mode) noexcept { return mode != TimeDisplayMode::Bars; }

juce::String formatClock(double seconds, int decimals) {
    const double safe = std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
    juce::int64 perSecond = 1;
    for (int digit = 0; digit < decimals; ++digit)
        perSecond *= 10;
    const juce::int64 units = (juce::int64)std::llround(safe * (double)perSecond);
    const juce::int64 totalSeconds = units / perSecond;
    const juce::int64 hours = totalSeconds / 3600;
    const juce::int64 minutes = (totalSeconds / 60) % 60;
    const juce::int64 secs = totalSeconds % 60;
    juce::String text = hours > 0 ? juce::String(hours) + ":" + juce::String(minutes).paddedLeft('0', 2)
                                  : juce::String(minutes).paddedLeft('0', 2);
    text += ":" + juce::String(secs).paddedLeft('0', 2);
    if (decimals > 0)
        text += "." + juce::String(units % perSecond).paddedLeft('0', decimals);
    return text;
}

juce::StringArray readoutLinesFor(TimeDisplayMode mode, const juce::String& barBeat, double positionSeconds,
                                  double songLengthSeconds) {
    const auto clock = formatClock(positionSeconds, 1) + " / " + formatClock(songLengthSeconds, 0);
    switch (mode) {
    case TimeDisplayMode::Bars:
        return {barBeat};
    case TimeDisplayMode::Time:
        return {clock};
    case TimeDisplayMode::Both:
        return {barBeat, clock};
    }
    return {barBeat};
}

//==============================================================================
// Chrome on the transport bar: a click must not move keyboard focus off the editing surface (as KeyField); Tab and the
// top bar's key ring still reach it.
TransportReadout::TransportReadout()
    : juce::Button("timelineTransportReadout") {
    setComponentID("timelineTransportReadout");
    setMouseClickGrabsKeyboardFocus(false);
    setWantsKeyboardFocus(true);
    setTitle("Position display");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

TransportReadout::~TransportReadout() = default;

bool TransportReadout::setLines(const juce::StringArray& lines) {
    if (lines == lines_)
        return false;
    lines_ = lines;
    repaint();
    return true;
}

void TransportReadout::switchLines(const juce::StringArray& lines) {
    if (lines == lines_)
        return;
    if (!FadeVisibility::canAnimateIn(this)) {
        driver_.stop();
        outgoing_.clear();
        fade_ = 1.0f;
        setLines(lines);
        return;
    }
    // A switch while the last still fades fades out the lines that one was heading to.
    outgoing_ = lines_;
    lines_ = lines;
    fade_ = 0.0f;
    driver_.start(
        updater_, motionMs(kCrossFadeMs, FadeVisibility::kReducedMs), easeOutCubic,
        [this](float t) {
            fade_ = t;
            repaint();
        },
        [this] {
            fade_ = 1.0f;
            outgoing_.clear();
            repaint();
        });
    repaint();
}

// Return and Enter switch the display, as a click does; Space is not ours, it stays the app's play key.
bool TransportReadout::keyPressed(const juce::KeyPress& key) {
    if (isEnabled() && key == juce::KeyPress::returnKey) {
        triggerClick();
        return true;
    }
    return false;
}

void TransportReadout::paintLines(juce::Graphics& g, const juce::StringArray& lines, float alpha) const {
    if (lines.isEmpty() || alpha <= 0.0f)
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const auto area = getLocalBounds().reduced(4, 0);
    const bool two = lines.size() > 1;
    const float size = theme.type.value + (two ? 0.0f : 1.0f);
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), size, juce::Font::plain));
    g.setColour(theme.colors.textMuted.withMultipliedAlpha(alpha));
    if (!two) {
        g.drawText(lines[0], area, juce::Justification::centredLeft, false);
        return;
    }
    const int half = area.getHeight() / 2;
    g.drawText(lines[0], area.withHeight(half), juce::Justification::centredLeft, false);
    g.drawText(lines[1], area.withTrimmedTop(half), juce::Justification::centredLeft, false);
}

void TransportReadout::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto amounts = ButtonStateEase::update(*this, highlighted, down);
    const float radius = theme.metrics.cornerRadiusSmall;
    if (amounts.hover > 0.0f) {
        g.setColour(theme.colors.textMuted.withAlpha(0.14f * amounts.hover));
        g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), radius);
    }
    if (fade_ < 1.0f)
        paintLines(g, outgoing_, 1.0f - fade_);
    paintLines(g, lines_, fade_);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, radius);
}

} // namespace synth::ui
