// A pattern in the Drum Sequencer and the same clip on a timeline track must send the same notes on the same samples,
// and a bounce must hear what playback heard.

#include "../../UniqueTempDir.h"
#include "AudioEngine/AudioEngine.h"
#include "DrumSequencerTestSupport.h"
#include "Modules/Envelope/NoteLength.h"
#include "Modules/TimelineMidiSourceModule.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/BounceExporter.h"
#include "Transport/OfflineTransportDriver.h"
#include <juce_audio_formats/juce_audio_formats.h>

using namespace drumseqtest;

namespace {

constexpr const char* kUuid = "11111111-2222-3333-4444-555555555555";

struct Song {
    double bpm = 120.0;
    bool loop = true;
    int bars = 4;
};

/** The clip on a timeline track, played by the real Track In. */
Hits playClip(PatternDoc& p, const Song& song, int block) {
    p.doc.setTrackBinding(p.track, kUuid);
    const auto snapshot = synth::TimelineSnapshot::buildFrom(p.doc);
    synth::TransportService transport;
    transport.prepare(kRate, block);
    TimelineMidiSourceModule trackIn;
    trackIn.setPlayHead(&transport);
    trackIn.prepareToPlay(kRate, block);
    trackIn.setNodeUuid(kUuid);
    transport.setBpm(song.bpm);
    transport.setLoop(0.0, p.get().lengthBeats, song.loop);
    transport.play();
    Hits hits;
    const auto end = (juce::int64)(song.bars * 4.0 * 60.0 / song.bpm * kRate);
    for (juce::int64 position = 0; position < end;) {
        const int n = (int)std::min<juce::int64>(block, end - position);
        transport.tick(n);
        transport.setCurrentTimelineSnapshot(snapshot.get());
        juce::AudioBuffer<float> buffer(1, n);
        buffer.clear();
        juce::MidiBuffer midi;
        trackIn.processBlock(buffer, midi);
        for (const auto meta : midi) {
            const auto message = meta.getMessage();
            hits.push_back({position + meta.samplePosition, message.getNoteNumber(),
                            message.isNoteOn() ? (int)message.getVelocity() : 0});
        }
        position += n;
    }
    return sorted(hits);
}

Hits playPattern(const PatternDoc& p, const Song& song, int block) {
    Rig rig(block);
    EXPECT_TRUE(rig.seq.setPatternClip(0, p.get()));
    rig.follow();
    rig.transport.setBpm(song.bpm);
    rig.transport.setLoop(0.0, p.get().lengthBeats, song.loop);
    rig.transport.play();
    const auto end = (juce::int64)(song.bars * 4.0 * 60.0 / song.bpm * kRate);
    rig.renderTo(end);
    return sorted(rig.hits);
}

void expectSame(PatternDoc& p, const Song& song = {}) {
    for (const int block : {441, 480, 512}) {
        const auto clip = playClip(p, song, block);
        ASSERT_FALSE(clip.empty());
        EXPECT_EQ(playPattern(p, song, block), clip) << "block " << block << ", " << song.bpm << " bpm";
    }
}

/** Hats on every sixteenth and a kick: something for each setting to act on. */
void addSixteenths(PatternDoc& p) {
    for (int i = 0; i < 16; ++i)
        p.add(i * 0.25, kHat, 70 + i);
    p.add(0.0, kKick, 120);
    p.add(2.5, kKick, 100);
}

} // namespace

TEST(DrumSequencerMatchesAClip, PlainAndSwung) {
    PatternDoc p;
    addSixteenths(p);
    expectSame(p);
    expectSame(p, {133.0});
    ASSERT_TRUE(p.doc.setClipSwing(p.clip, 0.66));
    expectSame(p);
}

TEST(DrumSequencerMatchesAClip, NudgeRollAndFlam) {
    PatternDoc p;
    addSixteenths(p);
    ASSERT_TRUE(p.doc.setNoteNudge(p.add(1.0, kSnare), -0.3));
    ASSERT_TRUE(p.doc.setNoteRepeat(p.add(3.0, kSnare), 3, false));
    ASSERT_TRUE(p.doc.setNoteRepeat(p.add(3.5, kSnare), 1, true));
    ASSERT_TRUE(p.doc.setClipHumanise(p.clip, 0.5));
    expectSame(p);
}

TEST(DrumSequencerMatchesAClip, ChanceAndConditionsRollTheSamePassByPass) {
    PatternDoc p;
    for (int i = 0; i < 16; ++i)
        ASSERT_TRUE(p.doc.setNoteChance(p.add(i * 0.25, kHat), 50));
    ASSERT_TRUE(p.doc.setNoteCondition(p.add(1.0, kSnare), 2, 3));
    expectSame(p, {120.0, true, 8});
}

TEST(DrumSequencerMatchesAClip, TripletGrid) {
    PatternDoc p;
    ASSERT_TRUE(p.doc.setClipDrumStep(p.clip, {synth::NoteKind::triplet, 16}));
    for (int i = 0; i < 24; ++i)
        p.add(i / 6.0, kHat);
    ASSERT_TRUE(p.doc.setClipSwing(p.clip, 0.6));
    expectSame(p);
}

