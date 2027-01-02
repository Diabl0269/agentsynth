// Concern: the armed track's input dot: what each meter tick turns it into, and how it is drawn.
#include "UI/Timeline/TrackActivityDot.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

TrackActivityDot::TrackActivityDot() {
    setComponentID("trackActivityDot");
    setInterceptsMouseClicks(false, false);
    setVisible(false);
}

bool TrackActivityDot::tick(const TrackInputActivity& activity, bool armed, int listenChannel) {
    if (armed && activity.missing.isNotEmpty()) {
        armed_ = true;
        last_ = activity;
        holdTicks_ = 0;
        return setState(State::Missing, activity.missing);
    }
    // Arming, or a new input or channel, starts over: what arrived before says nothing about it.
    const bool restart = armed != armed_ || activity.inputKey != last_.inputKey || last_.missing.isNotEmpty();
    const auto before = last_;
    armed_ = armed;
    last_ = activity;
    if (restart || !armed) {
        holdTicks_ = 0;
        return setState(State::Idle, {});
    }

    if (activity.passed != before.passed) { // a note that passes wins over a filtered one
        holdTicks_ = kHoldTicks;
        return setState(State::Passing, {});
    }
    if (holdTicks_ > 0 && --holdTicks_ > 0)
        return false;
    if (activity.filtered != before.filtered)
        return setState(State::Filtered, "Notes arriving on channel " + juce::String(activity.filteredChannel) +
                                             ", track listens to channel " + juce::String(listenChannel));
    return state_ == State::Passing ? setState(State::Idle, {}) : false;
}

bool TrackActivityDot::setState(State state, const juce::String& text) {
    if (state == state_ && text == getTooltip())
        return false;
    state_ = state;
    setTooltip(text);
    if (state != State::Idle) { // Idle keeps the last shape while it fades out
        if (fade_.isShown())
            ring_.setShown(state != State::Passing);
        else
            ring_.snapTo(state != State::Passing);
        repaint();
    }
    fade_.setShown(state != State::Idle);
    return true;
}

void TrackActivityDot::paint(juce::Graphics& g) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    // A backing disc, so the dot reads over the badge's letter.
    g.setColour(colours.bg0);
    g.fillEllipse(area);
    const float ringAmount = ring_.value();
    if (ringAmount < 1.0f) {
        g.setColour(colours.accent.withMultipliedAlpha(1.0f - ringAmount));
        g.fillEllipse(area.reduced(1.0f));
    }
    if (ringAmount > 0.0f) {
        // Told apart by shape as well as colour: a ring with a stroke through it.
        const auto ring = area.reduced(1.2f);
        g.setColour(colours.warning.withMultipliedAlpha(ringAmount));
        g.drawEllipse(ring, 1.3f);
        g.drawLine(ring.getX(), ring.getBottom(), ring.getRight(), ring.getY(), 1.3f);
    }
}

} // namespace synth::ui
