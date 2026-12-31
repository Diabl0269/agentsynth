// SnapshotKnobDisplay.cpp -- see SnapshotKnobDisplay.h.
#include "SnapshotKnobDisplay.h"

#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Graph/CardWidgets/NoteLengthKnob.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kSame = 1.0e-4;

// The control's own scale against the parameter's 0..1: the parameter's range, or for a plugin's the slider's own 0..1
// and an even spread over a list's entries (HostedParameterAttachment).
double lastChoice(const SnapshotKnobDisplay::Control& c) {
    const auto* combo = dynamic_cast<const juce::ComboBox*>(c.component);
    return combo != nullptr ? (double)juce::jmax(1, combo->getNumItems() - 1) : 1.0;
}

double toNormalised(const SnapshotKnobDisplay::Control& c, double onControl) {
    if (c.hosted)
        return onControl / lastChoice(c);
    return dynamic_cast<const juce::RangedAudioParameter&>(*c.param).convertTo0to1((float)onControl);
}

double fromNormalised(const SnapshotKnobDisplay::Control& c, double norm) {
    if (c.hosted)
        return norm * lastChoice(c);
    return dynamic_cast<const juce::RangedAudioParameter&>(*c.param).convertFrom0to1((float)norm);
}

double shownOn(const SnapshotKnobDisplay::Control& c) {
    if (const auto* slider = dynamic_cast<const juce::Slider*>(c.component))
        return toNormalised(c, slider->getValue());
    if (const auto* combo = dynamic_cast<const juce::ComboBox*>(c.component))
        return toNormalised(c, juce::jmax(0, combo->getSelectedItemIndex()));
    if (const auto* segments = dynamic_cast<const CardSegmentedSwitch*>(c.component))
        return toNormalised(c, juce::jmax(0, segments->getSelectedIndex()));
    if (const auto* button = dynamic_cast<const juce::Button*>(c.component))
        return button->getToggleState() ? 1.0 : 0.0;
    return 0.0;
}

// The length knob's list runs through three feels, so what lies between two of its entries is not on the way.
bool isStepped(const SnapshotKnobDisplay::Control& c) {
    return dynamic_cast<juce::Slider*>(c.component) == nullptr || dynamic_cast<NoteLengthKnob*>(c.component) != nullptr;
}

// The length knob's feel picker names the same parameter but shows a part of it: the knob moves it along.
bool canShow(const SnapshotKnobDisplay::Control& c) {
    return c.param != nullptr && dynamic_cast<NoteLengthKnob::Picker*>(c.component) == nullptr &&
           (dynamic_cast<juce::Slider*>(c.component) != nullptr ||
            dynamic_cast<juce::ComboBox*>(c.component) != nullptr ||
            dynamic_cast<CardSegmentedSwitch*>(c.component) != nullptr ||
            dynamic_cast<juce::Button*>(c.component) != nullptr);
}
} // namespace

SnapshotKnobDisplay::SnapshotKnobDisplay(juce::Component& frames, ModuleSnapshots& snapshots, Host host)
    : snapshots_(snapshots)
    , host_(std::move(host))
    , pump_(std::make_unique<MotionFramePump>(frames)) {
    pump_->onFrame = [this] { return step() || isMoving(); };
}

SnapshotKnobDisplay::~SnapshotKnobDisplay() = default;

double SnapshotKnobDisplay::now() const {
    return host_.nowMs ? host_.nowMs() : juce::Time::getMillisecondCounterHiRes();
}

bool SnapshotKnobDisplay::drives(const juce::AudioProcessorParameter& param) const {
    return snapshots_.restingValue(param).has_value();
}

bool SnapshotKnobDisplay::isMoving() const noexcept {
    return std::any_of(items_.begin(), items_.end(), [](const Item& item) { return item.moving || item.held; });
}

SnapshotKnobDisplay::Item* SnapshotKnobDisplay::itemFor(const Control& control) {
    for (auto& item : items_)
        if (item.control.component == control.component && item.control.param == control.param)
            return &item;
    return nullptr;
}

