// EqControlsRig.h -- the toolbar controls an EQ body works, for the tests of a body on its own. Declare it before the
// window, which lets go of the controls when it goes.
#pragma once

#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/ModuleViews/EQWindow.h"

namespace synth::test {

struct EqControlsRig {
    synth::ui::CardIconToggle spectrum{synth::ui::CardIconToggle::Glyph::spectrum, synth::ui::actiontext::kShowSpectrum,
                                       synth::ui::actiontext::kShowSpectrumEqTip};
    synth::ui::EQSuggestControls suggest;

    EqControlsRig() { spectrum.setToggleState(true, juce::dontSendNotification); }

    /** Lays the controls over the top of `window`, as its children, and binds them. Call after compareWith(). */
    void bind(EQWindow& window) {
        spectrum.setBounds(10, 0, 28, 28);
        suggest.button.setBounds(44, 2, synth::ui::EQSuggestButton::idealWidth(), 24);
        suggest.bar.setBounds(10, 30, juce::jmax(100, window.getWidth() - 20), synth::ui::EQSuggestBar::kHeight);
        window.addAndMakeVisible(spectrum);
        window.addAndMakeVisible(suggest.button);
        window.addChildComponent(suggest.bar);
        window.bindControls(spectrum, suggest);
    }
};

} // namespace synth::test
