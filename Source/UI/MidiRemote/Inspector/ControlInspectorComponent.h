#pragma once

#include "MidiRemote/RemoteModel.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/NonModalLabel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

// ControlInspectorComponent.h (docs/control/midi-remote-ui.md#inspector-right): the MIDI
// Remote panel's right region -- the selected control's name/kind/message spec/encoding/button
// mode, then one block per assignment (a control may carry one project + one global assignment at
// most for now, docs/control/midi-remote-ui.md#inspector-right). Takeover, range+invert and Forget
// are wired, as are the editable name and kind, the Encoding combo and Auto-detect...,
// Learn target (the assign-from-panel popover) and limits an orphaned row to Forget.
// Still inert: Relearn (re-detecting a control's message needs a panel-side learn primitive).
namespace synth::ui {

class ControlInspectorComponent : public juce::Component {
public:
    struct AssignmentRowModel {
        synth::Assignment assignment;
        juce::String scopeLabel;  // "Project" or "Global"
        juce::String drivesLabel; // "Filter . Cutoff" / the action's display name
        juce::String nodeUuid;    // empty for an action target -- click-to-locate is parameter-only
        bool isOrphaned = false;  // target no longer resolves -- warning colour
    };

    struct ControlModel {
        synth::Control control;
        bool hasControl = false; // false = "no control selected" empty state
        std::vector<AssignmentRowModel> assignments;
        /** 2+ when the surface has a multi-selection -- overrides the empty state's "No
         *  control selected" with "N controls selected" instead; every per-control field stays
         *  hidden exactly as it does for `hasControl == false`, since there is no single control's
         *  name/kind/encoding/etc. to show. 0 or 1 -- the ordinary single-control states below. */
        int selectedCount = 0;
        /** Set for a control that does something by itself: what that is, or that one of the user's own
         *  assignments stands in for it. Forget then reads Clear, since the automatic job comes back. */
        juce::String jobNote;
    };

    ControlInspectorComponent();
    ~ControlInspectorComponent() override;

    /** Structural rebuild for the newly-selected control (or the empty state). Call on selection
     *  change or whenever the selected control's own assignments change (Forget, a takeover/range
     *  edit committed elsewhere, an undo/redo restoring the project doc) -- this component holds
     *  no live state of its own between rebuilds. */
    void setControl(const ControlModel& model);

    /** The Preferences default takeover, so an assignment set to Default reads "Default (Jump)"
     *  and so on. Rebuilds the rows when it changes; Scale until set. */
    void setDefaultTakeover(synth::Takeover takeover);

    /** Parameter-target row's "Drives" label clicked -- jump to the module on the canvas. */
    std::function<void(const juce::String& nodeUuid)> onLocateRequested;
    /** A takeover/range/invert edit was committed (Enter / focus-lost / combo change) on the row
     *  for `assignment.id` -- `assignment` carries every field, already updated, ready for
     *  MidiLearnController::updateAssignment(). Fired only for a PROJECT (parameter-target) row;
     *  a global (action-target) row's takeover/range controls are disabled (Takeover "applies only
     *  to absolute continuous encodings", docs/control/midi-remote.md#takeover -- an action target
     *  is always a button). */
    std::function<void(const synth::Assignment& assignment)> onAssignmentEdited;
    /** The name, kind or encoding of the selected control was edited -- `control` carries
     *  every field, already updated, ready for MidiLearnController::updateControl(). */
    std::function<void(const synth::Control& control)> onControlEdited;
    /** "Auto-detect..." pressed (enabled only for a CC knob/encoder). */
    std::function<void(const synth::Control& control)> onAutoDetectRequested;
    /** "Learn target" pressed; `anchor` is the button, for the assign popover to hang from. */
    std::function<void(juce::Component& anchor)> onLearnTargetRequested;
    /** "Forget" on the row for `assignmentId`. */
    std::function<void(const juce::String& assignmentId)> onForgetRequested;

    /** Test seam: whether the control's fields are shown (or fading in) rather than gone (or fading out). */
    bool areFieldsShownForTest() const { return fieldsFade_.isShown(); }

    /** Test seam: the model setControl() last built, for asserting selectedCount/hasControl
     *  without a real screenshot. */
    const ControlModel& getModelForTest() const noexcept { return model_; }

    void resized() override;
    void paint(juce::Graphics& g) override;

private:
    class AssignmentRow;

    void rebuildRows();
    void fireControlEdited();

    ControlModel model_;
    synth::Takeover defaultTakeover_ = synth::Takeover::scale;
    synth::ui::NonModalLabel nameLabel_;
    juce::ComboBox kindCombo_;
    juce::Label messageSpecLabel_;
    juce::TextButton relearnButton_{"Relearn"}; // disabled -- needs the panel-side learn primitive
    juce::ComboBox encodingCombo_;
    juce::TextButton autoDetectButton_{"Auto-detect..."};
    juce::TextButton learnTargetButton_{"Learn target"};
    juce::Label buttonModeLabel_;
    juce::Label jobNoteLabel_;
    // "Follow selection (focus bank)"
    // (see docs/control/midi-remote.md#focus-bank).
    juce::ToggleButton focusBankToggle_{"Follow selection (focus bank)"};

    juce::OwnedArray<AssignmentRow> assignmentRows_;

    // The control's own fields fade in and out as one group when a control is selected or the selection
    // empties (docs/layout/animation.md#fading-things-in-and-out); the name line stays.
    FadeVisibility fieldsFade_{&kindCombo_,       &messageSpecLabel_,  &relearnButton_,
                               &encodingCombo_,   &autoDetectButton_,  &buttonModeLabel_,
                               &focusBankToggle_, &learnTargetButton_, &jobNoteLabel_};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ControlInspectorComponent)
};

} // namespace synth::ui
