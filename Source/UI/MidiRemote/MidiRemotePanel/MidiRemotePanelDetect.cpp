// Concern: the panel's Detect mode and the Inspector's encoder auto-detect
// (docs/control/midi-remote-ui.md#detect-mode, #inspector-right). Both are fed from the ONE
// activity drain in MidiRemotePanelComponent::refreshActivity(); this unit holds what happens
// around it: the toggle, persisting what Detect found, the pulse, and the two-step prompt.
#include "MidiRemote/ControllerDetect.h"
#include "MidiRemote/MidiLearnController.h"
#include "MidiRemotePanelComponent.h"
#include "UI/MidiRemote/Detect/DetectTypeRow.h"

#include <algorithm>

namespace synth::ui {

namespace {

// "Detect 8 faders, 8 buttons": what the session has added so far, by kind.
juce::String detectUndoLabel(const synth::ControllerProfile& before, const synth::ControllerProfile& after) {
    using Kind = synth::ControlKind;
    static constexpr std::pair<Kind, const char*> kWords[] = {{Kind::knob, "knob"},       {Kind::fader, "fader"},
                                                              {Kind::button, "button"},   {Kind::pad, "pad"},
                                                              {Kind::encoder, "encoder"}, {Kind::wheel, "wheel"}};
    juce::StringArray parts;
    for (const auto& [kind, word] : kWords) {
        int added = 0;
        for (const auto& c : after.controls)
            if (c.kind == kind && std::none_of(before.controls.begin(), before.controls.end(),
                                               [&](const synth::Control& old) { return old.id == c.id; }))
                ++added;
        if (added > 0)
            parts.add(juce::String(added) + " " + word + (added == 1 ? "" : "s"));
    }
    return parts.isEmpty() ? juce::String("Detect") : "Detect " + parts.joinIntoString(", ");
}

} // namespace

void MidiRemotePanelComponent::setDetectActive(bool active) {
    if (active && !isSelectedProfileUsable())
        active = false; // nothing selected, or (in a host) a standalone-only controller that hears nothing
    detect_.setActive(active);
    toolbar_.setDetectOn(active);
    toolbar_.getTypeRow().setNoteHint(false);
    controllerSurface_.setViewFollow(active);
    if (active && learnController_ != nullptr) {
        detectRunKey_ = "detect-" + juce::Uuid().toString();
        detectHistorySerial_ = learnController_->getProfileHistorySerial();
    }
    if (!active)
        controllerSurface_.setDetectPulseControlId({});
    if (const auto* profile = findSelectedProfile(); profile != nullptr && profile->controls.empty())
        refreshSurfaceForSelectedProfile(); // the empty message differs while Detect is on
    resized();                              // the hint row changes the toolbar's height
}

// Detect's persistence and feedback, after the drain. The new controls are written with ONE
// updateProfile (which republishes the engine's snapshot and reaches the deferred live refresh),
// then the grid is rebuilt right here -- not from a cell's mouse stack -- and the drain's events
// replayed onto the fresh cells, because a rebuilt cell starts at rest and would otherwise show 0
// for the very control the user just touched.
void MidiRemotePanelComponent::commitDetectStep(const std::optional<synth::ControllerProfile>& working,
                                                bool profileChanged, const std::vector<juce::String>& litControlIds,
                                                const std::vector<synth::midi::RemoteEvent>& events) {
    if (profileChanged && working.has_value() && learnController_ != nullptr) {
        learnController_->updateProfileInRun(*working, detectRunKey_, detectUndoLabel);
        refreshSurfaceForSelectedProfile();
        controllerSurface_.setSelectedControlId(selectedControlId_);
        for (const auto& event : events)
            if (const auto* control = synth::midi::findControlForEvent(working->controls, event))
                controllerSurface_.noteActivity(control->id, event.kind, event.value);
    }

    toolbar_.getTypeRow().setNoteHint(detect_.isNoteHintShown());
    controllerSurface_.setDetectPulseControlId(detect_.getPulsingControlId());
    for (const auto& id : litControlIds)
        controllerSurface_.flashControl(id);
    controllerSurface_.tickDetectHighlights();
}

void MidiRemotePanelComponent::syncDetectWithHistory() {
    if (!detect_.isActive() || detectHistorySerial_ == learnController_->getProfileHistorySerial())
        return;
    detectHistorySerial_ = learnController_->getProfileHistorySerial();
    detect_.resetSession();
}

void MidiRemotePanelComponent::tickDetect(std::optional<synth::ControllerProfile>& working, bool& profileChanged,
                                          juce::String& shownControlId, std::uint16_t nowMs) {
    if (!detect_.hasHeldNotes())
        return;
    const auto* selected = findSelectedProfile();
    if (selected == nullptr)
        return;
    if (!working)
        working = *selected;
    const auto step = detect_.tick(*working, nowMs);
    profileChanged = profileChanged || step.controlAdded;
    if (step.shownControlId.isNotEmpty())
        shownControlId = step.shownControlId;
}

// ---- Encoder auto-detect ---------------------------------------------------------------------------

// Auto-detect's "Next" is a step with nothing to lose; every other cancellable prompt here deletes or replaces
// something, so a new caller gets the warning sign unless it is added to the question side on purpose.
juce::MessageBoxIconType MidiRemotePanelComponent::promptIconFor(const juce::String& confirmLabel) {
    return confirmLabel == "Next" ? juce::MessageBoxIconType::QuestionIcon : juce::MessageBoxIconType::WarningIcon;
}

// `confirmLabel` names the OK button of a cancellable prompt: "Next" suits auto-detect's steps, but a
// destructive confirm must say what it does ("Delete", "Replace").
void MidiRemotePanelComponent::showPrompt(const juce::String& title, const juce::String& message, bool cancellable,
                                          std::function<void(bool ok)> done, const juce::String& confirmLabel) {
    if (promptHook_) {
        promptHook_(title, message, cancellable, std::move(done));
        return;
    }
    // Async on purpose: a modal loop would stop the dock's activity tick, and auto-detect needs the
    // events that arrive WHILE its prompt is up.
    const auto options =
        cancellable
            ? juce::MessageBoxOptions::makeOptionsOkCancel(promptIconFor(confirmLabel), title, message, confirmLabel,
                                                           "Cancel", this)
            : juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::InfoIcon, title, message, "OK", this);
    juce::Component::SafePointer<MidiRemotePanelComponent> safeThis(this);
    juce::AlertWindow::showAsync(options, [safeThis, done = std::move(done)](int result) {
        if (safeThis != nullptr && done)
            done(result == 1);
    });
}

