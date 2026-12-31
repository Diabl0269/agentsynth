// ScanSong.h -- a song made of scripted channels, for the whole-song clash scan's tests: every channel is a source that
// plays its script by the transport's own beat, into its own channel strip. Header-only.
#pragma once

#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/Listening/ListenPointLookup.h"
#include "Modules/ChannelStripModule.h"
#include "Transport/TransportService.h"

#include <cmath>
#include <functional>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

namespace synth::test {

struct SongSound {
    double hz = 440.0;
    float amplitude = 0.0f;
};
using SongScript = std::function<SongSound(double beat)>;

/** Plays its script while the transport plays, silent while it is stopped. */
class SongSource : public ModuleBase {
public:
    explicit SongSource(SongScript scriptToPlay)
        : ModuleBase("Song", 0, 2)
        , script(std::move(scriptToPlay)) {}
    void prepareToPlay(double newRate, int) override { rate = newRate; }
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        const auto position = getPlayHead() != nullptr ? getPlayHead()->getPosition() : juce::nullopt;
        if (!position.hasValue() || !position->getIsPlaying())
            return buffer.clear();
        const double beat = position->getPpqPosition().orFallback(0.0);
        const double beatsPerSample = position->getBpm().orFallback(120.0) / 60.0 / rate;
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            const auto sound = script(beat + i * beatsPerSample);
            phase += juce::MathConstants<double>::twoPi * sound.hz / rate;
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample(ch, i, sound.amplitude * (float)std::sin(phase));
        }
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    ModuleType getModuleType() const override { return ModuleType::Math; }

private:
    SongScript script;
    double rate = 48000.0, phase = 0.0;
};

inline SongScript steadyTone(double hz, float amplitude = 0.3f) {
    return [=](double) { return SongSound{hz, amplitude}; };
}
/** At `hz` over [from, to), far away at 5 kHz elsewhere. */
inline SongScript toneBetween(double hz, double from, double to) {
    return [=](double beat) { return SongSound{beat >= from && beat < to ? hz : 5000.0, 0.3f}; };
}
/** A hit on every beat of [from, to), gone within a quarter of a beat. */
inline SongScript kickBetween(double hz, double from, double to) {
    return [=](double beat) {
        const double since = beat - std::floor(beat);
        const bool on = beat >= from && beat < to && since < 0.25;
        return SongSound{hz, on ? 0.8f * (float)std::exp(-since / 0.08) : 0.0f};
    };
}

/** The song in an engine clocked by the silent audio device, so detaching and re-attaching it is real. */
struct ScanSongRig {
    AudioEngine engine{AudioEngine::HostMode::Standalone};
    std::vector<juce::AudioProcessorGraph::NodeID> strips;

    explicit ScanSongRig(const std::vector<SongScript>& scripts) {
        engine.setSilentAudioDevice(true);
        engine.initialise();
        EXPECT_TRUE(engine.suspendDeviceCallback());
        auto& graph = engine.getGraph();
        graph.clear();
        for (const auto& script : scripts) {
            const auto source = graph.addNode(std::make_unique<SongSource>(script))->nodeID;
            const auto strip = graph.addNode(std::make_unique<ChannelStripModule>())->nodeID;
            EXPECT_TRUE(graph.addConnection({{source, 0}, {strip, 0}}));
            EXPECT_TRUE(graph.addConnection({{source, 1}, {strip, ChannelStripModule::kRightBase}}));
            strips.push_back(strip);
        }
        engine.resumeDeviceCallback();
    }
    ~ScanSongRig() { engine.shutdown(); }

    ChannelStripModule& strip(std::size_t index) {
        return dynamic_cast<ChannelStripModule&>(*engine.getGraph().getNodeForId(strips[index])->getProcessor());
    }
    std::vector<std::shared_ptr<ListenTap>> taps() {
        std::vector<std::shared_ptr<ListenTap>> all;
        for (const auto& id : strips)
            all.push_back(listenTapOf(engine.getGraph(), id));
        return all;
    }
};

} // namespace synth::test
