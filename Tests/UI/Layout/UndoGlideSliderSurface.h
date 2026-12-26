#pragma once

// UndoGlideSliderSurface.h -- what every registry fixture for a gliding slider shares; the slider-class half is defined
// in UndoGlideSurfacesSliders.cpp.

#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UndoGlideSurfaces.h"

namespace undo_glide_test {

/** Runs every slider glide off screen for as long as it lives, also one a restore builds. */
struct ForceSliderGlides {
    ForceSliderGlides() { synth::ui::SliderValueGlide::forceAllForTest(true); }
    ~ForceSliderGlides() { synth::ui::SliderValueGlide::forceAllForTest(false); }
};

/** A slider as the restore glide draws it; the position is in hundredths of its travel. */
class SliderSurface : public Surface {
public:
    /** The control's own value, and the readout painted outside it ("" for a control with none). */
    double value() const { return slider().getValue(); }
    virtual juce::String readout() const { return {}; }
    juce::Slider& control() const { return slider(); }
    double drawn() const override { return 100.0 * synth::ui::drawnProportionOf(slider()); }
    bool gliding() const override { return synth::ui::isValueGliding(slider()); }
    void stepTo(double elapsedMs) override {
        if (auto* g = glide())
            g->stepForTest(elapsedMs);
    }
    float alpha() const override { return glide() != nullptr ? glide()->alpha() : 1.0f; }
    juce::Component* paintedComponent() override { return &slider(); }
    bool repaintsWholeComponent() const override { return true; }

protected:
    virtual juce::Slider& slider() const = 0;
    /** Null when the control never opted in, so that it fails by name in its test. */
    synth::ui::SliderValueGlide* glide() const;
    /** Runs the glide although nothing is on screen. */
    void animate();
    /** A press, a drag by (dx, dy) and a release: one gesture. */
    void drag(int dy, int dx = 0);
};

/** The controls that opted in one by one (UndoGlideSurfacesSlidersMore.cpp). */
std::unique_ptr<SliderSurface> makeMixerPan();
std::unique_ptr<SliderSurface> makeMixerSendLevel();
std::unique_ptr<SliderSurface> makeModMatrixAmount();
std::unique_ptr<SliderSurface> makeModDotAmountBar();
std::unique_ptr<SliderSurface> makeThresholdSlider();
std::unique_ptr<SliderSurface> makeHostedPluginKnob();
std::unique_ptr<SliderSurface> makePerNoteSmoothness();
std::unique_ptr<SliderSurface> makeSamplerMapField();
std::unique_ptr<SliderSurface> makeModulatorRate();

} // namespace undo_glide_test
