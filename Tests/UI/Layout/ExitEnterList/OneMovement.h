#pragma once

// Shared per-frame check (bug kind: motion-out-of-step): a row and the space it takes are one movement. At every moment
// the row starts on its slot and ends exactly where the part of the list after it has got to.
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include <gtest/gtest.h>

namespace synth::test {

/** `key`'s row grows (or, `leaving`, shrinks) with the room under it. The motion must be running. */
inline void expectRowMovesWithItsSpace(synth::ui::ExitEnterListMotion& motion, const juce::String& key, bool leaving) {
    ASSERT_TRUE(motion.isRunning());
    const auto timeline = motion.timeline();
    ASSERT_TRUE(timeline.together) << "one movement, not make room then grow";
    EXPECT_EQ(timeline.reverse, leaving);
    float previous = leaving ? 1.0e6f : 0.0f;
    float top = -1.0f;
    for (const double fraction : {0.25, 0.5, 0.75}) {
        SCOPED_TRACE(fraction);
        motion.applyAtMs(timeline.totalMs() * fraction);
        const auto row = motion.drawnRectFor(key);
        const auto below = motion.drawnRectFor({}); // whatever follows the last row
        ASSERT_TRUE(row.has_value()) << "the row is on screen from the start";
        ASSERT_TRUE(below.has_value());
        EXPECT_NEAR(row->getBottom(), below->getY(), 0.01f) << "no hole and no overlap";
        if (top >= 0.0f) {
            EXPECT_NEAR(row->getY(), top, 0.01f) << "it grows from its slot";
        }
        top = row->getY();
        if (leaving) {
            EXPECT_LT(row->getHeight(), previous);
        } else {
            EXPECT_GT(row->getHeight(), previous);
        }
        previous = row->getHeight();
    }
}

} // namespace synth::test
