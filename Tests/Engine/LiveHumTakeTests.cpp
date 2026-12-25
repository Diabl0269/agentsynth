// A voice track's recorded take through a real Hosted engine: the live monitor keeps the take's pitch frames, the
// recorder turns them into the clip with Convert to MIDI's note rules, so the clip holds the notes Convert to MIDI
// finds in the same audio. LiveHumMonitorTests.cpp covers what is heard live.
//
// AGENTSYNTH_REAL_VOICE_TAKE (a WAV path, never committed) adds a guard on a real sung take; it skips when unset.

#include "../Timeline/HumSynth.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/LiveHumMonitor.h"
#include "Timeline/Melody/HumToMelody.h"
#include "Timeline/Melody/VoiceTakeMelody.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>
#include <iomanip>
#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
#include <set>
#include <sstream>
#include <vector>

namespace {

constexpr int kBlock = 512;
constexpr double kSpb = 0.5; // 120 bpm
constexpr const char* kTrackInUuid = "c1180000-0000-0000-0000-0000000000b1";

juce::String patchJson() {
    return juce::String(R"({
        "nodes": [
            {"id": 1, "type": "Track In",     "uuid": ")") +
           kTrackInUuid + R"("},
            {"id": 2, "type": "Poly MIDI",    "uuid": "c1180000-0000-0000-0000-0000000000b2"},
            {"id": 3, "type": "Audio Output", "uuid": "c1180000-0000-0000-0000-0000000000b3"}
        ],
        "connections": [
            {"src": 1, "srcPort": -1, "dst": 2, "dstPort": -1},
            {"src": 2, "srcPort": 8,  "dst": 3, "dstPort": 0}
        ]
    })";
}

struct Note {
    int pitch;
    double startSec; // from the first sample of the audio
    double lengthSec;
};

// The voice track, the monitor and the recorder wired as the app wires them (MainComponentConvertToMelody::
// voiceTakeSource is the same rules; this stands in for it without a window).
struct TakeRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    synth::TimelineDoc doc;
    synth::TrackId track;
    synth::MidiRecorder recorder;
    double rate;
    bool ready = false;
    double takeStartBeat = -1.0;
    int latencySamples = 0;

    TakeRig(double sampleRate, synth::MonitorMode mode)
        : rate(sampleRate) {
        engine.initialise();
        if (!synth::AIStateMapper::applyJSONToGraph(juce::JSON::parse(patchJson()), engine.getGraph(), true, true))
            return;
        engine.prepareForHost(rate, kBlock, 1, 2);
        track = doc.addTrack(synth::TrackKind::Midi, "Voice");
        synth::AudioInputChoice choice;
        choice.kind = synth::AudioInputChoice::Kind::Device;
        choice.firstChannel = 0;
        choice.numChannels = 1;
        ready = doc.setTrackBinding(track, kTrackInUuid) && doc.setTrackAudioInput(track, choice) &&
                doc.setTrackMonitorMode(track, mode);
        engine.publishTimeline(doc);
    }
    ~TakeRig() {
        engine.setMidiCaptureSink(nullptr);
        engine.releaseFromHost();
        engine.shutdown();
    }

    void block(const float* audio, int count) {
        juce::AudioBuffer<float> buffer(2, kBlock);
        buffer.clear();
        for (int i = 0; i < count; ++i)
            buffer.setSample(0, i, audio[i]);
        juce::MidiBuffer midi;
        engine.processHostBlock(buffer, midi);
    }
    void silence(int blocks) {
        const std::vector<float> zeros((std::size_t)kBlock, 0.0f);
        for (int b = 0; b < blocks; ++b)
            block(zeros.data(), kBlock);
    }

    // Plays and engages recording while the track is still disarmed, arms it, and runs `audio` (then a silent tail) in
    // host blocks; returns once the take is committed.
    bool recordTake(const std::vector<float>& audio, bool snap = false) {
        engine.setMidiCaptureSink(&recorder);
        engine.getTransport().play();
        engine.setRecordingEngaged(true);
        silence(4);
        EXPECT_TRUE(doc.setTrackArmed(track, true));
        doc.setTrackVoiceSnap(track, snap);
        engine.publishTimeline(doc);
        const int lane = engine.getMidiInputSources().sourceFor(synth::voiceLaneName(track));
        recorder.setVoiceTakeSource([this](synth::TrackId id, std::vector<synth::MidiRecorder::VoiceTakeNote>& out) {
            synth::LiveHumMonitor::TakeFrames take;
            if (!engine.getLiveHumMonitor().claimTakeFrames(id, take))
                return false;
            synth::melody::VoiceTakeRules rules;
            rules.snap = doc.getTrack(id)->voiceSnapToKey;
            rules.secondsPerBeat = take.secondsPerBeat;
            rules.startBeat = take.startBeat;
            takeStartBeat = take.startBeat;
            for (const auto& note : synth::melody::voiceTakeMelody(std::move(take.frames), rules))
                out.push_back({note.startBeat, note.lengthBeats, note.pitch, note.velocity});
            return true;
        });
        const double punch = engine.getTransport().getPositionSnapshot().ppq;
        engine.getLiveHumMonitor().setTakeAnchor(punch, latencySamples);
        recorder.startRecording({{track, lane, 0, true}}, punch);
        for (std::size_t at = 0; at < audio.size(); at += kBlock)
            block(audio.data() + at, (int)std::min<std::size_t>(kBlock, audio.size() - at));
        silence(8);
        AppUndoManager undo;
        return recorder.stopAndCommit(doc, undo);
    }

    // The clip's notes as seconds from the first sample of the audio (the take's first block).
    std::vector<Note> clipNotes() const {
        std::vector<Note> notes;
        const auto* t = doc.getTrack(track);
        if (t == nullptr)
            return notes;
        for (const auto& clip : t->clips)
            for (const auto& n : clip.notes)
                notes.push_back({n.pitch, (clip.startBeat + n.startBeat - takeStartBeat) * kSpb, n.lengthBeats * kSpb});
        std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.startSec < b.startSec; });
        return notes;
    }
};

