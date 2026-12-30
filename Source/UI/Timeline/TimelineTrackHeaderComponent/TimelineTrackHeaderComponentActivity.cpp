// Concern: the armed track's input dot on the row: feeding it, placing it on the kind badge, and saying its filtered
// state by tooltip, keyboard tip and screen reader.
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/KeyboardTip.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackActivityDot.h"

namespace synth::ui {

namespace {
constexpr int kDotSize = 9;
}

// Reads the host only while the track is armed: a disarmed row has nothing to show and costs nothing.
void TimelineTrackHeaderComponent::tickInputActivity() {
    const auto* t = track();
    const bool armed = host_ != nullptr && t != nullptr && t->armed &&
                       (t->kind == synth::TrackKind::Midi || t->kind == synth::TrackKind::Audio);
    TrackInputActivity activity;
    if (armed)
        host_->readTrackInputActivity(trackId_, activity);
    if (activityDot_ == nullptr)
        return; // not laid out yet
    const int channel = t != nullptr && t->kind == synth::TrackKind::Midi ? t->midiInputChannel : 0;
    if (!activityDot_->tick(activity, armed && activity.inputKey.isNotEmpty(), channel))
        return;
    describeRow();
    showKeyboardTip();
}

void TimelineTrackHeaderComponent::layoutActivityDot() {
    if (activityDot_ == nullptr) {
        activityDot_ = std::make_unique<TrackActivityDot>();
        addChildComponent(*activityDot_);
    }
    // On the kind badge; on the colour swatch when a narrow row has closed the badge.
    if (kindBadgeBounds_.getWidth() >= kDotSize)
        activityDot_->setBounds(kindBadgeBounds_.getRight() - kDotSize + 1, kindBadgeBounds_.getY() + 1, kDotSize,
                                kDotSize);
    else
        activityDot_->setBounds(colourSwatch_.getX(), colourSwatch_.getY() + 1, kDotSize, kDotSize);
}

juce::String TimelineTrackHeaderComponent::getTooltip() {
    const auto filtered = activityDot_ != nullptr ? activityDot_->getTooltip() : juce::String();
    return filtered.isNotEmpty() ? filtered : juce::SettableTooltipClient::getTooltip();
}

void TimelineTrackHeaderComponent::showKeyboardTip() {
    if (activityDot_ == nullptr || activityDot_->getTooltip().isEmpty() || !hasKeyboardFocus(false) ||
        !focusMarksShown()) {
        keyboardTip_.reset();
        return;
    }
    if (keyboardTip_ == nullptr)
        keyboardTip_ = std::make_unique<KeyboardTip>(*this);
    keyboardTip_->show(*activityDot_);
}

void TimelineTrackHeaderComponent::focusGained(juce::Component::FocusChangeType cause) {
    if (cause != focusChangedByMouseClick)
        showKeyboardTip();
    repaint();
}

void TimelineTrackHeaderComponent::focusLost(juce::Component::FocusChangeType) {
    keyboardTip_.reset();
    repaint();
}

} // namespace synth::ui