void MidiRemotePanelComponent::beginEncoderAutoDetect(const synth::Control& control) {
    if (findSelectedProfile() == nullptr)
        return;
    encoderTargetControlId_ = control.id;
    encoderDetect_.start(control.message);
    promptEncoderStep();
}

void MidiRemotePanelComponent::promptEncoderStep() {
    using Phase = synth::midi::EncoderAutoDetect::Phase;
    const bool left = encoderDetect_.phase() == Phase::turnLeft;
    showPrompt("Auto-detect encoder",
               left ? "Turn the control to the left a few clicks, then press Next."
                    : "Now turn it to the right a few clicks, then press Next.",
               true, [this](bool ok) {
                   if (!ok) {
                       encoderDetect_.cancel();
                       return;
                   }
                   advanceEncoderAutoDetect();
               });
}

void MidiRemotePanelComponent::advanceEncoderAutoDetect() {
    using Phase = synth::midi::EncoderAutoDetect::Phase;
    switch (encoderDetect_.advance()) {
    case Phase::turnRight:
        promptEncoderStep();
        break;
    case Phase::done:
    case Phase::undetermined:
        finishEncoderAutoDetect();
        break;
    default:
        break;
    }
}

// The result is applied through the same updateControl the Inspector's own combo uses. A relative
// result on a plain knob also retypes it as an encoder -- that is what the hardware is.
void MidiRemotePanelComponent::finishEncoderAutoDetect() {
    const auto result = encoderDetect_.result();
    const auto controlId = encoderTargetControlId_;
    encoderDetect_.cancel();

    if (!result.has_value()) {
        showPrompt("Auto-detect encoder",
                   "Couldn't tell how this control encodes. Try again, turning it a few clicks each way.", false, {});
        return;
    }

    const auto* profile = findSelectedProfile();
    if (profile == nullptr || learnController_ == nullptr)
        return;
    const auto it = std::find_if(profile->controls.begin(), profile->controls.end(),
                                 [&](const synth::Control& c) { return c.id == controlId; });
    if (it == profile->controls.end())
        return;

    synth::Control edited = *it;
    edited.encoding = *result;
    if (*result != synth::Encoding::abs7 && edited.kind == synth::ControlKind::knob)
        edited.kind = synth::ControlKind::encoder;
    handleControlEdited(edited);
}

} // namespace synth::ui