TEST(DrumSequencerMatchesAClip, PerDrumLengthAndSwing) {
    PatternDoc p;
    addSixteenths(p);
    p.add(0.5, kSnare);
    ASSERT_TRUE(p.doc.setClipRowLength(p.clip, kSnare, 6));
    ASSERT_TRUE(p.doc.setClipRowLength(p.clip, kHat, 5));
    ASSERT_TRUE(p.doc.setClipRowSwing(p.clip, kHat, 0.7));
    expectSame(p);
}

TEST(DrumSequencerMatchesAClip, MutedAndSoloedDrums) {
    PatternDoc p;
    addSixteenths(p);
    p.add(1.0, kSnare);
    ASSERT_TRUE(p.doc.setClipPitchMuted(p.clip, kHat, true));
    expectSame(p);
    ASSERT_TRUE(p.doc.setClipPitchMuted(p.clip, kHat, false));
    ASSERT_TRUE(p.doc.setClipPitchSoloed(p.clip, kSnare, true));
    expectSame(p);
}

TEST(DrumSequencerMatchesAClip, ChangingTheGridOnScreenNeverChangesTheSound) {
    PatternDoc p;
    addSixteenths(p);
    ASSERT_TRUE(p.doc.setClipSwing(p.clip, 0.62));
    const auto play = [](const synth::Clip& clip, float swing, float density) {
        Rig rig;
        EXPECT_TRUE(rig.seq.setPatternClip(0, clip));
        rig.set(ids::kSwing, swing);
        rig.set(ids::kDensity, density);
        rig.renderTo(kBar);
        return sorted(rig.hits);
    };
    auto finer = p.get(), triplets = p.get();
    finer.stepsPerBar = 64;
    triplets.drumStep = {synth::NoteKind::triplet, 8};
    for (const auto& [swing, density] : {std::pair(0.0f, 0.5f), std::pair(0.5f, 0.9f)}) {
        const auto drawn = play(p.get(), swing, density);
        EXPECT_EQ(play(finer, swing, density), drawn);
        EXPECT_EQ(play(triplets, swing, density), drawn);
    }
}

namespace {

/** Drum Sequencer into a Drum Kit into the output, inside the real engine. */
struct KitSong {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;

    explicit KitSong(int block) {
        engine.initialise();
        const auto patch = juce::JSON::parse(R"({
            "nodes": [
                {"id": 1, "type": "Drum Sequencer", "params": {"run": true, "syncToTransport": true}},
                {"id": 2, "type": "Drum Kit"},
                {"id": 3, "type": "Audio Output"}],
            "connections": [
                {"src": 1, "srcPort": -1, "dst": 2, "dstPort": -1},
                {"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0},
                {"src": 2, "srcPort": 1, "dst": 3, "dstPort": 1}]})");
        EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
        PatternDoc p;
        for (const double beat : {0.0, 1.0, 2.5})
            p.add(beat, kKick, 120);
        for (auto* node : engine.getGraph().getNodes())
            if (auto* seq = dynamic_cast<synth::DrumSequencerModule*>(node->getProcessor()))
                EXPECT_TRUE(seq->setPatternClip(0, p.get()));
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kRate, block, 2);
    }
    ~KitSong() {
        engine.releaseFromHost();
        engine.shutdown();
    }
};

/** Where the kick starts after a quiet stretch. */
std::vector<int> onsets(const juce::AudioBuffer<float>& audio) {
    std::vector<int> out;
    for (const double beat : {0.0, 1.0, 2.5, 4.0}) {
        const int from = (int)(beat * kBeat);
        const float before = from > 100 ? audio.getMagnitude(0, from - 100, 100) : 0.0f;
        for (int i = std::max(0, from - 2); i < std::min(audio.getNumSamples(), from + 2000); ++i)
            if (std::abs(audio.getSample(0, i)) > before + 0.02f) {
                out.push_back(i);
                break;
            }
    }
    return out;
}

} // namespace

TEST(DrumSequencerInTheEngine, LiveBlocksAndABounceHearTheSameHits) {
    const auto live = [](int block) {
        KitSong song(block);
        song.driver->getTransport().play();
        return song.driver->renderToBeat(5.0);
    };
    const auto at512 = live(512);
    const auto expected = onsets(at512);
    ASSERT_EQ(expected.size(), 4u) << "every kick must be heard";
    for (const int block : {441, 256}) {
        const auto other = onsets(live(block));
        ASSERT_EQ(other.size(), expected.size());
        for (std::size_t i = 0; i < other.size(); ++i)
            EXPECT_NEAR(other[i], expected[i], 2) << "block " << block;
    }

    const auto file = synth::test::uniqueTempFile("drum-sequencer-bounce.wav");
    {
        KitSong song(512);
        synth::BounceOptions options;
        options.endBeat = 5.0;
        options.sampleRate = kRate;
        options.bitDepth = 32;
        const auto result = synth::BounceExporter::bounce(song.engine, file, options);
        ASSERT_TRUE(result.ok) << result.message;
    }
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(file.createInputStream().release(), true));
    ASSERT_NE(reader, nullptr);
    juce::AudioBuffer<float> bounced(2, (int)reader->lengthInSamples);
    reader->read(&bounced, 0, bounced.getNumSamples(), 0, true, true);
    reader.reset();
    file.deleteFile();
    EXPECT_EQ(onsets(bounced), expected);
}
