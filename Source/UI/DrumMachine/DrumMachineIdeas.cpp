// DrumMachineComponent: the Ideas button and what each idea does to the clip. DrumIdeas.cpp makes the notes and
// DrumIdeasPanel.cpp is the popover; this unit applies a result as ONE undo step, grows the new hits in from left to
// right, and outlines the cells that changed.

#include "DrumMachineComponent.h"

#include "AppUndoManager.h"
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
    return {c != nullptr ? c->lengthBeats : 0.0, beatsPerBar(), getStepBeats()};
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
    return ctx;
}

void DrumMachineComponent::openIdeasPanel() {
    if (!clipId_.isValid())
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
    panel->onRandomize = [safe](double density, bool keep, int seed) {
        if (safe != nullptr)
            safe->randomizePattern(density, keep, seed);
    };
    panel->onPick = [safe](const std::vector<synth::MidiNote>& notes, int) {
        if (safe != nullptr)
            safe->pickTake(notes);
    };
    panel->onAudition = [safe](int pitch, int velocity) {
        if (safe != nullptr)
            safe->audition(pitch, velocity);
    };
    panel->onClosed = [safe] {
        if (safe != nullptr)
            safe->focusIdeasButton();
    };
    if (auto& hook = test_hooks::drumIdeasPanelHookForTest()) {
        hook(std::move(panel));
        return;
    }
    synth::ui::launchPopover(std::move(panel), ideasButton_.getScreenBounds(), &ideasButton_,
                             {.trigger = &ideasButton_});
}

void DrumMachineComponent::focusIdeasButton() {
    ++ideasFocusReturns_;
    ideasButton_.grabKeyboardFocus();
}

void DrumMachineComponent::announce(const juce::String& text) {
    lastAnnouncement_ = text;
    juce::AccessibilityHandler::postAnnouncement(text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

//==============================================================================
// Replaces the clip's notes with `notes` (and lifts the grid to `requiredSteps` per bar when it is finer than the
// clip's) in one undo step; a starter also stores its genre on the clip in that same step.
void DrumMachineComponent::applyIdeaNotes(std::vector<synth::MidiNote> notes, int requiredSteps,
                                          const juce::String& announcement, int drumStyle) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const auto id = clipId_;
    const int steps = std::max(c->stepsPerBar, requiredSteps);
    record(
        [this, id, steps, drumStyle, notes = std::move(notes)] {
            const auto* target = doc_->getClip(id);
            if (target != nullptr && target->stepsPerBar != steps)
                doc_->setClipStepsPerBar(id, steps);
            doc_->clearNotes(id);
            for (const auto& note : notes)
                doc_->addNote(id, note);
            if (drumStyle >= 0)
                doc_->setClipDrumStyle(id, drumStyle);
        },
        true);
    staggerNext_ = true;
    refreshFromDoc();
    staggerNext_ = false;
    announce(announcement);
}

void DrumMachineComponent::fillWithStarter(drumideas::Style style) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const int steps = std::max(c->stepsPerBar, drumideas::requiredStepsPerBar(style));
    drumideas::Grid grid = ideaGrid();
    grid.stepBeats = drumgrid::stepBeats(steps, beatsPerBar());
    applyIdeaNotes(drumideas::starter(style, grid), steps, "Filled with " + drumideas::styleName(style) + " starter",
                   static_cast<int>(style));
}

void DrumMachineComponent::randomizePattern(double density, bool keepKickAndSnare, int seed) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    auto result = drumideas::randomize(c->notes, ideaGrid(), density, keepKickAndSnare, seed);
    applyIdeaNotes(std::move(result.notes), 0,
                   keepKickAndSnare ? "Randomized the other drums" : "Randomized the pattern");
}

// A fill is a pattern edit like the others: ONE undo step, the changed-cell outline, an announcement. It needs 16
// steps per bar so its sixteenths land on cells; the grid is lifted to that when it is coarser.
void DrumMachineComponent::addFill(drumideas::Fill fill, bool everyFourthBar) {
    const auto* c = clip();
    if (c == nullptr)
        return;
    const int steps = std::max(c->stepsPerBar, drumideas::kFillStepsPerBar);
    auto result = drumideas::addFill(c->notes, ideaGrid(), fill, everyFourthBar);
    applyIdeaNotes(std::move(result), drumideas::kFillStepsPerBar,
                   "Added a " + drumideas::fillName(fill).toLowerCase() + (everyFourthBar ? " every 4th bar" : "") +
                       (steps != c->stepsPerBar ? ", grid set to 16 steps per bar" : ""));
}

// A take always replaces this clip's pattern, through the path starters and randomize use: the clip stays open (so a
// playing loop is not stopped by a reopen), the grid and the drums' own length and swing stay, one undo step.
void DrumMachineComponent::pickTake(const std::vector<synth::MidiNote>& notes) {
    applyIdeaNotes(notes, 0, "Replaced this clip with the take");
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
        markChanged(drumideas::changedCells(seenNotes_, now, getStepBeats()));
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
