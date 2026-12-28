#pragma once

// NoteGlide: how the piano roll eases notes to a new start, length or pitch after a discrete edit (a Functions-menu
// pick, an undo or redo). The notes' geometry is final at once; the drawn place trails it by an offset that shrinks to
// zero (160 ms, KeyedTween). A drag commit, a nudge and every other live edit land plain, and Reduce Motion or
// Animations Off land everything plain. Notes such an edit, an undo or redo adds or removes grow or shrink
// (NotePresence).

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/PianoRoll/NotePresence.h"
#include <map>
#include <vector>

namespace synth::ui::pianoroll {

class NoteGlide {
public:
    // How far a note is drawn from where it rests: beats for start and length, semitones for pitch (up is positive).
    struct Offset {
        double start = 0.0;
        double length = 0.0;
        double pitch = 0.0;
    };

    explicit NoteGlide(juce::Component& owner)
        : place_(owner)
        , pitch_(owner)
        , presence_(owner) {}

    /** Syncs glide, restore or not, until disarm(); the roll arms around its own edit, which can sync more than once.
     */
    void arm() noexcept { armed_ = true; }
    bool isArmed() const noexcept { return armed_; }
    /** Ends an armed edit: syncs once more against the edited clip (the document's refresh may not have come yet, and
     *  a notes change a refresh already took is no change here), then disarms. */
    void settle(const synth::Clip* clip) {
        if (clip != nullptr)
            sync(clip->notes, false); // still armed, so it glides
        armed_ = false;
    }

    /** Called at every refresh from the document: notes whose geometry changed glide when `restored` or armed, and
     *  land at once otherwise; added and removed notes grow or shrink in the same cases. */
    void sync(const std::vector<synth::MidiNote>& notes, bool restored);

    Offset offsetFor(synth::NoteId id) const;
    NotePresence& presence() noexcept { return presence_; }
    const NotePresence& presence() const noexcept { return presence_; }
    bool isGliding() const noexcept { return place_.isAnimating() || pitch_.isAnimating(); }

    void forceAnimateForTest(bool force) noexcept {
        place_.forceAnimateForTest(force);
        presence_.forceAnimateForTest(force);
        pitch_.forceAnimateForTest(force);
    }
    void stepForTest(double ms) {
        place_.stepForTest(ms);
        pitch_.stepForTest(ms);
    }

private:
    struct Rest {
        double start = 0.0;
        double length = 0.0;
        int pitch = 0;
    };
    KeyedPointTween place_; // (start, length) in beats
    KeyedPointTween pitch_; // (pitch, 0)
    std::map<synth::NoteId, Rest> resting_;
    NotePresence presence_;
    bool armed_ = false;
};

} // namespace synth::ui::pianoroll
