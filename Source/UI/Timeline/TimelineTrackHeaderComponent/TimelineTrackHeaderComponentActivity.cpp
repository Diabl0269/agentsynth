// Concern: the armed track's input dot on the row: feeding it, placing it on the kind badge, and saying what it is (and
// why notes are filtered) by the row's tooltip, keyboard tip and screen reader.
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
    const bool watching = armed && activity.inputKey.isNotEmpty(); // no input to watch, no dot to explain
    activityDot_->tick(activity, watching, channel);

    // The tip is the row's, not the dot's: the dot shows only while input arrives, too briefly to point at.
    juce::String tip;
    if (watching)
        tip = activityDot_->getTooltip().isNotEmpty() ? activityDot_->getTooltip()
              : t->kind == synth::TrackKind::Midi     ? "The dot lights when notes reach this track"
                                                      : "The dot lights when sound reaches this track";
    const auto before = activityDot_->getRowTip();
    if (tip == before)
        return;
    activityDot_->setRowTip(tip);
    describeRow();
    // Notes that start passing swap the text of a tip that is up, and never bring back one that Esc put away.
    if (before.isEmpty() || tip.isEmpty() || activityDot_->getTooltip().isNotEmpty() ||
        (keyboardTip_ != nullptr && keyboardTip_->isShowing()))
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
    const auto input = activityDot_ != nullptr ? activityDot_->getRowTip() : juce::String();
    return input.isNotEmpty() ? input : juce::SettableTooltipClient::getTooltip();
}

void TimelineTrackHeaderComponent::showKeyboardTip() {
    if (activityDot_ == nullptr || activityDot_->getRowTip().isEmpty() || !hasKeyboardFocus(false) ||
        !focusMarksShown()) {
        keyboardTip_.reset();
        return;
    }
    if (keyboardTip_ == nullptr)
        keyboardTip_ = std::make_unique<KeyboardTip>(*this);
    keyboardTip_->show(*this); // the row itself: the dot is not there between notes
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