std::vector<Note> convertNotes(const std::vector<float>& audio, double rate) {
    synth::melody::MelodyOptions options;
    options.secondsPerBeat = kSpb;
    options.lengthBeats = (double)audio.size() / rate / kSpb;
    std::vector<Note> notes;
    for (const auto& n : synth::melody::humToMelody(audio.data(), (int)audio.size(), rate, options))
        notes.push_back({n.pitch, n.startBeat * kSpb, n.lengthBeats * kSpb});
    return notes;
}

std::string describe(const std::vector<Note>& notes) {
    std::ostringstream out;
    for (const auto& n : notes)
        out << n.pitch << "@" << std::fixed << std::setprecision(3) << n.startSec << " ";
    return out.str();
}

void expectSameNotes(const std::vector<Note>& clip, const std::vector<Note>& convert) {
    ASSERT_EQ(clip.size(), convert.size()) << "clip: " << describe(clip) << "\nconvert: " << describe(convert);
    for (std::size_t i = 0; i < clip.size(); ++i) {
        EXPECT_EQ(clip[i].pitch, convert[i].pitch) << i;
        EXPECT_NEAR(clip[i].startSec, convert[i].startSec, 0.0101) << "note " << i; // within one 10 ms frame
    }
}

// The notes Convert to MIDI finds in the recorded file from `trimFrames` in (the clip window's start, at timeline beat
// `clipStartBeat`), as seconds from the window's start, with the Notes switch as `snap`.
std::vector<Note> convertWindow(const std::vector<float>& audio, double rate, int trimFrames, double clipStartBeat,
                                bool snap) {
    const int count = (int)audio.size() - trimFrames;
    synth::melody::MelodyOptions options;
    options.secondsPerBeat = kSpb;
    options.lengthBeats = (double)count / rate / kSpb;
    options.mode = snap ? synth::melody::MelodyMode::SnapToKey : synth::melody::MelodyMode::AsSung;
    std::vector<Note> notes;
    for (const auto& n : synth::melody::clipMelody(audio.data() + trimFrames, count, rate, options, clipStartBeat))
        notes.push_back({n.pitch, n.startBeat * kSpb, n.lengthBeats * kSpb});
    return notes;
}

std::vector<float> syntheticHum(double rate) {
    humsynth::Spec spec;
    spec.notes = {57, 59, 62, 60, 64, 64};
    spec.noteSec = 0.3;
    spec.vibCents = 25.0;
    spec.scoopSec = 0.08;
    spec.sampleRate = rate;
    return humsynth::render(spec);
}

} // namespace

TEST(LiveHumTakeTest, ATakesClipHoldsTheNotesConvertToMidiFindsInTheSameAudio) {
    for (const auto mode : {synth::MonitorMode::On, synth::MonitorMode::Off}) {
        SCOPED_TRACE(mode == synth::MonitorMode::On ? "Monitor On" : "Monitor Off");
        TakeRig rig(48000.0, mode);
        ASSERT_TRUE(rig.ready);
        const auto audio = syntheticHum(48000.0);
        ASSERT_TRUE(rig.recordTake(audio));
        const auto convert = convertNotes(audio, 48000.0);
        ASSERT_GE(convert.size(), 5u);
        expectSameNotes(rig.clipNotes(), convert);
    }
}

// Regression test for FRO2882: a take recorded with a round-trip latency (and so a clip window that starts mid-hop)
// held notes a little different from Convert to MIDI on the same clip, because the live frames sat on other windows.
TEST(LiveHumTakeTest, ATakeWithLatencyHoldsExactlyTheNotesConvertFindsInItsClipWindow) {
    for (const bool snap : {false, true}) {
        SCOPED_TRACE(snap ? "Snap to key" : "Exact pitch");
        TakeRig rig(48000.0, synth::MonitorMode::Off);
        ASSERT_TRUE(rig.ready);
        rig.latencySamples = 3773; // 78.6 ms: not a whole 10 ms hop
        const auto audio = syntheticHum(48000.0);
        ASSERT_TRUE(rig.recordTake(audio, snap));
        const auto clip = rig.clipNotes();
        // The take started at the punch-in, so the clip window starts one round trip into the file.
        const auto expected = convertWindow(audio, 48000.0, rig.latencySamples, rig.takeStartBeat, snap);
        ASSERT_GE(expected.size(), 5u);
        expectSameNotes(clip, expected);
    }
}

