// Suggest on a real graph: noise into an EQ into a channel strip, heard at the graph's own taps. The strip's fader
// changes neither what is suggested nor, with a track to compare with, the balance it is fitted from; and what Apply
// writes sounds like what was tried.

#include "../EqControlsRig.h"
#include "AudioEngine/Listening/ListenPointLookup.h"
#include "EQSuggestRig.h"
#include "Modules/ChannelStripModule.h"
#include <gtest/gtest.h>

namespace {
using Graph = juce::AudioProcessorGraph;
using State = synth::ui::EQSuggestModel::State;
constexpr int kBlock = 480;

class NoiseSource : public ModuleBase {
public:
    NoiseSource()
        : ModuleBase("Noise", 0, 2) {}
    void prepareToPlay(double, int) override {}
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        noise.fill(buffer.getWritePointer(0), buffer.getNumSamples());
        buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    ModuleType getModuleType() const override { return ModuleType::Math; }
    synth::test::HumpedNoise noise;
};

struct GraphRig {
    struct Source : synth::test::FakeEqCompareSource {
        std::shared_ptr<synth::ListenTap> stripTap, eqTap, otherTap;
        Taps tapsFor(const juce::String& eq, const std::vector<juce::String>& strips) override {
            Taps taps;
            taps.edited = {eq, stripTap};
            if (!strips.empty())
                taps.compared.push_back({strips.front(), otherTap});
            return taps;
        }
        std::shared_ptr<synth::ListenTap> outputTapFor(const juce::String&) override { return eqTap; }
    };

    juce::ScopedJuceInitialiser_GUI gui;
    // On the heap: two of these in one test come close to the 1 MB stack of a Windows thread.
    const std::unique_ptr<AudioEngine> engineOwner = std::make_unique<AudioEngine>(AudioEngine::HostMode::Hosted);
    AudioEngine& engine = *engineOwner;
    Source source;
    ParametricEQModule* eq = nullptr;
    synth::test::EqControlsRig controls; // before the window, which lets go of it
    std::unique_ptr<EQWindow> window;
    juce::AudioBuffer<float> audio{2, kBlock};
    juce::MidiBuffer midi;

    explicit GraphRig(float faderDb) {
        engine.initialise();
        auto& graph = engine.getGraph();
        graph.clear();
        engine.prepareForHost(synth::test::HumpedNoise::kRate, kBlock, 0, 2);
        const auto addChannel = [&](float db) {
            const auto noise = graph.addNode(std::make_unique<NoiseSource>())->nodeID;
            const auto eqNode = graph.addNode(std::make_unique<ParametricEQModule>())->nodeID;
            auto made = std::make_unique<ChannelStripModule>();
            for (auto* parameter : made->getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
                    ranged != nullptr && ranged->getName(64) == "Gain")
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(db));
            const auto strip = graph.addNode(std::move(made))->nodeID;
            EXPECT_TRUE(graph.addConnection({{noise, 0}, {eqNode, 0}}));
            EXPECT_TRUE(graph.addConnection({{eqNode, 0}, {strip, 0}}));
            return std::pair{eqNode, strip};
        };
        const auto [mine, strip] = addChannel(faderDb);
        const auto [theirs, otherStrip] = addChannel(0.0f);
        juce::ignoreUnused(theirs);
        eq = dynamic_cast<ParametricEQModule*>(graph.getNodeForId(mine)->getProcessor());
        source.eqTap = synth::listenTapOf(graph, mine);
        source.stripTap = synth::listenTapOf(graph, strip);
        source.otherTap = synth::listenTapOf(graph, otherStrip);
        source.add("Other");
        window = std::make_unique<EQWindow>(*eq);
        window->compareWith(source, "eq");
        controls.bind(*window);
    }
    ~GraphRig() {
        window.reset();
        engine.shutdown();
    }
    synth::ui::EQSuggestModel& model() { return window->getSuggest()->getModel(); }
    void render(double seconds) {
        constexpr int kBlocks = 3;
        const double pass = kBlocks * kBlock / synth::test::HumpedNoise::kRate;
        for (double at = 0.0; at < seconds; at += pass) {
            for (int i = 0; i < kBlocks; ++i) {
                audio.clear();
                engine.processHostBlock(audio, midi);
            }
            source.manualHub->tick(pass);
            window->getCompare()->getLayer().stepForTest(1000.0 * pass);
            window->getSuggest()->stepForTest(1000.0 * pass);
        }
    }
};
} // namespace

TEST(EQSuggestGraph, MovingTheRealFaderDoesNotChangeTheAnswer) {
    for (const bool compared : {false, true}) {
        GraphRig loud(0.0f), quiet(-20.0f);
        for (auto* rig : {&loud, &quiet}) {
            if (compared)
                rig->window->getCompare()->getModel().toggle({"Other"});
            rig->window->getSuggest()->getButton().onClick();
            rig->render(10.0);
            ASSERT_EQ(rig->model().state(), State::Showing);
        }
        EXPECT_EQ(loud.model().measurement().balanceDb, quiet.model().measurement().balanceDb);
        if (compared) {
            EXPECT_NEAR(loud.model().measurement().editedStripDb[25] - quiet.model().measurement().editedStripDb[25],
                        20.0f, 1.0f)
                << "the fader did move";
        } else {
            ASSERT_EQ(loud.model().offers().size(), quiet.model().offers().size());
            for (size_t i = 0; i < loud.model().offers().size(); ++i)
                EXPECT_EQ(loud.model().offers()[i].band, quiet.model().offers()[i].band);
        }
    }
}

TEST(EQSuggestGraph, AnAppliedSuggestionLeavesLittleToSuggest) {
    GraphRig rig(0.0f);
    rig.window->getSuggest()->getButton().onClick();
    rig.render(10.0);
    ASSERT_EQ(rig.model().state(), State::Showing);
    float before = 0.0f, after = 0.0f;
    for (const auto& offer : rig.model().offers())
        before += std::abs(offer.band.gainDb);
    rig.window->getSuggest()->apply();
    rig.window->getSuggest()->getButton().onClick();
    rig.render(10.0);
    for (const auto& offer : rig.model().offers())
        after += std::abs(offer.band.gainDb);
    EXPECT_LT(after, 0.6f * before) << "a second suggestion hears the first one's work";
}
