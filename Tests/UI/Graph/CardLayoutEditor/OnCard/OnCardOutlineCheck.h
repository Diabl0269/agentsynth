#pragma once

// The Edit Layout outline lies on the card's own edge in every theme: one line, its corners the card's corners.
// Shared by OnCardEditorTests.cpp (module card) and MacroFaceEditorTests.cpp (folded macro).

#include "UI/Graph/CardLayoutEditor/OnCard/CardLayoutOnCardEditor.h"
#include <gtest/gtest.h>

namespace oncard_test {

/** `edge` is the middle of the card's border and `shape` its outer limit, both in card pixels. */
inline void expectOneOutline(synth::ui::CardLayoutOnCardEditor& editor, const juce::Path& edge, const juce::Path& shape,
                             juce::Rectangle<int> card) {
    juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        editor.paint(g);
    }
    const auto offset = synth::ui::CardLayoutOnCardEditor::cardOffset();
    const float length = edge.getLength();
    ASSERT_GT(length, 0.0f);
    int uncovered = 0;
    for (float at = 0.0f; at < length; at += 1.0f) {
        const auto p = edge.getPointAlongPath(at).toInt() + offset;
        uncovered += image.getPixelAt(p.x, p.y).getAlpha() < 180 ? 1 : 0;
    }
    EXPECT_EQ(uncovered, 0) << "the card's border shows beside the outline";
    int outside = 0;
    for (int y = 0; y < card.getHeight(); ++y)
        for (int x = 0; x < card.getWidth(); ++x)
            if (image.getPixelAt(x + offset.x, y + offset.y).getAlpha() > 160 &&
                !shape.contains((float)x + 0.5f, (float)y + 0.5f) && (x < 20 || x >= card.getWidth() - 20) &&
                (y < 20 || y >= card.getHeight() - 20))
                ADD_FAILURE() << "px " << x << "," << y << " of " << card.toString()
                              << " a=" << (int)image.getPixelAt(x + offset.x, y + offset.y).getAlpha(),
                    ++outside;
    EXPECT_EQ(outside, 0) << "the outline leaves the card's corner";
}

inline juce::Path roundedPath(juce::Rectangle<float> area, float radius) {
    juce::Path path;
    path.addRoundedRectangle(area, radius);
    return path;
}

} // namespace oncard_test
