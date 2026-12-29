#pragma once

// NotePresence: how a piano-roll note enters and leaves on an undo or redo. A returned note grows from its own middle
// and a removed one shrinks into it (the drum hits' curves); Reduce Motion fades them instead and Animations Off or a
// hidden roll land them at once. A removed note stays drawn, never hit-testable, until its shrink ends.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <vector>

namespace synth::ui::pianoroll {

class NotePresence {
public:
    static constexpr double kMs = 110.0;
    static constexpr double kReducedMs = 80.0;

    /** How a note is drawn now: its size about its middle and its opacity. */
    struct Look {
        float scale = 1.0f;
        float alpha = 1.0f;
    };

    explicit NotePresence(juce::Component& owner)
        : owner_(owner)
        , vblank_(&owner) {}
    ~NotePresence() { driver_.stop(vblank_); }

    /** Called before the selection drops notes that are gone, so a leaving note keeps its selected look. */
    void rememberSelection(const std::function<bool(synth::NoteId)>& isSelected);
    /** Called at every refresh from the document: notes added or removed grow or shrink when `restored`. */
    void sync(const std::vector<synth::MidiNote>& notes, bool restored);
    /** Another clip, or none: nothing is left to draw. */
    void clear();

    Look lookFor(synth::NoteId id) const;
    /** Whether `id` is a shrinking note that was selected. */
    bool wasSelected(synth::NoteId id) const;
    /** The removed notes still shrinking, with whether each was selected. */
    void forEachLeaving(const std::function<void(const synth::MidiNote&, bool selected)>& visit) const;
    bool isAnimating() const noexcept { return !motions_.empty(); }

    void forceAnimateForTest(bool force) noexcept { force_ = force; }
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    struct Motion {
        bool growing = true;
        float from = 0.0f; // presence (0 gone, 1 whole) when this run started
        synth::MidiNote note;
        bool selected = false;
    };
    struct Known {
        synth::MidiNote note;
        bool selected = false;
    };

    float presenceOf(const Motion& motion) const;
    void rebase();
    void restart();

    juce::Component& owner_;
    std::map<synth::NoteId, Known> known_;
    std::map<synth::NoteId, Motion> motions_;
    float progress_ = 0.0f;
    bool force_ = false;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver driver_;
};

} // namespace synth::ui::pianoroll
