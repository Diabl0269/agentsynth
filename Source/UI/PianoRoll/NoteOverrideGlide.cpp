// NoteOverrideGlide.cpp -- see NoteOverrideGlide.h.
#include "UI/PianoRoll/NoteOverrideGlide.h"

namespace synth::ui {

NoteOverrideGlide::NoteOverrideGlide(juce::Component& owner)
    : owner_(owner)
    , glide_(owner) {}

void NoteOverrideGlide::set(const NoteColourOverrides& overrides, juce::Colour noteFill) {
    const bool picked = glide_.takeRestore();
    for (size_t i = 0; i < overrides.perPitchClass.size(); ++i)
        glide_.note((RestoredColourGlide::Key)i, resting_.perPitchClass[i].value_or(noteFill),
                    overrides.perPitchClass[i].value_or(noteFill), picked);
    resting_ = overrides;
    noteFill_ = noteFill;
    owner_.repaint();
}

NoteColourOverrides NoteOverrideGlide::drawn() const {
    auto out = resting_;
    if (!glide_.isGliding())
        return out;
    for (size_t i = 0; i < out.perPitchClass.size(); ++i) {
        const auto resting = resting_.perPitchClass[i].value_or(noteFill_);
        if (const auto now = glide_.drawn((RestoredColourGlide::Key)i, resting); now != resting)
            out.perPitchClass[i] = now;
    }
    return out;
}

} // namespace synth::ui
