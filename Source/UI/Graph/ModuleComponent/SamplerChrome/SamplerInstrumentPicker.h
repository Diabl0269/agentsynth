#pragma once

// The Sampler card's instrument name with a caret: a Tab stop that opens the picker list on click or Return (Space
// stays the app's play key).

#include "UI/Layout/ChevronTurn.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class SamplerInstrumentPicker : public juce::Button {
public:
    SamplerInstrumentPicker();
    ~SamplerInstrumentPicker() override;

    /** `name` empty = nothing loaded; `origin` ("built in") is shown dim after the name. */
    void setInstrument(const juce::String& name, const juce::String& origin);
    /** Same, but when the text changes and the picker is on screen the old text fades out as the new fades in (the
     *  pad marks' timing, an 80 ms fade under Reduce Motion, at once with Animations Off). */
    void setInstrumentFaded(const juce::String& name, const juce::String& origin);
    /** True while the text cross-fades. */
    bool isFading() const noexcept { return fade_.isRunning(); }
    /** How opaque the current text is drawn: 1 at rest. */
    float textAlpha() const noexcept { return fading_ ? progress_ : 1.0f; }
    /** Test seam: the cross-fade, to step or finish it without VBlank frames. */
    AnimationDriver& fadeDriverForTest() noexcept { return fade_; }
    juce::String getInstrumentName() const { return name_; }

    /** What the picker says while nothing is loaded (`shown` on the button, `spoken` after "Instrument, "). */
    void setNoneLabel(const juce::String& shown, const juce::String& spoken);

    /** True while the list is open: the caret points down. */
    void setListOpen(bool open) { caret_.setOpen(open); }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    /** Return and Space open the list. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    juce::String name_, origin_, noneShown_{"Choose an instrument"}, noneSpoken_{"none"};
    ChevronTurn caret_{*this, false};
    juce::String leavingName_, leavingOrigin_;
    bool fading_ = false;
    bool fadeReduced_ = false;
    float progress_ = 1.0f;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver fade_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SamplerInstrumentPicker)
};

} // namespace synth::ui
