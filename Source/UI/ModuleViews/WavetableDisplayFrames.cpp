// WavetableDisplayFrames.cpp -- the Wavetable view's display-rate frames: the 15 Hz tick notices a moving position or
// warp and starts the pump, which calls tick() once per display refresh until the picture rests. Kept out of the
// header so the wide WavetableDisplayComponent.h does not pull MotionFramePump.h into every file that includes it.
#include "UI/ModuleViews/WavetableDisplayComponent.h"

#include "UI/Layout/MotionFramePump.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaField.h"

WavetableDisplayComponent::WavetableDisplayComponent(WavetableOscillatorModule& moduleToDisplay)
    : module(moduleToDisplay) {
    setInterceptsMouseClicks(false, true); // only the missing-sound notice takes clicks
    setComponentID("wavetableDisplay");
    setTitle("Wavetable display");
    setDescription("The wavetable frame the oscillator plays now");
    setTooltip("Wavetable display: the frame the oscillator plays now");
    startFromLivePosition();
    refreshWaveform();
    synth::ui::syncMissingSoundNotice(missingNotice, module, *this);
    startTimerHz(kRestHz);
    createFramePump();
}

WavetableDisplayComponent::~WavetableDisplayComponent() { stopTimer(); }

juce::String WavetableDisplayComponent::getCaption() const {
    if (lastFrames <= 0)
        return {};
    constexpr int kFormulaLength = 24;
    const bool formula = lastName == module.getFormulaText();
    return (formula ? synth::ui::shortFormula(lastName, kFormulaLength) : lastName) + "  " +
           juce::String(getShownFrame()) + "/" + juce::String(lastFrames);
}

void WavetableDisplayComponent::createFramePump() {
    framePump = std::make_unique<synth::ui::MotionFramePump>(*this);
    framePump->onFrame = [this] { return tick(juce::Time::getMillisecondCounterHiRes()); };
}

void WavetableDisplayComponent::startFrames() { framePump->start(); }

bool WavetableDisplayComponent::framesRunning() const { return framePump->isRunning(); }

int WavetableDisplayComponent::movedFramesPerSecond() const { return framePump->movedFramesPerSecond(); }

void WavetableDisplayComponent::frameForTest() { framePump->frameForTest(); }