// A control the snapshots stop driving (one of two was deleted, or an undo) glides to its own value like any other
// change of target, and is dropped once it is there.
bool SnapshotKnobDisplay::step() {
    const double t = now();
    for (auto& item : items_)
        item.live = false;
    stepped_ = false;
    bool moved = false;
    for (const auto& control : host_.controls()) {
        if (!canShow(control))
            continue;
        auto* item = itemFor(control);
        if (item == nullptr) {
            if (!drives(*control.param))
                continue;
            Item fresh;
            fresh.control = control;
            fresh.written = fresh.drawn = fresh.target = shownOn(control);
            if (!started_) // a card just built shows its values at once
                moved = write(fresh, shownValueOf(*control.param)) || moved;
            fresh.drawn = fresh.target = fresh.written;
            items_.push_back(fresh);
            item = &items_.back();
        }
        item->live = true;
        moved = follow(*item, t) || moved;
        if (!drives(*control.param) && !item->moving && !item->held)
            item->live = false;
    }
    started_ = true;
    items_.erase(std::remove_if(items_.begin(), items_.end(), [](const Item& item) { return !item.live; }),
                 items_.end());
    if (isMoving())
        pump_->start();
    if (stepped_ && host_.steppedChanged)
        host_.steppedChanged();
    return moved;
}

// In order: the hand on it; the lane writing it; a value someone else put there (a hand, a key, MIDI), which stays for
// the engine's wait and then eases to the blend as the sound does; and the ring moved, which every control follows.
bool SnapshotKnobDisplay::follow(Item& item, double t) {
    const auto& param = *item.control.param;
    const double shown = shownOn(item.control);
    if (snapshots_.isHandOn(param)) {
        const bool changed = std::abs(shown - item.drawn) > kSame;
        item.held = true;
        item.moving = false;
        item.written = item.drawn = item.target = shown;
        return changed;
    }
    if (const auto lane = host_.laneValue && drives(param) ? host_.laneValue(item.control) : std::optional<float>()) {
        item.held = item.moving = false;
        const bool wrote = write(item, *lane);
        item.drawn = item.target = item.written;
        return wrote;
    }
    const double target = shownValueOf(param);
    const bool released = std::exchange(item.held, false);
    if (released || std::abs(shown - item.written) > kSame) {
        item.written = item.drawn = shown;
        item.moving = false;
        if (std::abs(shown - target) > kSame) {
            start(item, target, t, SnapshotBlend::getHandWaitSeconds() * 1000.0,
                  prefersReducedMotion() ? 0.0 : SnapshotBlend::kReleaseGlideSec * 1000.0);
            item.afterHand = true;
        } else
            item.target = target;
    } else if (std::abs(target - item.target) > kSame) {
        if (item.moving && item.afterHand)
            item.target = target;
        else
            start(item, target, t, 0.0, prefersReducedMotion() ? 0.0 : kRingGlideMs);
    }
    return item.moving && advance(item, t);
}

void SnapshotKnobDisplay::start(Item& item, double target, double t, double delayMs, double durationMs) {
    item.from = item.drawn;
    item.target = target;
    item.startMs = t;
    item.delayMs = delayMs;
    item.durationMs = durationMs;
    item.moving = true;
    item.afterHand = false;
}

// A control with nothing between two choices switches when the glide would have begun.
bool SnapshotKnobDisplay::advance(Item& item, double t) {
    const double since = t - item.startMs - item.delayMs;
    if (since < 0.0)
        return false;
    const double part =
        item.durationMs <= 0.0 || isStepped(item.control) ? 1.0 : juce::jlimit(0.0, 1.0, since / item.durationMs);
    item.moving = part < 1.0;
    item.drawn = item.target + (item.from - item.target) * (1.0 - (double)easeOutCubic((float)part));
    return write(item, item.drawn);
}

// Never notifies: the parameter already has its value, and a notification would come back as a hand's edit.
bool SnapshotKnobDisplay::write(Item& item, double norm) {
    const auto& c = item.control;
    const double before = shownOn(c);
    const double value = fromNormalised(c, juce::jlimit(0.0, 1.0, norm));
    if (auto* lengths = dynamic_cast<NoteLengthKnob*>(c.component))
        lengths->showWithoutEdit(juce::roundToInt(value));
    else if (auto* slider = dynamic_cast<juce::Slider*>(c.component))
        slider->setValue(value, juce::dontSendNotification);
    else if (auto* combo = dynamic_cast<juce::ComboBox*>(c.component))
        combo->setSelectedItemIndex(juce::roundToInt(value), juce::dontSendNotification);
    else if (auto* segments = dynamic_cast<CardSegmentedSwitch*>(c.component))
        segments->setSelectedIndex(juce::roundToInt(value), juce::dontSendNotification);
    else if (auto* button = dynamic_cast<juce::Button*>(c.component))
        button->setToggleState(value >= 0.5, juce::dontSendNotification);
    item.written = shownOn(c);
    const bool changed = std::abs(item.written - before) > 1.0e-7;
    stepped_ = stepped_ || (changed && isStepped(c));
    return changed;
}

} // namespace synth::ui
