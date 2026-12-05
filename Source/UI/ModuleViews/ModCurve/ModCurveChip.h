#pragma once

// The 26x18 button that shows a modulation curve and opens its editor: in the mod dot's rows, in the Mod Matrix and
// beside a cable's knob. A real Tab stop with the accent focus ring; Return and Space open it.

#include "ModCurveEditTarget.h"
#include "ModCurveGlyphMorph.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/** A named preset (Linear, Exp...) in the box and the window: its lit text stays readable on the accent in every theme.
 */
class ModCurvePresetButton final : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    void lookAndFeelChanged() override;
    void parentHierarchyChanged() override;
};

class ModCurveChip final : public juce::Button {
public:
    static constexpr int kWidth = 26;
    static constexpr int kHeight = 18;

    ModCurveChip();

    /** Which attenuverter this chip edits; null clears it. `sourceName` words the screen-reader name and tooltip. */
    void setTarget(std::shared_ptr<ModCurveEditTarget> target, const juce::String& sourceName);
    /** Words the screen-reader name and tooltip: "<source> curve". */
    void setSourceName(const juce::String& sourceName);
    std::shared_ptr<ModCurveEditTarget> target() const { return target_; }
    /** Re-reads the curve (cheap; safe to call every tick); a changed curve morphs (ModCurveGlyphMorph.h). */
    void refresh();
    bool showsBentCurve() const noexcept { return bent_; }
    /** The morph store's key of the curve shown (0 with no target). */
    GlyphKey glyphKey() const noexcept { return key_; }
    /** Tests: the levels the last paint drew. */
    const GlyphLevels& paintedLevelsForTest() const noexcept { return painted_; }

    bool keyPressed(const juce::KeyPress& key) override;
    void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
    std::shared_ptr<ModCurveEditTarget> target_;
    GlyphKey key_ = 0;
    synth::ModCurve shown_;
    bool bent_ = false;
    GlyphLevels painted_ = glyphLevels(synth::ModCurve::linear());
    std::shared_ptr<void> changeHandle_;
    std::shared_ptr<void> restoreHandle_;
    GlyphMorphPump pump_{*this};
    std::unique_ptr<juce::Component> stateProbe_; // test mode's getState: "curveChipState" (bent, morphing, glyphMid)
};

} // namespace synth::ui
