#pragma once

#include "UI/Layout/IconButton.h"

// MixerRowRemoveButton.h (docs/mixer/edit-on-canvas.md#icons-at-rest): the delete cross of an insert or send row,
// defined in MixerRowReveal.cpp.
namespace synth::ui {

/** The delete cross at the right end of a row. A right press goes to the row (it opens its menu), never removes. */
class MixerRowRemoveButton final : public IconButton {
public:
    MixerRowRemoveButton();
    /** `what` names the row's content, for the screen-reader name and the tooltip. */
    void setSubject(const juce::String& what);
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
};

} // namespace synth::ui
