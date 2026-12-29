// An EQ window that hears whatever a test feeds it, with a real graph and undo history behind it.
#pragma once

#include "../EQCompare/FakeEqCompareSource.h"
#include "../EqControlsRig.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FX/ParametricEQ/ParametricEQFilterDesign.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/ModuleViews/EQWindow.h"
#include <random>

namespace synth::test {

/** Noise with two humps, at 300 Hz and a smaller one at 3 kHz: always worth two or more cuts. */
class HumpedNoise {
public:
    explicit HumpedNoise(float humpDb = 10.0f) {
        synth::eq::writeBiquad(synth::eq::BandType::Peak, 300.0f, humpDb, 1.4f, kRate, low_.c);
        synth::eq::writeBiquad(synth::eq::BandType::Peak, 3000.0f, humpDb * 0.7f, 1.4f, kRate, high_.c);
    }
    /** Allocates nothing, so a module may call it while it renders. */
    void fill(float* out, int samples) {
        for (int i = 0; i < samples; ++i)
            out[i] = high_.run(low_.run(level_(random_)));
    }
    static constexpr double kRate = 48000.0;

private:
    struct Biquad {
        float c[5]{};
        double z1 = 0.0, z2 = 0.0;
        float run(float x) {
            const double y = c[0] * x + z1;
            z1 = c[1] * x - c[3] * y + z2;
            z2 = c[2] * x - c[4] * y;
            return (float)y;
        }
    };
    std::mt19937 random_{7};
    std::normal_distribution<float> level_{0.0f, 0.03f};
    Biquad low_, high_;
};

struct SuggestRig {
    juce::ScopedJuceInitialiser_GUI gui;
    FakeEqCompareSource source;
    // On the heap: a test with several rigs would overflow the 1 MB stack of a Windows thread.
    const std::unique_ptr<AudioEngine> engineOwner = std::make_unique<AudioEngine>();
    AudioEngine& engine = *engineOwner;
    AppUndoManager undo;
    juce::AudioProcessorGraph::Node::Ptr node;
    ParametricEQModule* eq = nullptr;
    ShortcutManager shortcuts;
    EqControlsRig controls; // before the window, which lets go of it
    std::unique_ptr<EQWindow> window;
    HumpedNoise noise;
    float fader = 1.0f;

    explicit SuggestRig(float humpDb = 10.0f)
        : noise(humpDb) {
        source.add("Vocal");
        source.add("Bass");
        eq = new ParametricEQModule();
        node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(eq));
        window = std::make_unique<EQWindow>(*eq);
        window->setGestureCallbacks([this] { undo.captureBeforeState(engine.getGraph()); },
                                    [this] { undo.pushSnapshotFromCapture(engine.getGraph()); });
        window->setShortcutManager(&shortcuts);
        window->setUndoManager(&undo);
        window->compareWith(source, "eq");
        controls.bind(*window);
    }

    EQWindow* hosted = nullptr; // a test's own body in place of `window`, over the same source and EQ
    EQWindow& body() { return hosted != nullptr ? *hosted : *window; }
    synth::ui::EQSuggest& suggest() { return *body().getSuggest(); }
    synth::ui::EQSuggestModel& model() { return suggest().getModel(); }
    synth::ui::EQSuggestModel::State state() { return model().state(); }
    juce::String hint() { return window->getHintForTest().getHint().spoken(); }

    /** The song plays (or stands still) while the window runs. */
    void run(double seconds, bool sounding = true) {
        constexpr int kHop = 1600;
        std::vector<float> sound((size_t)kHop);
        for (double at = 0.0; at < seconds; at += kHop / HumpedNoise::kRate) {
            noise.fill(sound.data(), kHop);
            if (!sounding)
                std::fill(sound.begin(), sound.end(), 0.0f);
            source.output.tap->push(sound.data(), sound.data(), kHop, HumpedNoise::kRate);
            for (auto& x : sound)
                x *= fader;
            source.edited.tap->push(sound.data(), sound.data(), kHop, HumpedNoise::kRate);
            for (auto& [name, feed] : source.feeds)
                feed.tone(name == "Vocal" ? 3000.0 : 60.0, sounding ? 0.2f : 0.0f, kHop);
            source.manualHub->tick(kHop / HumpedNoise::kRate);
            body().getCompare()->getLayer().stepForTest(1000.0 * kHop / HumpedNoise::kRate);
            suggest().stepForTest(1000.0 * kHop / HumpedNoise::kRate);
        }
    }
    /** Presses Suggest and plays until it shows its answer. */
    bool suggestNow() {
        suggest().getButton().onClick();
        run(10.0);
        return state() == synth::ui::EQSuggestModel::State::Showing;
    }
    void addUserBands(int count) {
        for (int i = 0; i < count; ++i) {
            window->getCurve().onGestureStart();
            eq->addBand(100.0f + 50.0f * (float)i, synth::eq::BandType::Peak);
            window->getCurve().onGestureEnd();
        }
        window->getCurve().timerCallback();
    }
    juce::String savedState() {
        juce::MemoryBlock block;
        eq->getStateInformation(block);
        return block.toBase64Encoding() + juce::JSON::toString(eq->getExtraState());
    }
};

} // namespace synth::test
