// Concern: Detect mode's per-event decision (docs/control/midi-remote-ui.md#detect-mode).

#include "UI/MidiRemote/Detect/DetectModeController.h"

#include "MidiRemote/ControllerDetect.h"

#include <algorithm>

namespace synth::ui {

namespace {

using synth::midi::RemoteEvent;
using synth::midi::RemoteEventKind;

synth::MessageType typeOf(const RemoteEvent& event) { return static_cast<synth::MessageType>(event.specType); }

bool isMovement(const RemoteEvent& event) {
    return event.kind != RemoteEventKind::learnCandidate &&
           (typeOf(event) == synth::MessageType::cc || typeOf(event) == synth::MessageType::pitchBend);
}

int elapsedMs(std::uint16_t now, std::uint16_t since) { return static_cast<std::uint16_t>(now - since); }

} // namespace

void DetectModeController::setActive(bool active) {
    active_ = active;
    type_.reset();
    touchNotes_.clear();
    resetSession();
}

void DetectModeController::resetSession() {
    noteHint_ = false;
    pulsingControlId_.clear();
    lastNewCc_ = {};
    heldNotes_.clear();
    provisionalButtons_.clear();
}

void DetectModeController::setType(std::optional<synth::ControlKind> type) {
    type_ = type;
    noteHint_ = false;
}

bool DetectModeController::takesNotes() const noexcept {
    return !type_.has_value() || *type_ == synth::ControlKind::button || *type_ == synth::ControlKind::pad;
}

DetectModeController::Step DetectModeController::handleEvent(synth::ControllerProfile& profile,
                                                             const RemoteEvent& event) {
    Step step;
    if (!active_ || event.kind == RemoteEventKind::learnCandidate)
        return step;

    expireHeldNotes(profile, event.timeMs, step);

    // Movement behind a held note means the note was a touch sensor. Before the known-control lookup: moving
    // a fader Detect already added must drop its touch note too.
    if (isMovement(event)) {
        for (const auto& note : heldNotes_)
            touchNotes_.push_back(synth::midi::specFromEvent(note));
        heldNotes_.clear();
    }

    // Let go with no movement: a real tap.
    if (typeOf(event) == synth::MessageType::note && event.kind == RemoteEventKind::buttonRelease) {
        const auto held = std::find_if(heldNotes_.begin(), heldNotes_.end(), [&](const RemoteEvent& note) {
            return note.specChannel == event.specChannel && note.specNumber == event.specNumber;
        });
        if (held != heldNotes_.end()) {
            const auto note = *held;
            heldNotes_.erase(held);
            resolveHeldNote(profile, note, step);
            return step;
        }
    }

    if (const auto* existing = synth::midi::findControlForEvent(profile.controls, event)) {
        noteHint_ = false;
        const juce::String id = existing->id;
        step.litControlId = id;
        step.shownControlId = id;
        pulsingControlId_.clear(); // "pulsing until the next one arrives"
        if (typeOf(event) == synth::MessageType::cc && !synth::midi::isButtonValue(event.rawValue))
            turnIntoKnob(profile, id, step);
        return step;
    }

    if (!synth::midi::isDetectCandidate(event))
        return step;

    // The other half of a 14-bit pair whose first half just added a control: fold, don't add.
    if (synth::midi::foldIntoPairedControl(profile.controls, lastNewCc_, event)) {
        const auto id = lastNewCc_.controlId;
        pulsingControlId_ = id;
        lastNewCc_ = {};
        step.controlAdded = true; // the profile changed and must be persisted, same as an add
        step.shownControlId = id;
        turnIntoKnob(profile, id, step); // 14 bits are a range, never a button
        return step;
    }

    const auto type = typeOf(event);
    if (type == synth::MessageType::note) {
        const auto spec = synth::midi::specFromEvent(event);
        const bool isTouch = std::any_of(touchNotes_.begin(), touchNotes_.end(), [&](const synth::MessageSpec& t) {
            return t.channel == spec.channel && t.number == spec.number;
        });
        const bool isHeld = std::any_of(heldNotes_.begin(), heldNotes_.end(), [&](const RemoteEvent& note) {
            return note.specChannel == event.specChannel && note.specNumber == event.specNumber;
        });
        if (!isTouch && !isHeld)
            heldNotes_.push_back(event);
        return step;
    }

    // A pad's aftertouch is not a second pad, and an MMC command is a button and nothing else.
    const bool buttons = type_.has_value() && takesNotes();
    if (buttons && type == synth::MessageType::channelPressure)
        return step;
    if (!takesNotes() && type == synth::MessageType::mmc)
        return step;

    addControl(profile, event, step);
    return step;
}

DetectModeController::Step DetectModeController::tick(synth::ControllerProfile& profile, std::uint16_t nowMs) {
    Step step;
    if (active_)
        expireHeldNotes(profile, nowMs, step);
    return step;
}

void DetectModeController::expireHeldNotes(synth::ControllerProfile& profile, std::uint16_t nowMs, Step& step) {
    while (!heldNotes_.empty() && elapsedMs(nowMs, heldNotes_.front().timeMs) >= kTouchNoteHoldMs) {
        const auto note = heldNotes_.front();
        heldNotes_.erase(heldNotes_.begin());
        resolveHeldNote(profile, note, step);
    }
}

void DetectModeController::resolveHeldNote(synth::ControllerProfile& profile, const RemoteEvent& note, Step& step) {
    if (!takesNotes()) {
        noteHint_ = true;
        return;
    }
    if (synth::midi::findControlForEvent(profile.controls, note) == nullptr)
        addControl(profile, note, step);
}

void DetectModeController::addControl(synth::ControllerProfile& profile, const RemoteEvent& event, Step& step) {
    auto control = synth::midi::makeDetectedControl(event, profile.controls, type_);
    noteHint_ = false;
    pulsingControlId_ = control.id;
    step.shownControlId = control.id;
    step.controlAdded = true;
    lastNewCc_ = {};
    if (typeOf(event) == synth::MessageType::cc) {
        lastNewCc_ = {true, event.timeMs, event.specChannel, event.specNumber, control.id};
        if (!type_.has_value() && control.kind == synth::ControlKind::button)
            provisionalButtons_.push_back(control);
    }
    profile.controls.push_back(std::move(control));
}

// Only a button Auto added this session and nobody has retyped, renamed or moved since.
bool DetectModeController::turnIntoKnob(synth::ControllerProfile& profile, const juce::String& controlId, Step& step) {
    const auto added = std::find_if(provisionalButtons_.begin(), provisionalButtons_.end(),
                                    [&](const synth::Control& c) { return c.id == controlId; });
    if (added == provisionalButtons_.end())
        return false;
    const auto asAdded = *added;
    provisionalButtons_.erase(added);

    const auto control = std::find_if(profile.controls.begin(), profile.controls.end(),
                                      [&](const synth::Control& c) { return c.id == controlId; });
    const bool untouched =
        control != profile.controls.end() && control->kind == asAdded.kind &&
        control->layout.col == asAdded.layout.col && control->layout.row == asAdded.layout.row &&
        (control->name == asAdded.name || control->name == synth::midi::detectedControlName(control->message));
    if (!untouched)
        return false;
    control->kind = synth::ControlKind::knob;
    control->name = synth::midi::detectedControlName(control->message);
    synth::midi::placeInKindRow(*control, profile.controls);
    step.controlAdded = true;
    return true;
}

} // namespace synth::ui
