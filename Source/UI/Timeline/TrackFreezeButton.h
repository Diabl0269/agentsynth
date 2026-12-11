#pragma once

#include "UI/Timeline/TrackShowModuleButton.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

// The track header's Freeze chip (docs/timeline/freeze.md): a snowflake that lights while the track plays a rendered
// copy. It only reports a press (onClick); what the press does, and whether it can, is the host's. It is a
// TrackShowModuleButton in size and behaviour (square, a Tab stop with Return and Space, a click never pulls focus off
// the row). Its screen-reader name and tooltip say the verb the next press does.
class TrackFreezeButton : public TrackShowModuleButton {
public:
    TrackFreezeButton();

    /** Shows whether `trackName` is frozen: the screen-reader name, the tooltip ending in `shortcut`, and (until a
     *  fade drives setLit) the lit look. */
    void setState(bool frozen, const juce::String& trackName, const juce::String& shortcut = {});
    bool isFrozen() const noexcept { return frozen_; }

    /** How lit the chip is, 0 (live) to 1 (frozen): the owner's fade moves it so the chip and the clips agree. */
    void setLit(float amount);
    float getLit() const noexcept { return lit_; }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    bool frozen_ = false;
    float lit_ = 0.0f;
};

} // namespace synth::ui
