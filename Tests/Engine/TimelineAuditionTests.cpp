// An edit being tried out (AudioEngine/TimelineAudition.h) is heard from the published timeline while it lives, comes
// along with any other publish, never touches the document, and never reaches a file: a bounce, a stem export and a
// host's offline render play the document's own notes, whatever is being tried out meanwhile.

#include "../Mixer/MasterSafetyOff.h"
#include "../Timeline/TimelineMidiSource/TimelineMidiSourceTestHelpers.h"
#include "../UniqueTempDir.h"
#include "AudioEngine/TimelineAudition.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/MasterModule.h"
#include "Plugin/PluginProcessor.h"
#include "Transport/BounceExporter.h"
#include "Transport/StemExporter.h"

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

NodeID addModule(juce::AudioProcessorGraph& graph, const juce::String& type) {
    auto node = graph.addNode(synth::AIStateMapper::createModule(type));
    return node != nullptr ? node->nodeID : NodeID{};
}

// Track In -> Poly MIDI, whose gate is the sound: the output says exactly when each note plays.
void buildSong(juce::AudioProcessorGraph& graph) {
    graph.clear();
    const auto in = addModule(graph, "Track In"), poly = addModule(graph, "Poly MIDI");
    const auto strip = addModule(graph, "Channel Strip"), master = addModule(graph, "Master");
    const auto out = addModule(graph, "Audio Output");
    auto* trackIn = graph.getNodeForId(in);
    ASSERT_NE(trackIn, nullptr);
    trackIn->properties.set("uuid", kMyUuid);
    dynamic_cast<TimelineMidiSourceModule*>(trackIn->getProcessor())->setNodeUuid(kMyUuid);
    constexpr int kMidi = juce::AudioProcessorGraph::midiChannelIndex;
    bool wired = graph.addConnection({{in, kMidi}, {poly, kMidi}});
    wired = graph.addConnection({{poly, 8}, {strip, 0}}) && wired;
    wired = graph.addConnection({{poly, 8}, {strip, ChannelStripModule::kRightBase}}) && wired;
    wired = graph.addConnection({{strip, 0}, {master, MasterModule::kMixLeft}}) && wired;
    wired = graph.addConnection({{strip, ChannelStripModule::kRightBase}, {master, MasterModule::kMixRight}}) && wired;
    for (int ch = 0; ch < 2; ++ch)
        wired = graph.addConnection({{master, ch}, {out, ch}}) && wired;
    EXPECT_TRUE(wired);
    testutil::turnOffMasterSafetyLimiter(graph);
}

// Two short notes, and an edit that moves the second one later.
struct Song : Doc {
    synth::NoteId second;
    std::shared_ptr<const synth::TimelineEdit> edit;

    Song()
        : Doc(kMyUuid, 4.0) {
        doc.addNote(clipId, makeNote(0.0, 60, 0.25));
        second = doc.addNote(clipId, makeNote(0.5, 62, 0.25));
    }
    void tryOut(AudioEngine& engine, double start) {
        edit = std::make_shared<const synth::TimelineEdit>(
            [id = second, start](TimelineDoc& tried) { tried.moveNote(id, start, 62); });
        engine.setTimelineAudition(edit);
        engine.publishTimeline(doc);
    }
    void letGo(AudioEngine& engine) {
        edit.reset();
        engine.publishTimeline(doc);
    }
};

struct App {
    const std::unique_ptr<AudioEngine> owner = std::make_unique<AudioEngine>(AudioEngine::HostMode::Hosted);
    AudioEngine& engine = *owner;
    Song song;

    App() {
        engine.initialise();
        buildSong(engine.getGraph());
        engine.prepareForHost(kSampleRate, kBlock, 0, 2);
        engine.publishTimeline(song.doc);
    }
    ~App() {
        engine.releaseFromHost();
        engine.shutdown();
    }
    std::vector<double> publishedStarts() {
        std::vector<double> starts;
        for (const auto& note : engine.getTimelineSnapshots().beginAudioBlock().notes)
            starts.push_back(note.startBeat);
        return starts;
    }
};

synth::BounceOptions twoBeats() {
    synth::BounceOptions options;
    options.endBeat = 2.0;
    options.sampleRate = kSampleRate;
    options.blockSize = kBlock;
    options.bitDepth = 32;
    return options;
}

std::vector<float> samplesOf(const juce::File& file) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (reader == nullptr)
        return {};
    juce::AudioBuffer<float> audio((int)reader->numChannels, (int)reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
    return {audio.getReadPointer(0), audio.getReadPointer(0) + audio.getNumSamples()};
}

std::vector<float> bounced(bool tryingOut) {
    App app;
    if (tryingOut)
        app.song.tryOut(app.engine, 1.0);
    const auto file = synth::test::uniqueTempFile("agentsynth_timeline_audition.wav");
    const auto result = synth::BounceExporter::bounce(app.engine, file, twoBeats());
    EXPECT_TRUE(result.ok) << result.message;
    if (tryingOut)
        EXPECT_EQ(app.publishedStarts(), (std::vector<double>{0.0, 1.0})) << "still heard once the file is written";
    auto samples = samplesOf(file);
    file.deleteFile();
    return samples;
}

