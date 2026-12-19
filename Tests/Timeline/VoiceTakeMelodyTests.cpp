// VoiceTakeMelodyTests.cpp -- a voice track's recorded clip uses Convert to MIDI's note rules: the same function turns
// pitch frames into notes (framesToMelody), the streaming tracker gives it the frames of the whole take, the clip lands
// as early as an audio take does, and MidiRecorder takes a voice target's notes from the voice take source.
#include "AppUndoManager.h"
#include "HumSynth.h"
#include "Timeline/Melody/HumToMelody.h"
#include "Timeline/Melody/VoiceTakeMelody.h"
#include "Timeline/MidiRecorder.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TransportService.h"
#include <cmath>
#include <gtest/gtest.h>
#include <random>

using namespace synth::melody;
using synth::MidiRecorder;

namespace {

constexpr double kSpb = 0.5;

humsynth::Spec glideSpec(double sampleRate) {
    humsynth::Spec spec;
    spec.notes = {60, 62, 64, 65, 67, 65, 64, 62};
    spec.noteSec = 0.35;
    spec.vibCents = 30.0;
    spec.sampleRate = sampleRate;
    return spec;
}

MelodyOptions asSung(const std::vector<float>& audio, double rate) {
    MelodyOptions options;
    options.secondsPerBeat = kSpb;
    options.lengthBeats = (double)audio.size() / rate / kSpb;
    return options;
}

// The streaming tracker, fed random block sizes, then the shared note rules.
std::vector<PitchFrame> streamedFrames(const std::vector<float>& audio, double rate, unsigned seed) {
    PitchTracker tracker;
    tracker.reset(rate);
    std::vector<PitchFrame> frames;
    std::mt19937 rng(seed);
    std::size_t at = 0;
    while (at < audio.size()) {
        const auto block = std::min<std::size_t>(1 + rng() % 1500, audio.size() - at);
        tracker.push(audio.data() + at, (int)block, frames);
        at += block;
    }
    return frames;
}

} // namespace

TEST(VoiceTakeMelodyTest, FramesToMelodyOverStreamedFramesEqualsHumToMelodyOverTheWholeBuffer) {
    for (double rate : {22050.0, 48000.0}) {
        SCOPED_TRACE(rate);
        const auto audio = humsynth::render(glideSpec(rate));
        const auto options = asSung(audio, rate);
        const auto whole = humToMelody(audio.data(), (int)audio.size(), rate, options);
        const auto streamed = framesToMelody(streamedFrames(audio, rate, 7), options);
        ASSERT_FALSE(whole.empty());
        ASSERT_EQ(streamed.size(), whole.size());
        for (std::size_t i = 0; i < whole.size(); ++i) {
            EXPECT_EQ(streamed[i].pitch, whole[i].pitch) << i;
            EXPECT_DOUBLE_EQ(streamed[i].startBeat, whole[i].startBeat) << i;
            EXPECT_DOUBLE_EQ(streamed[i].lengthBeats, whole[i].lengthBeats) << i;
        }
    }
}

TEST(VoiceTakeMelodyTest, TheTakeLandsAsEarlyAsAnAudioTakeDoesAndStartsOnTheTimeline) {
    const double rate = 48000.0;
    const auto audio = humsynth::render(glideSpec(rate));
    const auto frames = streamedFrames(audio, rate, 3);
    VoiceTakeRules rules;
    rules.secondsPerBeat = kSpb;
    rules.startBeat = 8.0;
    const auto plain = voiceTakeMelody(frames, rules);
    ASSERT_FALSE(plain.empty());
    EXPECT_EQ(plain.size(), humToMelody(audio.data(), (int)audio.size(), rate, asSung(audio, rate)).size());

    rules.latencySeconds = 0.2; // 0.4 beat at 120 bpm
    const auto early = voiceTakeMelody(frames, rules);
    ASSERT_EQ(early.size(), plain.size());
    for (std::size_t i = 0; i < plain.size(); ++i) {
        EXPECT_EQ(early[i].pitch, plain[i].pitch);
        EXPECT_NEAR(early[i].startBeat, plain[i].startBeat - 0.4, 1.0e-9) << i;
    }
}

TEST(VoiceTakeMelodyTest, SnappedNotesLieOnTheTimelinesGridWhateverTheTakeStartedAt) {
    const double rate = 48000.0;
    const auto audio = humsynth::render(glideSpec(rate));
    VoiceTakeRules rules;
    rules.snap = true;
    rules.secondsPerBeat = kSpb;
    rules.startBeat = 3.37;
    rules.latencySeconds = 0.05;
    rules.gridBeats = 0.25;
    const auto notes = voiceTakeMelody(streamedFrames(audio, rate, 5), rules);
    ASSERT_FALSE(notes.empty());
    // A note whose snapped start would fall before the take's first sample starts there instead.
    const double playedStart = rules.startBeat - rules.latencySeconds / rules.secondsPerBeat;
    for (const auto& note : notes)
        if (note.startBeat > playedStart + 1.0e-9)
            EXPECT_NEAR(note.startBeat / 0.25, std::round(note.startBeat / 0.25), 1.0e-9);
}

