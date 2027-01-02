// The Drum Kit card's Density and Variation inside the real engine: a track that plays the kit follows its knobs and
// their cables with no other wiring, a cable drawn or cut changes that at once, and a bounce hears what playback heard.
// docs/timeline/drum-machine.md#density-chance-and-variation.

#include "../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/DrumKitClipLinks.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/BounceExporter.h"
#include "Transport/OfflineTransportDriver.h"
#include <gtest/gtest.h>
#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>

namespace {

constexpr const char* kUuid = "11111111-2222-3333-4444-555555555555";
constexpr double kRate = 48000.0;

struct Cables {
    bool trackToKit = true;
    bool lfoToDensity = false;
};

/** A track with a one-bar hat pattern, cabled into a Drum Kit, inside a hosted engine. */
struct KitTrack {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    synth::TimelineDoc doc;
    synth::ClipId clip;

    explicit KitTrack(Cables cables = {}) {
        engine.initialise();
        juce::String lfo;
        if (cables.lfoToDensity)
            lfo = R"(, {"id": 4, "type": "LFO", "params": {"rateHz": 1.0}})";
        const auto patch = juce::JSON::parse(juce::String(R"({"nodes": [
            {"id": 1, "type": "Track In", "uuid": ")") +
                                             kUuid + R"("},
            {"id": 2, "type": "Drum Kit"},
            {"id": 3, "type": "Audio Output"})" +
                                             lfo + R"(], "connections": [
            {"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0},
            {"src": 2, "srcPort": 1, "dst": 3, "dstPort": 1}]})");
        EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
        if (cables.trackToKit)
            cableTrack(true);
        if (cables.lfoToDensity)
            EXPECT_TRUE(engine.getGraph().addConnection(
                {{node("LFO")->nodeID, 0}, {node("Drum Kit")->nodeID, DrumKitModule::kClipModBase}}));
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
        doc.setTrackBinding(track, kUuid);
        clip = doc.addClip(track, 0.0, 4.0, "Beat");
        for (int i = 0; i < 8; ++i) {
            synth::MidiNote note;
            note.startBeat = i * 0.5;
            note.lengthBeats = 0.1;
            note.pitch = 42;
            note.velocity = i % 2 == 0 ? 100 : 60;
            doc.addNote(clip, note);
        }
        engine.publishTimeline(doc);
        synth::linkDrumKitsToTracks(engine.getGraph());
    }
    ~KitTrack() {
        engine.releaseFromHost();
        engine.shutdown();
    }

    juce::AudioProcessorGraph::Node* node(const juce::String& type) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->getProcessor()->getName() == type)
                return n;
        return nullptr;
    }
    void cableTrack(bool on) {
        const juce::AudioProcessorGraph::Connection cable{
            {node("Track In")->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
            {node("Drum Kit")->nodeID, juce::AudioProcessorGraph::midiChannelIndex}};
        auto& graph = engine.getGraph();
        EXPECT_TRUE(on ? graph.addConnection(cable) : graph.removeConnection(cable));
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(node("Drum Kit")->getProcessor()); }
    TimelineMidiSourceModule& trackIn() {
        return *dynamic_cast<TimelineMidiSourceModule*>(node("Track In")->getProcessor());
    }
    void set(const char* id, float value) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&kit(), id));
        ASSERT_NE(p, nullptr) << id;
        p->setValueNotifyingHost(p->convertTo0to1(value));
    }
    juce::AudioBuffer<float> play(double beats, int block = 512) {
        synth::OfflineTransportDriver driver(engine, kRate, block, 2);
        driver.getTransport().play();
        return driver.renderToBeat(beats);
    }
};

double energy(const juce::AudioBuffer<float>& audio) {
    double sum = 0.0;
    for (int i = 0; i < audio.getNumSamples(); ++i)
        sum += (double)audio.getSample(0, i) * audio.getSample(0, i);
    return sum;
}

float difference(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) {
    float most = a.getNumSamples() == b.getNumSamples() ? 0.0f : 1.0f;
    for (int i = 0; i < std::min(a.getNumSamples(), b.getNumSamples()); ++i)
        most = std::max(most, std::abs(a.getSample(0, i) - b.getSample(0, i)));
    return most;
}

} // namespace

TEST(DrumKitClipLink, TheKnobAloneThinsAndAddsWithNoCable) {
    const auto at = [](float density) {
        KitTrack song;
        song.set(DrumKitModule::kClipDensityId, density);
        return energy(song.play(8.0));
    };
    const double drawn = at(0.5f), less = at(0.2f), more = at(0.9f), none = at(0.0f);
    EXPECT_LT(less, drawn * 0.8);
    EXPECT_GT(more, drawn * 1.05);
    EXPECT_GT(less, 0.0);
    EXPECT_EQ(none, 0.0);
}

