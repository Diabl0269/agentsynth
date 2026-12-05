#pragma once

// The small copies of a modulation curve (the Mod Matrix and mod dot chips, a Macros knob's glyph, the chip on a cable)
// are painted only here, and morph through one process-wide store keyed by the curve's identity
// (ModCurveEditTarget::identity), so a glyph rebuilt by an undo or a card rebuild continues the morph its predecessor
// drew. docs/layout/glyph-morph.md. Message thread only.

#include "Modules/ModCurve.h"
#include "UI/Layout/UIAnimation.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/** One curve's glyph: the levels it draws at 17 evenly spaced inputs, clamped to 0..1. */
constexpr int kGlyphSteps = 16;
using GlyphLevels = std::array<float, kGlyphSteps + 1>;
using GlyphKey = juce::uint64;

GlyphLevels glyphLevels(const synth::ModCurve& curve);
/** Strokes `levels` as a small polyline inside `area` (input left to right, output bottom to top). */
void paintGlyphLevels(juce::Graphics& g, juce::Rectangle<float> area, const GlyphLevels& levels, juce::Colour colour,
                      float thickness = 1.5f);

namespace glyph_morph {

/** Tells the store `key` now shows `curve`. Idempotent; an unknown key, a live drag, Animations Off and Reduce Motion
 *  land at once, any other change morphs from what is drawn now. Call before reading drawn(key). */
void observe(GlyphKey key, const synth::ModCurve& curve);
/** What `key` is drawn as now; the first read after a change starts the morph's clock (the first painted frame). */
GlyphLevels drawn(GlyphKey key);
bool isMorphing(GlyphKey key);
/** True while the key morphs, or while the last drawn() read was not its final frame (one more repaint lands it). */
bool needsFrame(GlyphKey key);
bool anyNeedsFrame();
/** Marks `key` as following a live drag: every change lands at once until it is cleared. */
void setLiveDrag(GlyphKey key, bool live);
bool isLiveDrag(GlyphKey key);

/** A new document is open: every glyph lands, and each key's next change lands too (the curves a rebuilt owner shows
 *  now belong to this document, not a later edit). */
void forgetDocument();

/** Tests: a clock in ms in place of the real one (null restores it), and a store emptied of every key. */
void setClockForTest(std::function<double()> clock);
void resetForTest();

} // namespace glyph_morph

/** A hidden 1x1 child that answers test mode's getState under `id` with what `fill` adds. */
std::unique_ptr<juce::Component> makeGlyphStateProbe(const juce::String& id,
                                                     std::function<void(juce::DynamicObject&)> fill);

/** Repaints its owner each frame while a key's glyph needs one (a VBlank AnimationDriver), idle otherwise. The owner
 *  must outlive it. */
class GlyphMorphPump {
public:
    explicit GlyphMorphPump(juce::Component& owner);
    /** Call after painting `key`: starts the frames when it still needs one. `onFrame` (default: repaint the owner). */
    void follow(GlyphKey key, std::function<void()> onFrame = {});
    bool isRunning() const noexcept { return driver_.isRunning(); }

private:
    void start();

    juce::Component& owner_;
    GlyphKey key_ = 0;
    std::function<void()> onFrame_;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver driver_;
};

} // namespace synth::ui
