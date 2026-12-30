// DrumMachineComponent: the Ideas button and what each idea does to the clip. DrumIdeas.cpp makes the notes and
// DrumIdeasPanel.cpp is the popover; this unit applies a result as ONE undo step, grows the new hits in from left to
// right, and outlines the cells that changed.

#include "DrumMachineComponent.h"
#include "DrumPatternHost.h"
#include "UI/Layout/HeaderMoreButton.h"

#include "DrumIdeasPanel.h"

#include "AppUndoManager.h"
#include "Modules/Envelope/NoteLength.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace test_hooks {
std::function<void(std::unique_ptr<DrumIdeasPanel>)>& drumIdeasPanelHookForTest() {
    static std::function<void(std::unique_ptr<DrumIdeasPanel>)> hook;
    return hook;
}
} // namespace test_hooks

namespace {
double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }
} // namespace

void DrumMachineComponent::setupIdeas() {
    addAndMakeVisible(ideasButton_);
    ideasButton_.setComponentID("drumIdeas");
    ideasButton_.setTitle("Ideas");
    ideasButton_.setTooltip("Starters, fills, variations and randomize");
    ideasButton_.onClick = [this] { openIdeasPanel(); };
}

drumideas::Grid DrumMachineComponent::ideaGrid() const {
    const auto* c = clip();
    return {c != nullptr ? c->lengthBeats : 0.0, beatsPerBar(), getStepBeats(), cellGrid()};
}

DrumIdeasContext DrumMachineComponent::ideasContext() const {
    DrumIdeasContext ctx;
    ctx.grid = ideaGrid();
    if (const auto* c = clip()) {
        ctx.notes = c->notes;
        ctx.drumStyle = c->drumStyle;
    }
    const double bpm = transport_ != nullptr ? transport_->getPositionSnapshot().bpm : 0.0;
    ctx.secondsPerBeat = bpm > 0.0 ? 60.0 / bpm : 0.5;
    if (undoManager_ != nullptr) {
        const auto history = undoManager_->getHistory();
        ctx.undoStep = history.done.empty() ? 0 : history.done.back().id;
    }
    if (shortcuts_ != nullptr)
        ctx.undoShortcut = ShortcutManager::keyPressToDisplayString(shortcuts_->getBinding("undo"));
    return ctx;
}

void DrumMachineComponent::openIdeasPanel() {
    if (!isOpen())
        return;
    juce::Component::SafePointer<DrumMachineComponent> safe(this);
    auto panel = std::make_unique<DrumIdeasPanel>(
        [safe] { return safe != nullptr ? safe->ideasContext() : DrumIdeasContext{}; });
    panel->onStarter = [safe](drumideas::Style style) {
        if (safe != nullptr)
            safe->fillWithStarter(style);
    };
    panel->onFill = [safe](drumideas::Fill fill, bool everyFourth) {
        if (safe != nullptr)
            safe->addFill(fill, everyFourth);
    };
    panel->onPick = [safe](const std::vector<synth::MidiNote>& notes, int takeIndex) {
        if (safe != nullptr)
            safe->pickTake(notes, takeIndex);
    };
    panel->onUndo = [safe] {
        if (safe != nullptr && safe->undoManager_ != nullptr && safe->undoManager_->undo()) {
            if (safe->host_ != nullptr)
                safe->host_->reload(); // the restored pattern reaches the scratch document first
            safe->refreshFromDoc();
        }
    };
    panel->onAudition = [safe](int pitch, int velocity) {
        if (safe != nullptr)
            safe->audition(pitch, velocity);
    };
    panel->onClosed = [safe] {
        if (safe != nullptr)
            safe->focusIdeasButton();
    };
    ideasPanel_ = panel.get();
    // The document's own refresh runs mid-restore, while the step being undone is still the newest one in the history.
    if (undoManager_ != nullptr)
        ideasRestoreHook_ = undoManager_->addRestoreSettledHook([this] {
            if (host_ != nullptr)
                host_->reload();
            if (ideasPanel_ != nullptr)
                ideasPanel_->refresh();
        });
    if (auto& hook = test_hooks::drumIdeasPanelHookForTest()) {
        hook(std::move(panel));
        return;
    }
    // A narrow header has Ideas in its More menu: the panel then comes out of that button.
    juce::Button& anchor = ideasButton_.getWidth() > 0 ? static_cast<juce::Button&>(ideasButton_) : *moreButton_;
    synth::ui::launchPopover(std::move(panel), anchor.getScreenBounds(), &anchor, {.trigger = &anchor});
}

void DrumMachineComponent::focusIdeasButton() {
    ++ideasFocusReturns_;
    // In a narrow header the panel came out of the More button, so focus goes back there.
    juce::Component& opener = ideasButton_.getWidth() > 0 ? static_cast<juce::Component&>(ideasButton_) : *moreButton_;
    if (opener.isShowing()) // the editor may have gone from the screen with the panel still open
        opener.grabKeyboardFocus();
}

