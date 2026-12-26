// TimelinePanelStrips.cpp
//
// The edit-tool strip (getToolButton/setActiveTool), the piano-roll
// open/close pair and the snap selector's setup.
// TimelinePanelComponent is declared in TimelinePanelComponent.h; sibling
// TimelinePanel*.cpp files in this directory hold the rest of the class.

#include "ShortcutManager/ShortcutManager.h"
#include "TimelinePanelComponent.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/EditToolStrip.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelineSnapNames.h"

namespace synth::ui {

//==============================================================================
// ---- Edit-tool strip ----

// Exposed so a test can click one rather than synthesise a key press.
juce::DrawableButton* TimelinePanelComponent::getToolButton(EditTool tool) const noexcept {
    return &toolStrip_->getButton(tool);
}

// Owned here (rather than by the clip-lane area or the roll individually) because the two share a
// rect -- only one is ever visible -- and a tool row that changed meaning depending on which
// editor happened to be showing would be a trap. Setting it pushes the tool into BOTH editors and
// lights the matching strip button; the number keys (1/2/3/4/5/7/8) and the buttons are the two ways
// a user reaches it.
void TimelinePanelComponent::setActiveTool(EditTool tool) {
    const bool changed = tool != activeTool_;
    activeTool_ = tool;
    // Both editors, always — they share the lanes rect and swap at will, so a tool that only
    // reached the visible one would silently change meaning the moment a clip was opened.
    clipLaneArea_.setActiveTool(tool);
    pianoRoll_.setActiveTool(tool);
    if (audioEditor_ != nullptr)
        audioEditor_->editor.setActiveTool(tool);
    // The automation lanes have no tool row of their own either (see automationToolFor).
    automationLanes_.setEditTool(tool);
    // Set explicitly rather than leaning on the radio group: this method is also reached from the number keys and from
    // MainComponent, where no button was clicked at all.
    toolStrip_->showActive(tool);
    if (changed)
        announceTool(tool);
}

// The hint a tool change shows ("Range tool (2)"), like Cubase's status line. Sent only when the tool really changed
// (the same tool again, a restore and construction say nothing) and the Settings switch is on, read at use time. The
// key text is the live binding, so a rebound tool quotes its new key; the message goes to the status bar, which fades
// it.
void TimelinePanelComponent::announceTool(EditTool tool) {
    if (!onToolHint)
        return;
    if (appProperties_ != nullptr)
        if (auto* settings = appProperties_->getUserSettings())
            if (!settings->getBoolValue(kTimelineToolHintKey, true))
                return;
    const auto fallback = juce::KeyPress('0' + editToolKeyDigit(tool), juce::ModifierKeys::noModifiers, 0);
    const auto key = shortcutHintFor(shortcuts_, "timelineTool" + juce::String(editToolName(tool)), fallback);
    onToolHint(key.isEmpty() ? juce::String(editToolName(tool)) + " tool"
                             : juce::String(editToolName(tool)) + " tool (" + key + ")");
}

void TimelinePanelComponent::lookAndFeelChanged() {
    placeRollViewSwitch(); // the drum toolbar's text widths follow the theme
}

//==============================================================================
void TimelinePanelComponent::openPianoRoll(synth::ClipId id) {
    if (audioEditor_->editor.isOpen())
        closeAudioClipEditor();
    pianoRoll_.openClip(id);
    if (!pianoRoll_.isOpen())
        return; // id didn't resolve to a live clip — PianoRollComponent::openClip's own contract

    // The clip lanes fade out as the roll fades in (FadeVisibility); both are laid out at once, only the opacity runs.
    clipLaneFade_.setShown(false);
    rollFade_.setShown(true);
    playhead_.setLocalPlayheadClient(&pianoRoll_);
    pianoRoll_.setDrumKitTrack(isDrumKitClip(id));
    pianoRoll_.grabKeyboardFocus();
    // The lanes region is carved DIFFERENTLY once the roll is open — it reserves a toolbar row above
    // the ruler (see resized()) — and isOpen() is what that carve-up branches on, so the layout has
    // to be re-run now rather than waiting for the next resize.
    resized();
    // The ruler now labels the ROLL's beats (offset by its keys gutter, plus the scale-assist
    // panel's width while THAT is open too — see PianoRollComponent::leftGutterWidth), so the bar
    // numbers above show the edited clip's real timeline position instead of wherever the lanes
    // were scrolled.
    ruler_.setMappingOverride(&pianoRoll_.getRollViewState(), pianoRoll_.leftGutterWidth());
    // Which rows of the overlay are still its own just changed — one repaint, on a user action,
    // never per tick.
    playhead_.repaint();
}

// Leaving mirrors entering: the roll cross-fades away over the lanes as it was, not as the empty roll closeRoll()
// leaves behind -- a picture of it is taken first (by the roll's onAboutToClose when the roll closes itself, here when
// the panel closes it) and fades; the emptied roll itself hides at once.
void TimelinePanelComponent::closePianoRoll() {
    if (pianoRoll_.isOpen())
        rollLeaving_.capture(pianoRoll_);
    pianoRoll_.closeRoll();
    if (rollLeaving_.play())
        rollFade_.snapTo(false);
    else
        rollFade_.setShown(false); // the (now empty) roll fades out as the clip lanes fade back in
    clipLaneFade_.setShown(true);
    clipLaneArea_.grabKeyboardFocus();
    resized(); // the toolbar row goes away and the ruler moves back to the top — same reason as above
    ruler_.setMappingOverride(nullptr, 0); // back to the shared lanes mapping
    playhead_.repaint();                   // the overlay owns its whole rect again
}

// The snap selector's items and change handler. Split out of the constructor, which sits at its function-size ratchet.
void TimelinePanelComponent::initSnapCombo() {
    addAndMakeVisible(snapCombo_);
    snapCombo_.setComponentID("timelineSnapCombo");
    // Items in enum order, so the item id is the snap value's int plus one and a persisted value maps straight back.
    snapCombo_.setChoices(snapValueNames());
    snapCombo_.setTitle("Snap grid");
    snapCombo_.setTooltip("Snap grid: straight, triplet or dotted note values");
    snapCombo_.setSelectedId((int)viewState_.snap + 1, juce::dontSendNotification);
    // A pick from the combo is just setSnapValue() with the id decoded — the shortcut layer, the
    // grid cycle and this menu therefore share ONE writer (which is also the one place the choice
    // is persisted and the grid painters are repainted).
    snapCombo_.onChange = [this] { setSnapValue((TimelineViewState::Snap)(snapCombo_.getSelectedId() - 1)); };
}

} // namespace synth::ui