TEST(LiveHumTakeTest, ASecondTakeStartsFreshAndTheFirstTakesFramesAreNotReused) {
    TakeRig rig(48000.0, synth::MonitorMode::On);
    ASSERT_TRUE(rig.ready);
    const auto audio = syntheticHum(48000.0);
    ASSERT_TRUE(rig.recordTake(audio));
    const auto first = rig.clipNotes().size();
    synth::LiveHumMonitor::TakeFrames again;
    EXPECT_FALSE(rig.engine.getLiveHumMonitor().claimTakeFrames(rig.track, again)) << "a take is handed out once";
    EXPECT_GE(first, 5u);
}

TEST(LiveHumTakeTest, TheLiveFollowerStillPlaysTheInstrumentWhileTheTakeUsesConvertsRules) {
    TakeRig rig(48000.0, synth::MonitorMode::On);
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.recordTake(syntheticHum(48000.0)));
    EXPECT_GE(rig.engine.getLiveHumMonitor().noteOnCount(rig.track), 1);
}

// ---- A real sung take ---------------------------------------------------------------------------------------------

namespace {

struct Label {
    double sec;
    double tolerance;
    std::set<int> pitches;
    bool optional;
};

// Hand-labelled from an independent YIN contour of the take. Times are seconds from the file start. Short notes
// (under 0.1 s of clear pitch) are optional; a note sung between two semitones accepts both.
const std::vector<Label>& realTakeLabels() {
    static const std::vector<Label> labels{
        {0.35, 0.06, {48}, true},      {0.50, 0.15, {49, 48}, true}, {0.98, 0.06, {50, 51}, false},
        {1.08, 0.06, {49}, false},     {1.61, 0.06, {50}, true},     {1.88, 0.06, {49}, true},
        {2.18, 0.06, {58}, false},     {2.33, 0.06, {55}, false},    {2.90, 0.06, {54, 55}, false},
        {3.05, 0.06, {53, 54}, false}, {3.59, 0.06, {56}, false},    {3.71, 0.06, {54}, false},
        {4.28, 0.06, {55}, true},      {4.76, 0.06, {52, 53}, true}, {4.88, 0.06, {48}, true},
        {5.00, 0.06, {46}, false},     {5.10, 0.06, {47}, false},
    };
    return labels;
}

bool readWav(const juce::File& file, std::vector<float>& mono, double& rate) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->numChannels == 0)
        return false;
    rate = reader->sampleRate;
    juce::AudioBuffer<float> all((int)reader->numChannels, (int)reader->lengthInSamples);
    reader->read(&all, 0, (int)reader->lengthInSamples, 0, true, true);
    mono.assign((std::size_t)all.getNumSamples(), 0.0f);
    for (int c = 0; c < all.getNumChannels(); ++c)
        for (int i = 0; i < all.getNumSamples(); ++i)
            mono[(std::size_t)i] += all.getSample(c, i) / (float)all.getNumChannels();
    return true;
}

void expectMatchesLabels(const std::vector<Note>& notes, const char* which) {
    const auto& labels = realTakeLabels();
    std::vector<bool> used(labels.size(), false);
    for (const auto& note : notes) {
        bool matched = false;
        for (std::size_t i = 0; i < labels.size() && !matched; ++i)
            if (!used[i] && std::abs(note.startSec - labels[i].sec) <= labels[i].tolerance &&
                labels[i].pitches.count(note.pitch) != 0)
                matched = used[i] = true;
        EXPECT_TRUE(matched) << which << ": an unlabelled note " << note.pitch << " at " << note.startSec;
    }
    for (std::size_t i = 0; i < labels.size(); ++i)
        if (!labels[i].optional)
            EXPECT_TRUE(used[i]) << which << ": no note near " << labels[i].sec << " s";
}

} // namespace

TEST(LiveHumTakeTest, RealVoiceTakeClipMatchesConvertAndTheHandLabels) {
    const char* path = std::getenv("AGENTSYNTH_REAL_VOICE_TAKE");
    if (path == nullptr || *path == '\0')
        GTEST_SKIP() << "set AGENTSYNTH_REAL_VOICE_TAKE to a sung take's WAV to run this";
    std::vector<float> audio;
    double rate = 0.0;
    ASSERT_TRUE(readWav(juce::File(juce::String::fromUTF8(path)), audio, rate)) << path;

    const auto convert = convertNotes(audio, rate);
    TakeRig rig(rate, synth::MonitorMode::Off);
    ASSERT_TRUE(rig.ready);
    ASSERT_TRUE(rig.recordTake(audio));
    const auto clip = rig.clipNotes();
    std::cout << "convert: " << describe(convert) << "\nclip:    " << describe(clip) << std::endl;

    expectSameNotes(clip, convert);
    expectMatchesLabels(convert, "Convert to MIDI");
    expectMatchesLabels(clip, "the recorded clip");
}