TEST(VoiceTakeMelodyTest, SnapWithNoSongKeyDetectsOneFromTheNotesLikeConvert) {
    const double rate = 48000.0;
    const auto audio = humsynth::render(glideSpec(rate));
    VoiceTakeRules rules;
    rules.snap = true;
    rules.secondsPerBeat = kSpb;
    synth::MusicalScale used;
    const auto notes = voiceTakeMelody(streamedFrames(audio, rate, 5), rules, &used);
    ASSERT_FALSE(notes.empty());
    for (const auto& note : notes)
        EXPECT_TRUE(used.contains(note.pitch));
}

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;

struct Harness {
    synth::TransportService transport;
    MidiRecorder recorder;
    synth::TimelineDoc doc;
    AppUndoManager undo;
    synth::TrackId track;

    Harness() {
        track = doc.addTrack(synth::TrackKind::Midi, "Voice");
        transport.prepare(kRate, kBlock);
        transport.play();
        transport.tick(kBlock);
    }
    // One live-lane note, on in one block and off in the next, on `source` (and the merged stream).
    void liveNote(int source, int pitch) {
        juce::MidiBuffer on, off;
        on.addEvent(juce::MidiMessage::noteOn(1, pitch, (juce::uint8)100), 10);
        off.addEvent(juce::MidiMessage::noteOff(1, pitch), 20);
        synth::MidiInputSources::Event onEvent, offEvent;
        onEvent.source = offEvent.source = source;
        onEvent.samplePosition = 10;
        offEvent.samplePosition = 20;
        onEvent.bytes[0] = 0x90;
        onEvent.bytes[1] = offEvent.bytes[1] = (std::uint8_t)pitch;
        onEvent.bytes[2] = 100;
        offEvent.bytes[0] = 0x80;
        offEvent.bytes[2] = 0;
        const auto& first = transport.tick(kBlock);
        recorder.captureBlock(on, first, {&onEvent, 1, 0, kBlock});
        const auto& second = transport.tick(kBlock);
        recorder.captureBlock(off, second, {&offEvent, 1, 0, kBlock});
    }
    std::vector<int> pitches() const {
        std::vector<int> result;
        for (const auto& clip : doc.getTrack(track)->clips)
            for (const auto& note : clip.notes)
                result.push_back(note.pitch);
        return result;
    }
};

} // namespace

TEST(MidiRecorderVoiceTakeTest, AVoiceTargetTakesItsNotesFromTheVoiceTakeSourceNotTheLiveLane) {
    Harness h;
    h.recorder.setVoiceTakeSource([](synth::TrackId, std::vector<MidiRecorder::VoiceTakeNote>& out) {
        out.push_back({4.0, 1.0, 62, 90});
        out.push_back({5.0, 0.5, 64, 80});
        return true;
    });
    h.recorder.startRecording({{h.track, 3, 0, true}}, 0.0);
    h.liveNote(3, 60);
    ASSERT_TRUE(h.recorder.stopAndCommit(h.doc, h.undo));
    EXPECT_EQ(h.pitches(), (std::vector<int>{62, 64}));
}

TEST(MidiRecorderVoiceTakeTest, ATakeWithNoLiveNotesStillCommitsWhatTheSourceHolds) {
    Harness h;
    h.recorder.setVoiceTakeSource([](synth::TrackId, std::vector<MidiRecorder::VoiceTakeNote>& out) {
        out.push_back({1.0, 1.0, 55, 100});
        return true;
    });
    h.recorder.startRecording({{h.track, 3, 0, true}}, 0.0);
    ASSERT_TRUE(h.recorder.stopAndCommit(h.doc, h.undo));
    EXPECT_EQ(h.pitches(), (std::vector<int>{55}));
}

TEST(MidiRecorderVoiceTakeTest, NotesBeforeThePunchInAreDroppedLikeAKeyboardsPreRoll) {
    Harness h;
    h.recorder.setVoiceTakeSource([](synth::TrackId, std::vector<MidiRecorder::VoiceTakeNote>& out) {
        out.push_back({3.9, 0.5, 50, 100});
        out.push_back({4.0, 0.5, 52, 100});
        return true;
    });
    h.recorder.startRecording({{h.track, 3, 0, true}}, 4.0);
    ASSERT_TRUE(h.recorder.stopAndCommit(h.doc, h.undo));
    EXPECT_EQ(h.pitches(), (std::vector<int>{52}));
}

TEST(MidiRecorderVoiceTakeTest, ASourceWithNothingFallsBackToTheLiveLane) {
    Harness h;
    h.recorder.setVoiceTakeSource([](synth::TrackId, std::vector<MidiRecorder::VoiceTakeNote>&) { return false; });
    h.recorder.startRecording({{h.track, 3, 0, true}}, 0.0);
    h.liveNote(3, 60);
    ASSERT_TRUE(h.recorder.stopAndCommit(h.doc, h.undo));
    EXPECT_EQ(h.pitches(), (std::vector<int>{60}));
}

TEST(MidiRecorderVoiceTakeTest, AKeyboardTargetNeverAsksTheVoiceTakeSource) {
    Harness h;
    bool asked = false;
    h.recorder.setVoiceTakeSource([&asked](synth::TrackId, std::vector<MidiRecorder::VoiceTakeNote>& out) {
        asked = true;
        out.push_back({1.0, 1.0, 99, 100});
        return true;
    });
    h.recorder.startRecording({{h.track, 3, 0, false}}, 0.0);
    h.liveNote(3, 60);
    ASSERT_TRUE(h.recorder.stopAndCommit(h.doc, h.undo));
    EXPECT_FALSE(asked);
    EXPECT_EQ(h.pitches(), (std::vector<int>{60}));
}