void DrumMachineComponent::announce(const juce::String& text) {
    lastAnnouncement_ = text;
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

//==============================================================================
// Replaces the clip's notes with `notes` in one undo step, running `setGrid` (when given) first in it; a starter also
// stores its genre on the clip in that same step.
void DrumMachineComponent::applyIdeaNotes(std::vector<synth::MidiNote> notes,
                                          const std::function<void(synth::ClipId)>& setGrid,
                                          const juce::String& announcement, int drumStyle) {
    if (clip() == nullptr || (isDraft() && notes.empty()))
        return;
    record(
        [this, setGrid, drumStyle, notes = std::move(notes)](synth::ClipId id) {
            if (setGrid)
                setGrid(id);
            doc_->clearNotes(id);
            for (const auto& note : notes)
                doc_->addNote(id, note);
            if (drumStyle >= 0)
                doc_->setClipDrumStyle(id, drumStyle);
        },
        true);
    if (host_ != nullptr && !shownCells_.sameCells(cellGrid()))
        fitViewToClip(); // the idea changed the grid
    staggerNext_ = true;
    refreshFromDoc();
    staggerNext_ = false;
    announce(announcement);
}

// A starter cuts each bar into 16 (or 32) cells, so a grid that cannot hold those, a triplet or dotted one included,
// becomes that straight division of the bar.
void DrumMachineComponent::fillWithStarter(drumideas::Style style) {
    if (clip() == nullptr)
        return;
    const int steps = drumideas::requiredStepsPerBar(style);
    std::function<void(synth::ClipId)> setGrid;
    if (!drumgrid::gridHolds(getStepBeats(), beatsPerBar() / steps))
        setGrid = [this, steps](synth::ClipId id) { doc_->setClipStepsPerBar(id, steps); };
    applyIdeaNotes(drumideas::starter(style, ideaGrid()), setGrid, "Filled with " + drumideas::styleName(style),
                   static_cast<int>(style));
}

// A fill is a pattern edit like the others: ONE undo step, the changed-cell outline, an announcement. Its hits
// are sixteenth notes, so a grid that cannot hold those becomes 1/16.
void DrumMachineComponent::addFill(drumideas::Fill fill, bool everyFourthBar) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const synth::DrumStep sixteenth{synth::NoteKind::straight, drumideas::kFillDenominator};
    std::function<void(synth::ClipId)> setGrid;
    if (!drumgrid::gridHolds(getStepBeats(), sixteenth.beats()))
        setGrid = [this, sixteenth](synth::ClipId id) { doc_->setClipDrumStep(id, sixteenth); };
    auto result = drumideas::addFill(c->notes, ideaGrid(), fill, everyFourthBar);
    applyIdeaNotes(std::move(result), setGrid,
                   drumideas::fillName(fill) + " added" + (everyFourthBar ? " every 4th bar" : "") +
                       (setGrid ? ", grid set to " + sixteenth.name() : juce::String()));
}

// A take always replaces this clip's pattern, through the path starters and fills use: the clip stays open (so a
// playing loop is not stopped by a reopen), the grid and the drums' own length and swing stay, one undo step.
void DrumMachineComponent::pickTake(const std::vector<synth::MidiNote>& notes, int takeIndex) {
    applyIdeaNotes(notes, nullptr,
                   "Take " + juce::String(takeIndex + 1) +
                       (host_ != nullptr ? " is in your pattern" : " is in your clip"));
}

//==============================================================================
// The cells a pattern change touched keep an outline in the change colour that fades over 0.8 s. It is information, not
// decoration, so it follows Reduce Motion with the same fade; Animations Off, or a grid not on screen, lands without
// it.
void DrumMachineComponent::markChanged(const std::vector<drumideas::ChangedCell>& cells) {
    if (cells.empty() || !motionAllowed() || animationsOff())
        return;
    const double now = nowMs();
    for (const auto& [pitch, step] : cells)
        changed_[drumgrid::cellKey(pitch, step)] = now;
    changeAnim_.start(
        vblank_, kChangedOutlineMs, [](float t) { return t; },
        [this](float) {
            const double elapsed = nowMs();
            for (auto it = changed_.begin(); it != changed_.end();) {
                repaint(rectForKey(it->first));
                it = elapsed - it->second >= kChangedOutlineMs ? changed_.erase(it) : std::next(it);
            }
        },
        [this] {
            changed_.clear();
            repaint();
        });
    repaint();
}

// Called by every refresh: a pattern change this grid did not make by its own click or stroke (an idea, undo, redo, an
// AI edit, a preset) outlines the cells it changed, on the grid now showing.
void DrumMachineComponent::outlinePatternChange(const std::vector<synth::MidiNote>& now) {
    const bool own = ownEditPending_;
    ownEditPending_ = false;
    if (!own)
        markChanged(drumideas::changedCells(seenNotes_, now, cellGrid()));
    seenNotes_ = now;
}

float DrumMachineComponent::changedAmount(drumgrid::CellKey key) const {
    const auto it = changed_.find(key);
    if (it == changed_.end())
        return 0.0f;
    if (holdChangedForTest_)
        return 1.0f;
    return 1.0f - juce::jlimit(0.0f, 1.0f, static_cast<float>((nowMs() - it->second) / kChangedOutlineMs));
}

bool DrumMachineComponent::isChangedOutlineActive(int row, int step) const {
    return slotIndexForRow(row) >= 0 && changed_.count(drumgrid::cellKey(slots_[(size_t)row].lane.pitch, step)) > 0;
}

} // namespace synth::ui
