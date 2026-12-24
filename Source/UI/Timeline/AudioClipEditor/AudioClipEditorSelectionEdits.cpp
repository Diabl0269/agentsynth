// AudioClipEditorComponent: selecting a part of the audio with the mouse or the keys, and what can be done with it. One
// list of actions feeds the strip, the right-click menu and the keys, so a new edit is one more entry in it.
//
// The press rule, in the Select tool: a handle that is drawn under the pointer takes the press first, whatever it is (a
// fade corner, the volume line), and only a press no handle wants starts a selection. ClipFadeGainHandles::press alone
// decides what a handle covers. In the Range tool every press selects.

#include "AudioClipEditorComponent.h"

#include "AppUndoManager.h"
#include "AudioClipEditorSelection.h"
#include "AudioClipEditorViewport.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr const char* kKeepActionId = "timelineClipKeepSelection";
const juce::KeyPress kKeepFallback('k', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier, 0);

juce::String withKey(const juce::String& text, const juce::String& key) {
    return key.isEmpty() ? text : text + " (" + key + ")";
}
} // namespace

void AudioClipEditorComponent::wireSelection() {
    AudioClipEditorSelection::Host host;
    host.span = [this] { return span_; };
    host.beatToX = [this](double beat) { return beatToX(beat); };
    host.body = [this] {
        const int top = canvasTop() + kBodyPad;
        return juce::Rectangle<int>(0, top, getWidth(), std::max(0, getHeight() - kBodyPad - top));
    };
    host.changed = [this] {
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    };
    const auto can = [this](SelectionEdit edit) { return [this, edit] { return canApplySelectionEdit(edit); }; };
    const auto run = [this](SelectionEdit edit) { return [this, edit] { applySelectionEdit(edit); }; };
    using synth::theme::Icon;
    std::vector<AudioClipEditorStrip::Action> actions{
        {"audioEditorSelectionDelete", "Delete", Icon::ModuleDelete,
         [] { return juce::String("Remove the selected part and leave a gap (Delete)"); }, can(SelectionEdit::Delete),
         run(SelectionEdit::Delete)},
        {"audioEditorSelectionKeep", "Keep only this", Icon::ClipKeepOnly,
         [this] {
             return withKey("Remove everything except the selected part",
                            shortcutHintFor(lane_.getShortcutManager(), kKeepActionId, kKeepFallback));
         },
         can(SelectionEdit::KeepOnly), run(SelectionEdit::KeepOnly)},
        {"audioEditorSelectionSplit", "Split at edges", Icon::ToolSplit,
         [] { return juce::String("Cut the clip where the selected part starts and ends"); },
         can(SelectionEdit::SplitAtEdges), run(SelectionEdit::SplitAtEdges)}};
    selection_ = std::make_unique<AudioClipEditorSelection>(*this, std::move(host), std::move(actions));
}

std::optional<AudioClipSpan> AudioClipEditorComponent::selectedPart() const {
    return isOpen() ? selection_->part() : std::nullopt;
}

//==============================================================================
// ---- Mouse and keys ----
void AudioClipEditorComponent::beginSelection(const juce::MouseEvent& e) {
    if (e.y >= canvasTop())
        selection_->press(snappedBeatAtX(e.x), e.mods.isShiftDown());
}

// Shift+Left and Shift+Right carry the moving end to the next grid line. With nothing selected they start at the
// playhead, or at the current piece when the playhead is elsewhere, so the first step always shows something.
void AudioClipEditorComponent::stepSelection(int direction) {
    const double bar = beatsPerBarFor(transport_);
    const double step = keyStepBeats();
    const auto snapped = [&](double beat) { return timelineView_.snapBeat(beat, bar); };
    double anchor = 0.0;
    double from = 0.0;
    if (const auto moving = selection_->movingEdge()) {
        from = *moving;
    } else {
        const bool atPlayhead = hasPlayhead_ && playheadBeat_ >= span_.start && playheadBeat_ < span_.end;
        anchor = from = std::clamp(atPlayhead ? snapped(playheadBeat_) : currentStart_, span_.start, span_.end);
    }
    double to = snapped(from + direction * step);
    if (std::abs(to - from) > step * 1.001) // an end off the grid: its near line first, never one beyond
        to -= direction * step;
    selection_->extendFrom(anchor, to);
    revealBeat(std::clamp(to, span_.start, span_.end));
}

