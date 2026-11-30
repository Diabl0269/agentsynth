#pragma once

#include "MixerStripText.h"
#include "Modules/ParameterText.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

// MixerPanValueText.h: the pan value ("L 100", "C", "R 100") painted beside a strip's pan
// knob, so the number under the knob row is never mistaken for it (the peak readout under the pan row
// carries its own "dB", MixerMeterReadout). Not a mouse target and hidden from screen readers: the knob
// itself already announces its value (applyPanAccessibilityText).
namespace synth::ui {

class MixerPanValueText : public juce::Component {
public:
    MixerPanValueText() {
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
    }

    void setPan(double pan) {
        const auto next = synth::panToText((float)pan);
        if (next == text_)
            return;
        text_ = next;
        repaint();
    }
    juce::String getTextForTest() const { return text_; }

    void paint(juce::Graphics& g) override {
        g.setColour(readableOnStrip(*this, synth::theme::themeOf(*this).colors.textMuted));
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawText(text_, getLocalBounds(), juce::Justification::centred, false);
    }

private:
    juce::String text_{"C"};
};

} // namespace synth::ui
