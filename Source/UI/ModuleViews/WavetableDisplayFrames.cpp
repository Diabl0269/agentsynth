// WavetableDisplayFrames.cpp -- the Wavetable view's display-rate frames: the 15 Hz tick notices a moving position or
// warp and starts the pump, which calls tick() once per display refresh until the picture rests. Kept out of the
// header so the wide WavetableDisplayComponent.h does not pull MotionFramePump.h into every file that includes it.
#include "UI/ModuleViews/WavetableDisplayComponent.h"

#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/MotionFramePump.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/ModuleViews/ShapeEditor/Formula/BoxIconButton.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaField.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"

WavetableDisplayComponent::WavetableDisplayComponent(WavetableOscillatorModule& moduleToDisplay)
    : module(moduleToDisplay) {
    setInterceptsMouseClicks(false, true); // the pencil and the missing-sound notice take clicks, the card the rest
    setComponentID("wavetableDisplay");
    setTitle("Wavetable display");
    setDescription("The wavetable frame the oscillator plays now");
    setTooltip("Wavetable display: the frame the oscillator plays now");
    pencil = std::make_unique<synth::ui::BoxIconButton>("Draw your own wave",
                                                        synth::ui::drawShapeIconPath(synth::ui::DrawShape::Free));
    pencil->setComponentID("wavetablePencil");
    synth::ui::setButtonTooltip(*pencil, "Draw your own wave, or type it as a formula (or double-click the wave)");
    addAndMakeVisible(*pencil);
    startFromLivePosition();
    refreshWaveform();
    synth::ui::syncMissingSoundNotice(missingNotice, module, *this);
    startTimerHz(kRestHz);
    createFramePump();
}

void WavetableDisplayComponent::resized() {
    pencil->setBounds(getLocalBounds().reduced(4).removeFromTop(23).removeFromRight(25));
    if (missingNotice != nullptr)
        missingNotice->setBounds(getLocalBounds());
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

void WavetableDisplayComponent::startMorph(double nowMs) {
    if (lastFrames <= 0 || !isShowing() || synth::ui::motionMs(kMorphMs, 0.0) <= 0.0) {
        morphStartMs = -1.0;
        morph = 1.0f;
        return;
    }
    oldWaveform = waveform;
    oldGhosts = ghostWaveforms;
    morphStartMs = nowMs;
}

bool WavetableDisplayComponent::advanceMorph(double nowMs) {
    if (morphStartMs < 0.0)
        return false;
    const float along = juce::jlimit(0.0f, 1.0f, (float)((nowMs - morphStartMs) / kMorphMs));
    morph = synth::ui::easeOutCubic(along);
    if (along >= 1.0f)
        morphStartMs = -1.0;
    return true;
}

void WavetableDisplayComponent::blendFromOldTable() {
    if (morph >= 1.0f)
        return;
    const auto blend = [this](std::vector<float>& now, const std::vector<float>& old) {
        if (old.size() == now.size())
            for (size_t i = 0; i < now.size(); ++i)
                now[i] = synth::ui::lerp(old[i], now[i], morph);
    };
    blend(waveform, oldWaveform);
    for (size_t i = 0; i < ghostWaveforms.size(); ++i)
        blend(ghostWaveforms[i], oldGhosts[i]);
}