TEST(DrumKitClipLink, ATrackThatPlaysNoKitCarriesNothingAndFollowsNothing) {
    KitTrack song({.trackToKit = false});
    EXPECT_EQ(song.trackIn().linkedDrumKitCount(), 0);
    EXPECT_TRUE(synth::tracksPlayingDrumKits(song.engine.getGraph()).empty());
    EXPECT_TRUE(synth::drumKitsPlayedBy(song.engine.getGraph(), song.node("Track In")->nodeID).empty());
}

// The knob already stands at 80% when the track is cabled to the kit, and nobody edits the clip: the engine must ask
// for the timeline again, or the hits the knob adds would be missing until the next edit.
TEST(DrumKitClipLink, CablingATrackToAKitAsksForTheTimelineAgainAndCuttingItToo) {
    KitTrack song({.trackToKit = false});
    int asked = 0;
    song.engine.onDrumKitTracksChanged = [&] {
        ++asked;
        song.engine.publishTimeline(song.doc);
    };
    song.set(DrumKitModule::kClipDensityId, 0.8f);
    song.cableTrack(true);
    song.engine.changeListenerCallback(&song.engine.getGraph());
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(song.trackIn().linkedDrumKitCount(), 1);
    song.engine.changeListenerCallback(&song.engine.getGraph());
    EXPECT_EQ(asked, 1) << "the same tracks: nothing to ask for";
    song.cableTrack(false);
    song.engine.changeListenerCallback(&song.engine.getGraph());
    EXPECT_EQ(asked, 2);
    EXPECT_EQ(song.trackIn().linkedDrumKitCount(), 0);
    song.engine.onDrumKitTracksChanged = nullptr;
}

TEST(DrumKitClipLink, ACableOnTheJackMovesDensityFromTheKnobsValue) {
    KitTrack song({.lfoToDensity = true});
    song.set(DrumKitModule::kClipDensityId, 0.6f);
    synth::OfflineTransportDriver driver(song.engine, kRate, 512, 2);
    driver.getTransport().play();
    double low = 10.0, high = -10.0;
    driver.renderToBeat(8.0, [&](const juce::AudioBuffer<float>&, const synth::BlockTimeInfo&) {
        low = std::min(low, song.trackIn().drumBeatNow().density);
        high = std::max(high, song.trackIn().drumBeatNow().density);
    });
    EXPECT_LT(low, 0.55) << "the cable pulls it below the knob";
    EXPECT_GT(high, 0.65) << "and pushes it above";
    const auto* knob = findParameterByID(&song.kit(), DrumKitModule::kClipDensityId);
    EXPECT_NEAR(knob->getValue(), 0.6f, 1.0e-4f) << "the cable never writes the knob";
}

TEST(DrumKitClipLink, ABounceHearsWhatPlaybackHeard) {
    KitTrack live;
    live.set(DrumKitModule::kClipDensityId, 0.7f);
    live.set(DrumKitModule::kClipVariationId, 0.4f);
    const auto played = live.play(8.0);
    const auto file = synth::test::uniqueTempFile("drum-clip-density.wav");
    {
        KitTrack song;
        song.set(DrumKitModule::kClipDensityId, 0.7f);
        song.set(DrumKitModule::kClipVariationId, 0.4f);
        synth::BounceOptions options;
        options.endBeat = 8.0;
        options.sampleRate = kRate;
        options.bitDepth = 32;
        const auto result = synth::BounceExporter::bounce(song.engine, file, options);
        ASSERT_TRUE(result.ok) << result.message;
    }
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
    ASSERT_NE(reader, nullptr);
    juce::AudioBuffer<float> bounced(2, played.getNumSamples());
    reader->read(&bounced, 0, played.getNumSamples(), 0, true, true);
    reader.reset();
    file.deleteFile();
    ASSERT_GT(energy(played), 0.0);
    EXPECT_LT(difference(played, bounced), 1.0e-4f);
}