std::vector<float> stemOf(bool tryingOut) {
    App app;
    if (tryingOut)
        app.song.tryOut(app.engine, 1.0);
    const auto folder = synth::test::uniqueTempFile("agentsynth_timeline_audition_stems");
    folder.createDirectory();
    const auto result = synth::StemExporter::exportStems(app.engine, folder, twoBeats());
    EXPECT_TRUE(result.ok) << result.message;
    auto samples = result.stemFiles.isEmpty() ? std::vector<float>{} : samplesOf(result.stemFiles[0]);
    folder.deleteRecursively();
    return samples;
}

enum class Trying { Nothing, FromTheStart, HalfWay };

// The plugin in a host, two beats of the song, offline or live.
std::vector<float> hosted(Trying trying, bool offline) {
    synth::AgentSynthAudioProcessor plugin;
    auto& engine = plugin.getAudioEngine();
    Song song;
    buildSong(engine.getGraph());
    plugin.setPlayConfigDetails(0, 2, kSampleRate, kBlock);
    plugin.prepareToPlay(kSampleRate, kBlock);
    plugin.setNonRealtime(offline);
    engine.publishTimeline(song.doc);
    if (trying == Trying::FromTheStart)
        song.tryOut(engine, 1.0);
    engine.getTransport().play();
    std::vector<float> out;
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    for (int block = 0; block < blockOfBeat(2.0); ++block) {
        if (trying == Trying::HalfWay && block == 10)
            song.tryOut(engine, 1.0);
        buffer.clear();
        plugin.processBlock(buffer, midi);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kBlock);
    }
    plugin.releaseResources();
    return out;
}

float loudest(const std::vector<float>& samples) {
    float peak = 0.0f;
    for (const float x : samples)
        peak = std::max(peak, std::abs(x));
    return peak;
}

} // namespace

TEST(TimelineAudition, WhatIsPublishedFollowsTheEditAndComesBackWhenItIsLetGo) {
    App app;
    const std::vector<double> own{0.0, 0.5};
    EXPECT_EQ(app.publishedStarts(), own);
    app.song.tryOut(app.engine, 0.75);
    EXPECT_EQ(app.publishedStarts(), (std::vector<double>{0.0, 0.75}));
    app.song.tryOut(app.engine, 1.0);
    EXPECT_EQ(app.publishedStarts(), (std::vector<double>{0.0, 1.0}));
    app.song.letGo(app.engine);
    EXPECT_EQ(app.publishedStarts(), own);
}

TEST(TimelineAudition, AnUnrelatedPublishKeepsTheEditAndTheDocumentNeverHasIt) {
    App app;
    const auto before = juce::JSON::toString(app.song.doc.toVar());
    const auto revision = app.song.doc.getRevision();
    app.song.tryOut(app.engine, 1.0);
    EXPECT_EQ(juce::JSON::toString(app.song.doc.toVar()), before);
    EXPECT_EQ(app.song.doc.getRevision(), revision);

    ASSERT_TRUE(app.song.doc.addNote(app.song.clipId, makeNote(2.0, 64, 0.25)).isValid());
    app.engine.publishTimeline(app.song.doc);
    EXPECT_EQ(app.publishedStarts(), (std::vector<double>{0.0, 1.0, 2.0}));
}

TEST(TimelineAudition, AnEditThatIsGoneIsNotPlayedEvenBeforeItsOwnerPublishes) {
    App app;
    app.song.tryOut(app.engine, 1.0);
    app.song.edit.reset(); // its owner was destroyed
    TimelineDoc other;     // and another project was opened
    app.engine.publishTimeline(other);
    EXPECT_TRUE(app.publishedStarts().empty());
    app.engine.publishTimeline(app.song.doc);
    EXPECT_EQ(app.publishedStarts(), (std::vector<double>{0.0, 0.5}));
}

TEST(TimelineAudition, ABounceAndAStemHoldTheDocumentsOwnNotes) {
    const auto bounce = bounced(false), stem = stemOf(false);
    ASSERT_GT(loudest(bounce), 0.1f);
    ASSERT_GT(loudest(stem), 0.1f);
    EXPECT_EQ(bounced(true), bounce);
    EXPECT_EQ(stemOf(true), stem);
}

TEST(TimelineAudition, AHostsOfflineRenderHoldsTheDocumentsOwnNotesAlsoWhenAnEditStartsMidWay) {
    const auto plain = hosted(Trying::Nothing, true);
    ASSERT_GT(loudest(plain), 0.1f);
    EXPECT_EQ(hosted(Trying::FromTheStart, true), plain);
    EXPECT_EQ(hosted(Trying::HalfWay, true), plain);
    EXPECT_NE(hosted(Trying::FromTheStart, false), hosted(Trying::Nothing, false)) << "a live host does play it";
}
