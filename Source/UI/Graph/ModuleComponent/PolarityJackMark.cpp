// PolarityJackMark.cpp -- the bipolar sign on an output jack and the label shift that makes room for it.
#include "PolarityJackMark.h"
#include "UI/Graph/JackInset.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

juce::String polarityJackSign() { return juce::String(juce::CharPointer_UTF8("\xc2\xb1")); }

// The sign sits where the name's last characters were: the right end of the label box, next to the dot's gap.
juce::Rectangle<int> polarityJackSignBounds(juce::Point<int> centre) {
    const auto label = jackLabelBounds(centre, false);
    return label.withLeft(label.getRight() - kPolarityJackSignWidth);
}

// The name slides with the fade, so it never jumps when the sign arrives or leaves.
juce::Rectangle<int> outputJackLabelBounds(juce::Point<int> centre, float mark) {
    const int shift = juce::roundToInt((float)kPolarityJackSignWidth * juce::jlimit(0.0f, 1.0f, mark));
    return jackLabelBounds(centre, false).translated(-shift, 0);
}

void paintOutputJackLabel(juce::Graphics& g, const synth::theme::Theme& theme, const juce::String& label,
                          juce::Point<int> centre, juce::Colour labelColour, float alpha, float mark) {
    g.setColour(labelColour.withMultipliedAlpha(alpha));
    g.drawText(label, outputJackLabelBounds(centre, mark), juce::Justification::right, false);
    if (mark <= 0.0f)
        return;
    const auto keep = g.getCurrentFont();
    g.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(10.0f));
    g.setColour(theme.colors.textPrimary.withMultipliedAlpha(alpha * mark));
    g.drawText(polarityJackSign(), polarityJackSignBounds(centre), juce::Justification::centred, false);
    g.setFont(keep);
}

} // namespace synth::ui