void AudioClipEditorComponent::revealBeat(double beat) {
    const double x = beatToX(beat);
    const double right = (double)(getWidth() - kRightPad);
    if (x < (double)kGutter)
        viewport_->scrollPixels(x - (double)kGutter);
    else if (x > right)
        viewport_->scrollPixels(x - right);
}

// These also answer while a strip button has the keyboard, so a key means the same on the waveform and on the strip.
bool AudioClipEditorComponent::handleSelectionKey(const juce::KeyPress& key) {
    for (const int direction : {-1, 1}) {
        const int code = direction < 0 ? juce::KeyPress::leftKey : juce::KeyPress::rightKey;
        if (key == juce::KeyPress(code, juce::ModifierKeys::shiftModifier, 0)) {
            stepSelection(direction);
            return true;
        }
    }
    if (!selection_->part().has_value())
        return false;
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
        applySelectionEdit(SelectionEdit::Delete);
        return true;
    }
    if (keyMatches(key, kKeepActionId, kKeepFallback)) {
        applySelectionEdit(SelectionEdit::KeepOnly);
        return true;
    }
    return false;
}

//==============================================================================
// ---- The edits ----
bool AudioClipEditorComponent::canApplySelectionEdit(SelectionEdit edit) const {
    const auto* d = doc();
    const auto part = selectedPart();
    if (d == nullptr || !part.has_value())
        return false;
    const auto holds = audiospan::contentsOf(*d, span_, *part);
    switch (edit) {
    case SelectionEdit::Delete:
        return holds.audio;
    case SelectionEdit::KeepOnly:
        return holds.audio && holds.audioOutside; // over a gap it would remove everything there is
    case SelectionEdit::SplitAtEdges:
        return holds.cutsAPiece;
    }
    return false;
}

// One undo step each. Only the pieces shown are cut and removed: another clip lying over them on the same track keeps
// its audio, which a range edit on the whole track would not promise.
void AudioClipEditorComponent::applySelectionEdit(SelectionEdit edit) {
    auto* d = doc();
    const auto part = selectedPart();
    if (d == nullptr || !part.has_value() || !canApplySelectionEdit(edit) ||
        TrackFreezeUi::refuseEdit(lane_.getFreezeUi(), *d, span_.track))
        return;
    const auto span = span_; // the edit reaches refreshFromDoc, which may close the editor
    const double spb = lane_.secondsPerBeat();
    selection_->clear(); // first, so the strip leaves as it was, not greyed by its own edit
    std::vector<synth::ClipId> inside;
    const auto mutate = [&] {
        inside = audiospan::cutAtEdges(*d, span, *part, spb);
        if (edit == SelectionEdit::SplitAtEdges)
            return;
        const bool removeInside = edit == SelectionEdit::Delete;
        for (const auto id : audiospan::piecesIn(*d, span))
            if ((std::find(inside.begin(), inside.end(), id) != inside.end()) == removeInside)
                d->removeClip(id);
    };
    if (auto* undo = undoManager())
        undo->recordTimelineChange(*d, mutate);
    else
        mutate();
    if (isOpen() && edit != SelectionEdit::Delete && !inside.empty())
        selectPiece(inside.front());
}

juce::PopupMenu AudioClipEditorComponent::buildSelectionMenu() {
    juce::PopupMenu menu;
    const auto add = [&](const char* text, SelectionEdit edit, const juce::String& key) {
        juce::PopupMenu::Item item(text);
        item.setEnabled(canApplySelectionEdit(edit));
        item.shortcutKeyDescription = key;
        item.action = [this, edit] { applySelectionEdit(edit); };
        menu.addItem(item);
    };
    add("Delete", SelectionEdit::Delete, "Delete");
    add("Keep only this", SelectionEdit::KeepOnly,
        shortcutHintFor(lane_.getShortcutManager(), kKeepActionId, kKeepFallback));
    add("Split at edges", SelectionEdit::SplitAtEdges, {});
    return menu;
}

} // namespace synth::ui
