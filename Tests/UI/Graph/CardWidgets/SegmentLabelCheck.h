#pragma once

// Shared check for every CardSegmentedSwitch: each segment's label area holds its word and the word leaves ink in it.
// Header-only; not registered in Tests/CMakeLists.txt.

#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

namespace segment_label {

/** Every segmented switch under `root` (itself included) that is visible all the way up to it. */
inline void findSwitches(juce::Component& root, std::vector<synth::ui::CardSegmentedSwitch*>& out) {
    if (auto* strip = dynamic_cast<synth::ui::CardSegmentedSwitch*>(&root))
        out.push_back(strip);
    for (auto* child : root.getChildren())
        if (child->isVisible())
            findSwitches(*child, out);
}

inline std::vector<synth::ui::CardSegmentedSwitch*> switchesUnder(juce::Component& root) {
    std::vector<synth::ui::CardSegmentedSwitch*> out;
    findSwitches(root, out);
    return out;
}

inline juce::Image paintOf(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, false);
    return image;
}

/** `wholeWords`: the label area must be as wide as the word. False for a title long enough to be cut by design. */
inline void expectLabels(synth::ui::CardSegmentedSwitch& strip, bool wholeWords = true) {
    ASSERT_FALSE(strip.getLocalBounds().isEmpty()) << strip.getTitle();
    const auto painted = paintOf(strip);
    for (int i = 0; i < strip.getNumSegments(); ++i) {
        auto* segment = dynamic_cast<juce::TextButton*>(strip.getSegment(i));
        ASSERT_NE(segment, nullptr);
        const auto word = segment->getButtonText();
        SCOPED_TRACE((strip.getTitle() + " '" + word + "' in " + segment->getBounds().toString()).toStdString());
        const auto area = synth::theme::AppLookAndFeel::textButtonLabelArea(*segment);
        if (wholeWords)
            EXPECT_GE(area.getWidth(), synth::theme::AppLookAndFeel::uiTextWidth(word, 13.0f));

        segment->setButtonText({});
        const auto bare = paintOf(strip);
        segment->setButtonText(word);
        const auto bounds = segment->getBounds();
        int ink = 0;
        for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
            for (int x = bounds.getX(); x < bounds.getRight(); ++x)
                ink += painted.getPixelAt(x, y) != bare.getPixelAt(x, y) ? 1 : 0;
        EXPECT_GT(ink, 4) << "the label paints nothing";
    }
}

} // namespace segment_label
