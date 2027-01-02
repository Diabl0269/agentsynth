// PianoRollMidiFunctions.cpp
//
// The piano roll's Functions chip: legato, fixed length, transpose, velocity, delete overlapping and duplicate notes.
// The maths is Timeline/MidiFunctions.h; this unit picks the target notes (the selection, or every note when nothing
// is selected, like Quantise), writes the result as ONE undo step and tells the notes to glide.

#include "AppUndoManager.h"
#include "PianoRollComponent.h"
#include "PianoRollFixes.h"
#include "PianoRollInternal.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/MidiFunctions.h"
#include "UI/Layout/DestructiveRow.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/PianoRoll/NoteGlide.h"
#include "UI/PianoRoll/VelocityLane/PianoRollVelocityLane.h"

namespace synth::ui {

using namespace synth::ui::detail;

bool PianoRollComponent::performMidiFunction(const synth::midifn::Request& asked) {
    const auto* clip = doc_ != nullptr && clipId_.isValid() ? doc_->getClip(clipId_) : nullptr;
    if (clip == nullptr || clip->notes.empty()) {
        fixes_->sayWhyNothingHappened(PianoRollFixes::Needs::Notes);
        return false;
    }
    auto request = asked;
    if (request.kind == synth::midifn::Kind::FixedLength && request.amount <= synth::midifn::kGridStep)
        request.amount = viewState_.divisionBeatsRaw(currentBeatsPerBar()); // only this verb reads the grid
    const auto changes = synth::midifn::plan(clip->notes, velocityTargetIds(), request);
    if (changes.empty()) {
        fixes_->say("Nothing to change in these notes");
        return false;
    }

    auto mutate = [this, changes] {
        for (const auto& change : changes) {
            if (change.remove) {
                doc_->removeNote(change.id);
                continue;
            }
            const auto* note = doc_->getNote(change.id);
            if (note == nullptr)
                continue;
            if (change.startBeat != note->startBeat || change.pitch != note->pitch)
                doc_->moveNote(change.id, change.startBeat, change.pitch);
            if (change.lengthBeats != doc_->getNote(change.id)->lengthBeats)
                doc_->resizeNote(change.id, change.lengthBeats);
            if (change.velocity != doc_->getNote(change.id)->velocity)
                doc_->setNoteVelocity(change.id, change.velocity);
        }
    };
    commitGlidingEdit(mutate);
    return true;
}

// Arming makes the refresh the edit causes ease the notes; settle() is for a refresh that never came (an edit that
// changed nothing must not leave the glide armed).
void PianoRollComponent::commitGlidingEdit(const std::function<void()>& mutate) {
    noteGlide_->arm();
    if (undoManager_ != nullptr)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    if (const auto* edited = doc_->getClip(clipId_)) {
        std::vector<synth::NoteId> alive;
        for (const auto& note : edited->notes)
            alive.push_back(note.id);
        selection_.retainOnly(alive); // a deleted note leaves the selection on any path
        noteGlide_->settle(edited);
        velocityLane_->syncVelocities(edited->notes, true); // the sticks and note colours ease too
    }
    syncVelocityValueBox();
    repaint();
}

std::optional<synth::midifn::Request> PianoRollComponent::functionRequestForKey(const juce::KeyPress& key) const {
    for (const auto& verb : synth::midifn::verbs())
        if (matchesAction(key, verb.actionId, juce::KeyPress()))
            return verb.request;
    return std::nullopt;
}

// Async (a mouse-down is still unwinding) and guarded by a SafePointer, since the roll can go away while it is open.
void PianoRollComponent::showFunctionsMenu(bool byKey) {
    const auto* clip = doc_ != nullptr && clipId_.isValid() ? doc_->getClip(clipId_) : nullptr;
    // With every note deleted the way back to the original take is still there.
    if (clip == nullptr || (clip->notes.empty() && clip->humTake == nullptr)) {
        fixes_->sayWhyNothingHappened(PianoRollFixes::Needs::Notes);
        return;
    }
    const bool hasNotes = !clip->notes.empty();
    const auto& items = synth::midifn::menuItems();
    juce::PopupMenu menu;
    std::map<std::string, juce::PopupMenu> groups;
    std::vector<std::string> order;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const int id = (int)i + 1;
        if (items[i].group.empty()) {
            order.push_back("#" + std::to_string(i));
            continue;
        }
        if (groups.count(items[i].group) == 0)
            order.push_back(items[i].group);
        groups[items[i].group].addItem(id, items[i].label, hasNotes);
    }
    for (const auto& entry : order) {
        if (entry.front() == '#') {
            const auto& item = items[(std::size_t)std::stoi(entry.substr(1))];
            const int id = std::stoi(entry.substr(1)) + 1;
            using Kind = synth::midifn::Kind;
            if (item.request.kind == Kind::DeleteOverlaps || item.request.kind == Kind::DeleteDuplicates)
                synth::ui::addDestructiveItem(menu, id, item.label, hasNotes);
            else
                menu.addItem(id, item.label, hasNotes);
        } else {
            menu.addSubMenu(entry, groups[entry]);
        }
    }
    fixes_->addMenuRows(menu);
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    const auto chip = localAreaToGlobal(menuAnchor(functionsButtonBounds_));
    const auto options = juce::PopupMenu::Options().withTargetScreenArea(chip);
    const auto picked = [safe](int result) {
        if (safe == nullptr || result <= 0 || safe->fixes_->pickMenuRow(result))
            return;
        safe->performMidiFunction(synth::midifn::menuItems()[(std::size_t)result - 1].request);
    };
    if (byKey)
        showMenuFromKey(menu, options, chip, picked);
    else
        menu.showMenuAsync(options, picked);
}

juce::String PianoRollComponent::functionsTooltipText() const {
    const auto hint =
        shortcutHintFor(shortcuts_, "pianoRollMidiFunctions", modKey('f', juce::ModifierKeys::shiftModifier));
    juce::String text = "MIDI functions";
    if (hint.isNotEmpty())
        text += " (" + hint + ")";
    text += ": legato, fixed length, transpose, scale or set velocity, delete overlapping or duplicate notes. The "
            "selected notes, or all notes when nothing is selected";
    return text;
}

} // namespace synth::ui
