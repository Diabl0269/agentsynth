#pragma once

// The tiny curve glyph a Macros knob shows beside its value: the knob's own response curve as a small polyline in the
// knob's bottom corner. Muted while the curve is straight, in the accent once it is bent. It is a child of the knob,
// takes no mouse and no focus and is not announced (the knob's own value is), and it holds a copy of the curve so it
// never reaches into a module that undo or a delete may free. A changed curve morphs (ModCurveGlyphMorph.h).

#include "Modules/ModCurve.h"
#include "UI/ModuleViews/ModCurve/ModCurveGlyphMorph.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

class MacroCurveGlyph final
    : public juce::Component
    , private juce::ComponentListener {
public:
    static constexpr int kWidth = 18;
    static constexpr int kHeight = 11;

    /** Adds itself to `knob` and follows its size. */
    explicit MacroCurveGlyph(juce::Component& knob);
    ~MacroCurveGlyph() override;

    /** The glyph `knob` carries, or null. */
    static MacroCurveGlyph* of(juce::Component& knob);

    /** `key`: the curve's identity, ModCurveEditTarget::identityOf(bank, knob index). */
    void setCurve(synth::ui::GlyphKey key, const synth::ModCurve& curve);
    const synth::ModCurve& getCurve() const noexcept { return curve_; }
    bool isBent() const noexcept { return !curve_.isLinear(); }
    synth::ui::GlyphKey glyphKey() const noexcept { return key_; }
    /** Tests: the levels the last paint drew. */
    const synth::ui::GlyphLevels& paintedLevelsForTest() const noexcept { return painted_; }

    void paint(juce::Graphics& g) override;

private:
    void componentMovedOrResized(juce::Component& component, bool wasMoved, bool wasResized) override;
    void place();

    juce::Component& knob_;
    synth::ui::GlyphKey key_ = 0;
    synth::ModCurve curve_;
    synth::ui::GlyphLevels painted_ = synth::ui::glyphLevels(synth::ModCurve::linear());
    synth::ui::GlyphMorphPump pump_{*this};
    std::unique_ptr<juce::Component> stateProbe_; // test mode's getState: "macroCurveGlyphState"
};

} // namespace synth
