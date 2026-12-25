#pragma once

#include "UI/Layout/HitLight.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The line under the pad grid. While it speaks of hidden pads, a hit on one lights it softly behind its words. */
class PadsCaption : public juce::Label {
public:
    static constexpr float kSoftness = 0.6f; ///< how much of a pad's light the line takes

    using juce::Label::Label;

    void setAboutHiddenPads(bool about) {
        if (about != aboutHidden_) {
            aboutHidden_ = about;
            repaint();
        }
    }

    void setLight(float level, juce::Colour colour) {
        if (level == level_ && colour == colour_)
            return;
        level_ = level;
        colour_ = colour;
        repaint();
    }

    /** How brightly the line is lit now, 0 to 1. */
    float lightLevel() const noexcept { return aboutHidden_ ? level_ * kSoftness : 0.0f; }

    void paint(juce::Graphics& g) override {
        if (lightLevel() > 0.0f) {
            const auto& c = synth::theme::themeOf(*this).colors;
            const float words = juce::GlyphArrangement::getStringWidth(getFont(), getText());
            const auto pill = getLocalBounds().toFloat().reduced(0.5f).withWidth(
                juce::jmin((float)getWidth() - 1.0f, words + (float)getBorderSize().getLeftAndRight() + 8.0f));
            paintHitLight(g, pill, pill.getHeight() * 0.5f, c.surface, colour_, {findColour(textColourId)},
                          lightLevel());
        }
        juce::Label::paint(g);
    }

private:
    bool aboutHidden_ = false;
    float level_ = 0.0f;
    juce::Colour colour_;
};

} // namespace synth::ui