TEST(DrumKitClipLink, TheTwoParametersComeLastBeforeTheRingSaveAndStayOutOfTheAssistantsView) {
    DrumKitModule kit;
    const auto& params = kit.getParameters();
    ASSERT_GE(params.size(), 6);
    const auto idOf = [&](int fromEnd) {
        return dynamic_cast<juce::AudioProcessorParameterWithID*>(params[params.size() - fromEnd])->paramID;
    };
    EXPECT_EQ(idOf(6), DrumKitModule::kClipDensityId);
    EXPECT_EQ(idOf(5), DrumKitModule::kClipVariationId);
    EXPECT_FLOAT_EQ(findParameterByID(&kit, DrumKitModule::kClipDensityId)->getDefaultValue(), 0.5f);
    EXPECT_FLOAT_EQ(findParameterByID(&kit, DrumKitModule::kClipVariationId)->getDefaultValue(), 0.0f);
    EXPECT_TRUE(DrumKitModule::isHiddenFromModel(DrumKitModule::kClipDensityId));
    EXPECT_TRUE(DrumKitModule::isHiddenFromModel(DrumKitModule::kClipVariationId));

    KitTrack song;
    song.set(DrumKitModule::kClipDensityId, 0.8f);
    song.set(DrumKitModule::kClipVariationId, 0.25f);
    const auto saved = synth::AIStateMapper::graphToJSON(song.engine.getGraph());
    KitTrack reloaded;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(saved, reloaded.engine.getGraph(), true, true));
    EXPECT_NEAR(findParameterByID(&reloaded.kit(), DrumKitModule::kClipDensityId)->getValue(), 0.8f, 1.0e-4f);
    EXPECT_NEAR(findParameterByID(&reloaded.kit(), DrumKitModule::kClipVariationId)->getValue(), 0.25f, 1.0e-4f);
    EXPECT_EQ(reloaded.trackIn().linkedDrumKitCount(), 1) << "a loaded project is linked at once";
}

// Keys played live and a cabled sequencer both reach the kit as plain MIDI, so the kit itself must play every one.
TEST(DrumKitClipLink, NotesThatReachTheKitByCableOrByHandAreNeverThinned) {
    const auto at = [](float density, float variation) {
        DrumKitModule kit;
        dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&kit, DrumKitModule::kClipDensityId))
            ->setValueNotifyingHost(density);
        dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&kit, DrumKitModule::kClipVariationId))
            ->setValueNotifyingHost(variation);
        kit.setRateAndBufferSizeDetails(kRate, 512);
        kit.prepareToPlay(kRate, 512);
        int hits = 0;
        for (int i = 0; i < 16; ++i) {
            juce::AudioBuffer<float> audio(std::max(kit.getTotalNumInputChannels(), kit.getTotalNumOutputChannels()),
                                           512);
            audio.clear();
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(10, i % 2 == 0 ? 36 : 42, (juce::uint8)(i < 8 ? 100 : 30)), 0);
            kit.processBlock(audio, midi);
        }
        for (int pad = 0; pad < synth::drums::kMaxPads; ++pad)
            hits += (int)synth::drums::padHitCount(kit.padHitWord(pad));
        return hits;
    };
    EXPECT_EQ(at(0.5f, 0.0f), 16);
    EXPECT_EQ(at(0.0f, 0.0f), 16);
    EXPECT_EQ(at(0.0f, 1.0f), 16);
}

// The same bar at the clip's own Density 50, 20 and 80. With AGENTSYNTH_PROOF_DIR set each is also written there
// as a file of its own to listen to.
TEST(DrumKitClipLink, TheSameBeatHasFewerHitsAt20AndMoreAt80) {
    const juce::String dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_PROOF_DIR", {});
    std::map<int, int> hits;
    for (const int percent : {50, 20, 80}) {
        KitTrack song;
        for (const auto& [pitch, beats] : std::vector<std::pair<int, std::vector<double>>>{
                 {36, {0.0, 1.5, 2.0, 3.75}}, {38, {1.0, 3.0}}, {42, {0.25, 1.25, 2.75}}})
            for (const double beat : beats) {
                synth::MidiNote note;
                note.startBeat = beat;
                note.lengthBeats = 0.1;
                note.pitch = pitch;
                note.velocity = 100;
                song.doc.addNote(song.clip, note);
            }
        for (const int pitch : {36, 38, 42})
            song.doc.setClipRowDensity(song.clip, pitch, percent * 0.01);
        auto last = song.clip;
        for (int bar = 1; bar < 4; ++bar)
            last = song.doc.duplicateClip(last); // each copy lands after the one before
        song.engine.publishTimeline(song.doc);
        const auto audio = song.play(17.0);
        for (int pad = 0; pad < synth::drums::kMaxPads; ++pad)
            hits[percent] += (int)synth::drums::padHitCount(song.kit().padHitWord(pad));
        if (dir.isNotEmpty()) {
            const auto file = juce::File(dir).getChildFile("density-" + juce::String(percent) + ".wav");
            ASSERT_TRUE(juce::File(dir).createDirectory());
            file.deleteFile();
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatWriter> writer(
                format.createWriterFor(new juce::FileOutputStream(file), kRate, 2, 24, {}, 0));
            ASSERT_NE(writer, nullptr);
            ASSERT_TRUE(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()));
            std::cout << "density " << percent << "%: " << hits[percent] << " hits in four bars, "
                      << file.getFullPathName() << std::endl;
        }
    }
    EXPECT_EQ(hits[50], 68) << "four copies of the 17 drawn hits";
    EXPECT_LT(hits[20], hits[50]);
    EXPECT_GT(hits[20], 0);
    EXPECT_GT(hits[80], hits[50]);
}
