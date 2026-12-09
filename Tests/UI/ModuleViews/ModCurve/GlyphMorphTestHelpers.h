#pragma once

// Shared by the glyph morph's store tests (ModCurveGlyphMorphTests.cpp) and its owner tests
// (ModCurveEntryPointTests.cpp): a hand-stepped clock on a fresh store, the built-in presets by name, and the
// in-between check. Header-only.

#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ModCurve/ModCurveGlyphMorph.h"
#include "UI/ModuleViews/ModCurve/ModCurvePresetStore.h"
#include <cmath>
#include <functional>
#include <gtest/gtest.h>

namespace glyph_morph_test {

using synth::ModCurve;
using synth::ui::GlyphKey;
using synth::ui::GlyphLevels;
using synth::ui::glyphLevels;
namespace morph = synth::ui::glyph_morph;

// The store's clock, stepped by hand; a fresh store per test (keys repeat across graphs).
struct GlyphClock {
    double t = 0.0;
    GlyphClock() {
        morph::resetForTest();
        morph::setClockForTest([this] { return t; });
        synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
        synth::ui::setReducedMotionForTest(false);
    }
    ~GlyphClock() {
        morph::setClockForTest(nullptr);
        morph::resetForTest();
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

inline ModCurve preset(const char* name) {
    for (const auto& entry : synth::ui::ModCurvePresetStore::builtIns())
        if (entry.name == name)
            return entry.curve;
    return ModCurve::linear();
}

inline bool sameLevels(const GlyphLevels& a, const GlyphLevels& b, float tolerance = 1e-4f) {
    for (size_t i = 0; i < a.size(); ++i)
        if (std::abs(a[i] - b[i]) > tolerance)
            return false;
    return true;
}

// True when some sample lies clearly between the two shapes (not at either end).
inline bool strictlyBetween(const GlyphLevels& mid, const GlyphLevels& from, const GlyphLevels& to) {
    for (size_t i = 0; i < mid.size(); ++i) {
        const float span = to[i] - from[i];
        if (std::abs(span) < 0.05f)
            continue;
        const float f = (mid[i] - from[i]) / span;
        if (f > 0.05f && f < 0.95f)
            return true;
    }
    return false;
}

// One edit seen through an owner: the first frame after it is still the old shape, 80 ms on it is in between, and it
// lands on the new one. `paintNow` paints the owner and returns the levels it drew.
inline void expectMorph(GlyphClock& clock, const std::function<GlyphLevels()>& paintNow, const GlyphLevels& before,
                        const GlyphLevels& after, const char* what) {
    SCOPED_TRACE(what);
    ASSERT_FALSE(sameLevels(before, after, 0.02f)) << "the edit changed the curve";
    EXPECT_TRUE(sameLevels(paintNow(), before, 1e-3f)) << "the first frame still draws the old curve";
    clock.t += 80.0;
    const auto mid = paintNow();
    EXPECT_TRUE(strictlyBetween(mid, before, after)) << "80 ms on, the glyph is drawn between the two curves";
    clock.t += 1000.0;
    EXPECT_TRUE(sameLevels(paintNow(), after, 1e-3f)) << "it lands on the new curve";
}

} // namespace glyph_morph_test
