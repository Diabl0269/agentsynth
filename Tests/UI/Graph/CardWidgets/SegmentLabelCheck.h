#pragma once

// Shared check for every CardSegmentedSwitch: each segment's label area holds its word and the word leaves ink in it.
// Header-only; not registered in Tests/CMakeLists.txt.

#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/FocusRing.h"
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

// Whether two pixels differ plainly (more than the faint fringe of antialiasing).
inline bool plainlyDiffers(juce::Colour a, juce::Colour b) {
    return std::abs(a.getFloatRed() - b.getFloatRed()) > 0.2f ||
           std::abs(a.getFloatGreen() - b.getFloatGreen()) > 0.2f ||
           std::abs(a.getFloatBlue() - b.getFloatBlue()) > 0.2f;
}

/** No pixel of any word is also a pixel of the strip's focus ring. */
inline void expectRingClearsWords(synth::ui::CardSegmentedSwitch& strip) {
    juce::StringArray words;
    for (int i = 0; i < strip.getNumSegments(); ++i)
        words.add(dynamic_cast<juce::TextButton*>(strip.getSegment(i))->getButtonText());
    const auto setWords = [&](bool shown) {
        for (int i = 0; i < strip.getNumSegments(); ++i)
            dynamic_cast<juce::TextButton*>(strip.getSegment(i))->setButtonText(shown ? words[i] : juce::String());
    };
    const auto written = paintOf(strip);
    setWords(false);
    const auto bare = paintOf(strip);
    synth::ui::setFocusRingsShownForTest(true);
    const auto ringed = paintOf(strip);
    synth::ui::setFocusRingsShownForTest(false);
    setWords(true);

    int ring = 0, crossed = 0;
    for (int y = 0; y < written.getHeight(); ++y)
        for (int x = 0; x < written.getWidth(); ++x) {
            const bool onRing = plainlyDiffers(ringed.getPixelAt(x, y), bare.getPixelAt(x, y));
            ring += onRing ? 1 : 0;
            crossed += onRing && plainlyDiffers(written.getPixelAt(x, y), bare.getPixelAt(x, y)) ? 1 : 0;
        }
    EXPECT_GT(ring, 0) << strip.getTitle() << ": no ring painted";
    EXPECT_EQ(crossed, 0) << strip.getTitle() << ' ' << strip.getBounds().toString()
                          << ": the ring runs through a word";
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
        // Kind reserved-room-off-centre: a word with no parked dot on its segment rests in the middle of it,
        // however much room the strip keeps for a dot. A tight strip's outer words may step in from the ring.
        const int room = segment->getWidth() - synth::theme::AppLookAndFeel::uiTextWidth(word, 13.0f);
        const bool outerOfTight = room < 8 && (i == 0 || i == strip.getNumSegments() - 1);
        if (!outerOfTight)
            EXPECT_LE(std::abs(area.getCentreX() - segment->getWidth() * 0.5f), 1.0f)
                << "the word is off the middle of its segment";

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
    expectRingClearsWords(strip);
}

} // namespace segment_label
