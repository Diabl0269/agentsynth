// PointZoomKeys.h -- the zoom keys as the system delivers them, and the check every point editor window passes: the
// keys zoom its curve and never reach the main window too (bug kinds shortcut-relay, key-double-fire).
#pragma once

#include "UI/Layout/PointEditing/PointZoomView.h"
#include <gtest/gtest.h>

namespace point_zoom_keys {

inline const juce::KeyPress kZoomIn('=', juce::ModifierKeys::commandModifier, 0);
inline const juce::KeyPress kZoomOut('-', juce::ModifierKeys::commandModifier, 0);
// As macOS delivers Cmd+Shift+0 on a US keyboard: the character it types comes with it.
inline const juce::KeyPress kFit('0', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, ')');
inline const juce::KeyPress kOther('j', juce::ModifierKeys::commandModifier, 0);

/** Every zoom key is used up by the window; `relayed` counts what it passed on to the app. */
inline void expectKeysStayInTheWindow(juce::Component& window, synth::ui::PointZoomView& zoom, int& relayed) {
    ASSERT_TRUE(zoom.view().isFit());
    EXPECT_TRUE(window.keyPressed(kZoomIn));
    EXPECT_NEAR(zoom.view().zoom(), synth::ui::PointZoomView::kKeyFactor, 1.0e-9);
    EXPECT_TRUE(window.keyPressed(kZoomIn));
    EXPECT_TRUE(window.keyPressed(kZoomOut));
    EXPECT_NEAR(zoom.view().zoom(), synth::ui::PointZoomView::kKeyFactor, 1.0e-9);
    EXPECT_TRUE(window.keyPressed(kFit));
    EXPECT_TRUE(zoom.view().isFit());
    EXPECT_TRUE(window.keyPressed(kZoomOut)) << "with nothing left to zoom out the key is still the window's";
    EXPECT_EQ(relayed, 0) << "the main window got a zoom key as well";
    window.keyPressed(kOther);
    EXPECT_EQ(relayed, 1) << "every other key still goes on to the app";
}

} // namespace point_zoom_keys
