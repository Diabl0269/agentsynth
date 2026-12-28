#pragma once

// The grains over the Sampler card's wave while Granular plays. Not a component: it draws into the card's live layer
// (over the card's cached picture), so a frame repaints the wave area and re-renders nothing. It runs at 30 Hz only
// while something sounds, and only while the wave is on screen. Message thread only.

#include "UI/Graph/ModuleComponent/SamplerChrome/GrainPictureModel.h"
#include "UI/Theme/Theme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

class SamplerModule;
class SampleWaveformComponent;

namespace synth::ui {

class GrainPicture : private juce::Timer {
public:
    struct Host {
        juce::Component* card = nullptr;                   ///< Whose live layer this draws in.
        std::function<void(juce::Rectangle<int>)> repaint; ///< Repaints an area of that layer, card coords.
        /** The card's children that sit on the wave (handles, notices): drawn again over the grains. */
        std::function<std::vector<juce::Component*>()> overWave;
        /** True while something else owns the wave (a file drag's drop hint): the grains fade out until it ends. */
        std::function<bool()> covered;
    };

    /** `sampler` and `wave` must outlive this. */
    GrainPicture(Host host, SamplerModule& sampler, SampleWaveformComponent& wave);
    ~GrainPicture() override;

    /** The card's gated tick: starts or stops listening, and wakes the frames when a grain or a note appears. */
    void poll();
    /** One step of `seconds`: takes the engine's news and repaints the wave area. */
    void frame(double seconds);

    /** True while there is something of the grains to draw. */
    bool isShowingGrains() const noexcept { return holding_; }
    void paint(juce::Graphics& g);
    /** After the card's rings: what sits on the wave, back on top. */
    void paintOverlays(juce::Graphics& g);

    /** Where `lens` is drawn on a wave filling `area`: at least 3 px wide, its height its pitch. */
    static juce::Rectangle<float> lensBox(const GrainLens& lens, juce::Rectangle<float> area);
    /** The lens's outline for `shape` (0 Hann, 1 Smooth, 2 Sharp) filling `box`. */
    static juce::Path lensOutline(int shape, juce::Rectangle<float> box);
    /** The reading dot at `x`: sized by the lens's own height there, inside the outline, empty at the tips. */
    static juce::Rectangle<float> dotBox(int shape, juce::Rectangle<float> box, float x);
    /** A grain's colour by its side: left violet, centre the text colour, right amber. */
    static juce::Colour sideColour(const synth::theme::Colors& colours, float pan);

    // ---- For tests ----
    void setAnimateOffscreenForTest(bool on) noexcept { offscreen_ = on; }
    bool isListening() const noexcept { return listening_; }
    bool isRunning() const noexcept { return isTimerRunning(); }
    const GrainPictureModel& getModel() const noexcept { return model_; }

private:
    void timerCallback() override;
    bool onScreen() const;
    bool granular() const;
    void listen();
    void stopListening();
    void holdOverlays();
    void releaseOverlays();
    void readFeed(double seconds);
    void paintLens(juce::Graphics& g, const GrainLens& lens, juce::Rectangle<float> area, float alpha) const;

    Host host_;
    SamplerModule& sampler_;
    SampleWaveformComponent& wave_;
    std::shared_ptr<synth::sampler::GrainFeed> feed_;
    GrainPictureModel model_;
    std::vector<juce::Component::SafePointer<juce::Component>> held_;
    bool listening_ = false;
    bool holding_ = false;
    bool offscreen_ = false;
    int sampleGeneration_ = -1;
    double lastFrameMs_ = 0.0;
    std::int64_t polledClock_ = -1; // the engine's clock at the last idle poll
    int drawn_ = 0;
    double paintMicros_ = 0.0;
    double maxPaintMicros_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GrainPicture)
};

} // namespace synth::ui
