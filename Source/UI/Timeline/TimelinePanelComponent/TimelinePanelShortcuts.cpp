// TimelinePanelShortcuts.cpp
//
// The timeline panel's keyboard shortcut dispatch: matchesAction() and keyPressed() -- edit-tool
// digits, snap/loop/follow-playhead toggles, loop-locator jumps, loop-the-selection.
// TimelinePanelComponent is declared in TimelinePanelComponent.h; sibling
// TimelinePanel*.cpp files in this directory hold the rest of the class.

#include "Timeline/ClipSourceTime.h"
#include "TimelinePanelComponent.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorHost.h"
#include "UI/Timeline/EditToolStrip.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/ClipSplitAtPlayhead.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelinePanelComponent/MakeSectionKey.h"
#include "UI/Timeline/TimelineSectionStrip/TimelineSectionStrip.h"
#include "UI/Timeline/TimelineViewFit.h"

namespace synth::ui {

namespace {
// A bare (unmodified) keypress — the shape every one of this panel's own default bindings has.
juce::KeyPress plainKey(int keyCode) noexcept { return juce::KeyPress(keyCode, juce::ModifierKeys::noModifiers, 0); }

// The follow-mode key with no manager installed: the same per-platform chord resetToDefaults() gives it.
juce::KeyPress followModeCycleDefault() noexcept {
    const auto mods = ShortcutManager::hostDefaultsPlatform() == ShortcutManager::DefaultsPlatform::Mac
                          ? juce::ModifierKeys(juce::ModifierKeys::ctrlModifier)
                          : juce::ModifierKeys(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
    return juce::KeyPress('f', mods, 0);
}

// The ShortcutManager action id that picks `tool`. Derived from editToolName() rather than written
// out as a second table, so adding a tool cannot leave a digit unbound here while EditTool.h,
// the button strip and the tooltips all already know about it — the ids in
// ShortcutManager::resetToDefaults() are exactly "timelineTool" + this name.
juce::String toolActionIdFor(synth::ui::EditTool tool) { return "timelineTool" + juce::String(editToolName(tool)); }

// Item: P (loop the selection) also ARMS looping by default; Preferences can turn the arming off
// so P only places the locators (Cubase's behaviour). Read at key time — no cached copy to drift.
constexpr const char* kTimelineLoopSelectionArmsPropertyKey = "timelineLoopSelectionArms";

// The Select tool's own key, by the same two paths keyPressed's tool digits use: the rebindable action with a
// manager (matchesAction's rule), the typed character without one (Shift or Cmd make it some other key).
bool isSelectToolKey(const ShortcutManager* shortcuts, const juce::KeyPress& key) {
    const auto selectKey = plainKey('0' + editToolKeyDigit(EditTool::Select));
    if (shortcuts != nullptr)
        return ShortcutManager::keyPressMatches(shortcuts->getBinding(toolActionIdFor(EditTool::Select)), key);
    if (key.getModifiers().isCommandDown() || key.getModifiers().isShiftDown())
        return false;
    const int typed = (int)key.getTextCharacter();
    return (typed != 0 ? typed : key.getKeyCode()) == selectKey.getKeyCode();
}
} // namespace

std::vector<std::pair<juce::Component*, juce::String>> TimelinePanelComponent::getShortcutHintTargets() {
    std::vector<std::pair<juce::Component*, juce::String>> targets;
    for (auto tool : kAllEditTools)
        targets.emplace_back(getToolButton(tool), toolActionIdFor(tool));
    targets.emplace_back(&toolStrip_->getPen(), "timelineShapeMenu");
    targets.emplace_back(&snapToggleButton_, "timelineSnapToggle");
    targets.emplace_back(&followPlayheadButton_, "timelineFollowPlayheadToggle");
    targets.emplace_back(&addTrackButton_, "openAddTrackMenu");
    targets.emplace_back(&transportBar_.getSongKeyField(), "setSongKey");
    return targets;
}

// The same three lines PianoRollComponent::matchesAction runs -- deliberately duplicated rather
// than shared, because factoring it out would mean a header both surfaces include just to hold a
// two-branch comparison, and the contract (not the code) is the thing that has to stay identical.
bool TimelinePanelComponent::matchesAction(const juce::KeyPress& key, const juce::String& actionId,
                                           const juce::KeyPress& fallback) const {
    if (shortcuts_ == nullptr)
        return key == fallback;
    const auto binding = shortcuts_->getBinding(actionId);
    // An invalid binding is "this action has no key": either the user cleared it, or this build's
    // ShortcutManager has never heard of the id (getBinding answers an unknown id with a
    // default-constructed KeyPress). Falling back to `fallback` here would resurrect a key the user
    // deliberately unbound, so it deliberately does not. keyPressMatches rather than == so a user
    // rebind onto a Shift-chorded symbol key survives the macOS peer delivering the SHIFTED
    // character as the key code (see ShortcutManager::keyPressMatches).
    return ShortcutManager::keyPressMatches(binding, key);
}

namespace {
// What P loops with a clip editor open: all the audio editor shows (however many pieces a cut left), else the clip
// the piano roll or drum machine has open.
std::optional<std::pair<double, double>> openEditorSpan(const synth::TimelineDoc& doc,
                                                        const AudioClipEditorComponent& audio, synth::ClipId openClip) {
    if (audio.isOpen()) {
        const auto part = audio.selectedPart().value_or(audio.getSpan()); // what is selected in it, else all of it
        return std::make_pair(part.start, part.end);
    }
    if (const auto* clip = doc.getClip(openClip))
        return std::make_pair(clip->startBeat, clip->startBeat + clip->lengthBeats);
    return std::nullopt;
}
} // namespace

bool TimelinePanelComponent::keyPressed(const juce::KeyPress& key) {
    if (handleTempoTapKey(key) || topBarKeys_->handleKey(key))
        return true;
    if (handleAddTrackButtonKey(key))
        return true;
    if (handleFolderKey(key))
        return true;
    if (handleTakeKey(key))
        return true;

    // Cmd+Shift+T / Tab land on the panel ROOT, not on any row (docs/control/shortcuts.md's Focus
    // regions section), so the keys that carry a keyboard-only user into the track headers and clips
    // are claimed here. Scoped to REAL focus being on THIS exact component (never "focus is somewhere
    // in the panel") so it can't steal a key the clip lane or piano roll haven't claimed for
    // themselves -- those two still own every other keystroke that reaches this method by bubbling.
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    if ((focused == this || focused == &trackHeaderWidthHandle_ || focused == sectionStrip_.get()) &&
        handleRootFocusKey(key))
        return true;

    // Cmd+Left / Cmd+Right glide the cursor while held (TimelinePanelCursorGlide.cpp).
    if (handleCursorGlideKey(key))
        return true;

    // Shift+digit shapes, Draw-again and the lane range's keys, before the bare tool digits below.
    if (handleDrawShapeKey(key))
        return true;

    // The Select key while Select is already the tool steps the clip edge Sizing mode, as in Cubase.
    if (activeTool_ == EditTool::Select && isSelectToolKey(shortcuts_, key)) {
        if (!keyedWhileClosed_) // closed, nobody sees the sizing mode change: the key just keeps Select
            clipSizingButton_->choose(synth::nextClipSizingMode(clipSizingButton_->getMode()));
        return true;
    }

    // Number keys pick a tool, BEFORE the letter keys below.
    //
    // With a ShortcutManager installed each digit is one rebindable action ("timelineToolSplit" and
    // friends), resolved through matchesAction — so an unset id has no key, and Ctrl+Shift+1 (the
    // grid command) can never be mistaken for a bare 1, because juce::KeyPress equality is exact on
    // modifiers.
    //
    // With NO manager (headless tests, embeddings with no settings store) the pre-shortcut behaviour
    // is kept verbatim: the digits come off editToolForKeyChar, command-modified digits are left
    // alone (a host/app menu shortcut owns those), and the digits EditTool.h reserves — 6 and 9 —
    // return false and keep whatever meaning they have elsewhere. That fallback reads the TEXT
    // CHARACTER first, which is what a real keystroke carries on a layout where the digit needs a
    // modifier; the manager path cannot do that, since a modifier there is part of the binding.
    if (shortcuts_ != nullptr) {
        for (auto tool : kAllEditTools) {
            if (matchesAction(key, toolActionIdFor(tool), plainKey('0' + editToolKeyDigit(tool)))) {
                setActiveTool(tool);
                return true;
            }
        }
    } else if (!key.getModifiers().isCommandDown()) {
        const int typed = (int)key.getTextCharacter();
        if (const auto tool = editToolForKeyChar(typed != 0 ? typed : key.getKeyCode())) {
            setActiveTool(tool.value());
            return true;
        }
    }

    // The view-wide keys. They fire when the key was NOT consumed by the focused child (JUCE bubbles
    // unhandled keys up the parent chain), so they cover every focus target inside the timeline —
    // track headers, the lanes, the roll (which consumes Q itself) — and MainComponent forwards them
    // here from any other area that passed them on too (they are global in ShortcutScope.cpp).

    // J = toggle grid magnetism (Cubase's snap key). Shares "timelineSnapToggle" with the roll: one
    // binding, one key, whichever surface has focus. Deliberately NOT Q any more — Q is Cubase's
    // quantise, which is what the roll uses it for, so one letter meant two verbs depending on
    // which timeline surface happened to have focus.
    if (matchesAction(key, "timelineSnapToggle", plainKey('j'))) {
        setSnapEnabled(!viewState_.snapEnabled);
        if (onShowMessage)
            onShowMessage(viewState_.snapEnabled ? "Snap on" : "Snap off");
        return true;
    }

    // Bare L (loop) is not handled here: it is the General command transportToggleLoop, which MainComponent
    // dispatches from every focus region, this panel's included.

    // F = follow playhead on/off — the transport strip's follow button as a key; global like J: it
    // works whichever surface has focus, the roll included
    // (setFollowPlayheadEnabled already persists the choice and forwards the flag into the roll).
    if (matchesAction(key, "timelineFollowPlayheadToggle", plainKey('f'))) {
        setFollowPlayheadEnabled(!isFollowPlayheadEnabled());
        if (onShowMessage)
            onShowMessage(isFollowPlayheadEnabled() ? "Follow playhead on" : "Follow playhead off");
        return true;
    }

    // Ctrl+F (Ctrl+Alt+F off the Mac) = switch the follow mode between Page and Smooth; follow itself stays as it is.
    if (matchesAction(key, "timelineFollowModeCycle", followModeCycleDefault())) {
        setFollowMode(otherFollowMode(getFollowMode()));
        if (onShowMessage)
            onShowMessage(juce::String("Follow: ") + followModeName(getFollowMode()));
        return true;
    }

    // Option+1 / Option+2 = park the cursor on the left / right loop locator.
    //
    // Surface-resolved, not a command: it acts on the timeline's own transport, and there is
    // nothing for it to do on any other surface. A DEGENERATE or unset span (end <= start, which is
    // also what "no locators yet" looks like) is a no-op that returns false, so the keystroke stays
    // available to whatever else might claim it rather than being silently swallowed.
    //
    // REACHABILITY: setting locators by dragging the RULER — the obvious way to do it — leaves
    // focus wherever it was, so the keystroke usually starts outside this panel. Both ids are global
    // (ShortcutScope.cpp): MainComponent forwards them here from any area that passed them on.
    if (transport_ != nullptr) {
        const juce::ModifierKeys alt{juce::ModifierKeys::altModifier};
        const bool toStart = matchesAction(key, "timelineJumpToLocator1", juce::KeyPress('1', alt, 0));
        const bool toEnd = matchesAction(key, "timelineJumpToLocator2", juce::KeyPress('2', alt, 0));
        if (toStart || toEnd) {
            const auto snap = transport_->getDisplaySnapshot();
            if (!(snap.loopEndPpq > snap.loopStartPpq))
                return false;
            playhead_.armLocateGlide();
            transport_->locateBeat(toStart ? snap.loopStartPpq : snap.loopEndPpq);
            // The playhead overlay picks the new position up on the panel's next 10 Hz poll; the
            // ruler needs no repaint (the locators themselves did not move).
            return true;
        }
    }

    // Shift+Cmd+J = make a section, whichever timeline surface has focus (the clip lane takes it first when it holds a
    // range; the strip and the panel root bubble here, and MainComponent forwards it from outside the timeline): from
    // the Range tool's span, else the loop locators. The new block opens its name for typing. With nothing to make it
    // from, a toast says what to do, so the key never does nothing silently.
    if (matchesAction(
            key, "timelineMakeSection",
            juce::KeyPress('j', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::commandModifier, 0))) {
        if (clipEditorOpen())
            return false;
        const auto span = makeSectionKeySpan(clipLaneArea_, transport_, doc_);
        if (span && span->blocked) {
            if (onShowMessage)
                onShowMessage("Those bars already hold a section: pick bars outside it to make a new one");
        } else if (span) {
            const bool made =
                span->fromRange
                    ? clipLaneArea_.applyRangeChoice(TimelineClipLaneArea::RangeChoice::MakeSection)
                    : sectionStrip_->makeSectionFromRange(span->startBeat, span->endBeat, !keyedWhileClosed_).isValid();
            if (made && keyedWhileClosed_ && onShowMessage) // closed, no name editor opens: the toast says it was made
                onShowMessage("Section made");
        } else if (onShowMessage)
            onShowMessage("Select bars with the Range tool or set the loop, then press it again to make a section");
        return true;
    }

    // Opt+X = split at the playhead, whichever timeline surface has focus (a clip, a track row, the ruler): the
    // selected clips, else every clip the playhead is inside, cut at its exact beat as one undo step. Playing or
    // paused alike. With the piano roll or drum machine open the key is theirs; the audio editor cuts the pieces shown.
    if (matchesAction(key, "timelineSplitAtPlayhead", juce::KeyPress('x', juce::ModifierKeys::altModifier, 0))) {
        auto& audio = audioEditor_->editor; // open, it cuts only the pieces it shows
        if (clipEditorOpen() && !audio.isOpen())
            return false;
        return splitAtPlayhead();
    }

    // Z / Shift+Z / Alt+Z = zoom to the selection / song / loop, Alt+Shift+Z = back to the previous zoom (the view
    // glides). With a clip editor open the keys are the editor's.
    if (const auto fit = viewfit::kindForKey(shortcuts_, key); fit && !clipEditorOpen())
        return viewFit().run(*fit);

    // P = loop the selection. With the roll open the "selection" is the edited clip; otherwise the
    // lane area already handles P itself when focused — this is the fallback for other focus
    // targets inside the panel (same span, same setLoop the lane's callback performs).
    if (matchesAction(key, "timelineLoopSelection", plainKey('p')) && transport_ != nullptr) {
        std::optional<std::pair<double, double>> span;
        if (clipEditorOpen() && doc_ != nullptr) {
            span = openEditorSpan(*doc_, audioEditor_->editor,
                                  pianoRoll_.isOpen() ? pianoRoll_.getClipId() : drum_->grid.getClipId());
        } else {
            span = clipLaneArea_.getSelectedClipSpan();
        }
        if (!span || !(span->second > span->first))
            return false;
        // Whether P also ARMS looping is a preference (default yes); off means "place the
        // locators, keep the current loop state" — Cubase's reading.
        bool arm = true;
        if (appProperties_ != nullptr && appProperties_->getUserSettings() != nullptr)
            arm = appProperties_->getUserSettings()->getBoolValue(kTimelineLoopSelectionArmsPropertyKey, true);
        transport_->setLoop(span->first, span->second, arm || transport_->getDocumentState().loopEnabled);
        refreshLoopViews();
        return true;
    }

    return false;
}

void TimelinePanelComponent::refreshLoopViews() {
    ruler_.viewChanged();
    sectionStrip_->repaint();
    tempoLane_->viewChanged();
}

bool TimelinePanelComponent::splitAtPlayhead() {
    if (doc_ == nullptr || transport_ == nullptr)
        return false;
    const auto& audio = audioEditor_->editor;
    const auto result = splitatplayhead::splitAt(*doc_, audio.isOpen() ? audio.pieces() : clipSelection_.getSelected(),
                                                 transport_->getDisplaySnapshot().ppq, clipLaneArea_.songTempo(),
                                                 undoManager_, &freezeUi());
    if (onShowMessage && splitatplayhead::messageFor(result).isNotEmpty())
        onShowMessage(splitatplayhead::messageFor(result));
    return true;
}

} // namespace synth::ui
