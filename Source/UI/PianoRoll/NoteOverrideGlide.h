// NoteOverrideGlide.h -- the piano roll's note colours, one per pitch class, as drawn now: a colour picked in one step
// in Settings eases, a dragged one and every other edit land at once (docs/layout/undo-glide.md). The settings swatches
// and the roll each own one. Message thread only.
#pragma once

#include "UI/Layout/KeyGlide/RestoredColourGlide.h"
#include "UI/PianoRoll/NoteColour.h"

namespace synth::ui {

class NoteOverrideGlide {
public:
    /** `owner` paints with the colours; it is repainted while they ease. */
    explicit NoteOverrideGlide(juce::Component& owner);

    /** The overrides now stored; `noteFill` is what a pitch class without one is drawn in. */
    void set(const NoteColourOverrides& overrides, juce::Colour noteFill);
    /** What to resolve notes through now: the stored overrides, with an easing pitch class at its colour on the way. */
    NoteColourOverrides drawn() const;

    void stepForTest(double ms) { glide_.stepForTest(ms); }

private:
    juce::Component& owner_;
    RestoredColourGlide glide_;
    NoteColourOverrides resting_;
    juce::Colour noteFill_;
};

} // namespace synth::ui
