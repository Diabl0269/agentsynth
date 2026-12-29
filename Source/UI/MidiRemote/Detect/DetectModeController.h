#pragma once

#include "MidiRemote/ControllerDetect.h"
#include "MidiRemote/RemoteEngine/RemoteEvent.h"
#include "MidiRemote/RemoteModel.h"

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

// DetectModeController.h (docs/control/midi-remote-ui.md#detect-mode): the state and
// decision half of the panel's Detect toggle, kept apart from any component so it is headless-
// testable. The panel feeds it every activity event of the SELECTED profile's device (from its
// single RemoteEngine::drainActivity pass) and acts on what comes back; this class never touches
// the engine, the store or a component -- which is exactly how "Detect never consumes, never
// assigns, never touches the patch's MIDI flow" holds by construction.
namespace synth::ui {

class DetectModeController {
public:
    struct Step {
        bool controlAdded = false;   // the profile changed and must be persisted
        juce::String litControlId;   // an EXISTING control the event belongs to; empty when none
        juce::String shownControlId; // the newest or touched control, the one the view should show
    };

    /** How long a new note waits before it becomes a control: a fader's touch sensor sends a note just before
     *  the fader's own movement, and that movement drops it. */
    static constexpr int kTouchNoteHoldMs = 400;

    /** Either direction starts clean: type Auto, nothing held, nothing provisional. */
    void setActive(bool active);
    bool isActive() const noexcept { return active_; }

    /** The type every new control takes; empty is Auto (guessed from the message). */
    void setType(std::optional<synth::ControlKind> type);
    std::optional<synth::ControlKind> getType() const noexcept { return type_; }

    /** While active: a message no control on `profile` claims adds one (touch order, in its type's row) and it
     *  becomes the pulsing control; an existing control's message reports it as lit and ends the pulse.
     *  Inactive: a no-op. `profile` is a working copy the caller persists once after the drain, only when a
     *  step reported controlAdded. A CC that arrives within kPairedHalvesWindowMs of the CC n / n+32 partner
     *  that just added a control folds into it as a 14-bit control instead of adding a second. A control Auto
     *  added as a button this session turns into a knob at its first value between 0 and 127. */
    Step handleEvent(synth::ControllerProfile& profile, const synth::midi::RemoteEvent& event);

    /** Call after each drain (also an empty one) with the low 16 bits of the millisecond counter: notes held
     *  for kTouchNoteHoldMs with no movement become controls, or show the note hint under a type that takes
     *  no notes. */
    Step tick(synth::ControllerProfile& profile, std::uint16_t nowMs);
    bool hasHeldNotes() const noexcept { return !heldNotes_.empty(); }

    /** After an undo or redo mid-session: the next control starts clean. Detect and its type stay. */
    void resetSession();

    /** True after a note that added nothing because the chosen type takes none. */
    bool isNoteHintShown() const noexcept { return noteHint_; }

    /** The control that should pulse until the next message arrives; empty when none. */
    const juce::String& getPulsingControlId() const noexcept { return pulsingControlId_; }

private:
    bool takesNotes() const noexcept;
    void expireHeldNotes(synth::ControllerProfile& profile, std::uint16_t nowMs, Step& step);
    void resolveHeldNote(synth::ControllerProfile& profile, const synth::midi::RemoteEvent& note, Step& step);
    bool turnIntoKnob(synth::ControllerProfile& profile, const juce::String& controlId, Step& step);
    void addControl(synth::ControllerProfile& profile, const synth::midi::RemoteEvent& event, Step& step);

    bool active_ = false;
    bool noteHint_ = false;
    std::optional<synth::ControlKind> type_;
    juce::String pulsingControlId_;
    synth::midi::DetectedCc lastNewCc_; // the CC that added the newest control, for 14-bit pairing
    std::vector<synth::midi::RemoteEvent> heldNotes_;
    std::vector<synth::MessageSpec> touchNotes_;     // notes movement followed: ignored for the session
    std::vector<synth::Control> provisionalButtons_; // as Auto added them, to spot a later hand edit
};

} // namespace synth::ui
