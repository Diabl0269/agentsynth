#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

/**
 * A chip whose words change softly: the old words fade out while the new ones fade in, and what both begin with
 * ("Selected: LFO 1") stays put at full strength. Its owner glides the chip's width and drives the fade with the same
 * progress. The words are always laid out for the width the chip is heading for and cut off at its edge on the way, so
 * they never re-fit, squash or slide while it moves. getButtonText() is the new words from the start.
 */
class ChipWordsButton : public juce::TextButton {
public:
    /** Shows `text`, fitted for a chip `chipWidth` wide, at once. */
    void setWords(const juce::String& text, int chipWidth);
    /** Starts a change (progress 0) to `text` in a chip `chipWidth` wide, from exactly what is drawn now. True when
     *  there are words to fade. The first words are there at once. */
    bool changeWords(const juce::String& text, int chipWidth);
    /** How far the running change is: 0 as it was, 1 landed. */
    void setWordsProgress(float progress);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

    /** The strength the words `text` are drawn at now (0: not drawn). */
    float strengthForTesting(const juce::String& text) const;

private:
    struct Words {
        juce::String text;
        int width = 0;      // the chip width they were fitted for
        float alpha = 1.0f; // how strong they were when the change began
    };
    juce::GlyphArrangement layOut(const Words& words) const;
    float startOf(const Words& words) const;
    float drawnStart() const;
    float incoming() const { return now_.alpha + (1.0f - now_.alpha) * progress_; }

    Words now_;
    std::vector<Words> old_; // more than one when a change interrupted another
    float fromStart_ = 0.0f; // where the words began when the change did
    float progress_ = 1.0f;
};

} // namespace synth
