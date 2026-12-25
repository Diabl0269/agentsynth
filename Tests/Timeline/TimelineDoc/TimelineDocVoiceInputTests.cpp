// TimelineDoc voice input tests: a MIDI track with a Device audio input follows a voice. The setter rules, the
// snap-to-key flag (undo, duplication, round trip, validator) and what recording treats as "every input".

#include "AppUndoManager.h"
#include "Timeline/TimelineValidator.h"
#include "TimelineDocTestHelpers.h"

namespace {

synth::AudioInputChoice deviceInput(int firstChannel = 0) {
    synth::AudioInputChoice choice;
    choice.kind = synth::AudioInputChoice::Kind::Device;
    choice.firstChannel = firstChannel;
    choice.numChannels = 1;
    choice.deviceName = "Scarlett";
    return choice;
}

} // namespace

TEST_F(TimelineDocTest, AMidiTrackTakesADeviceInputAsItsVoiceAndNothingElse) {
    const auto midi = doc.addTrack(TrackKind::Midi, "Hum");
    EXPECT_FALSE(doc.getTrack(midi)->hasVoiceInput());
    EXPECT_TRUE(doc.setTrackAudioInput(midi, deviceInput(1)));
    EXPECT_TRUE(doc.getTrack(midi)->hasVoiceInput());

    synth::AudioInputChoice mix;
    mix.kind = synth::AudioInputChoice::Kind::WholeMix;
    EXPECT_FALSE(doc.setTrackAudioInput(midi, mix)) << "a mix is not a voice";
    EXPECT_TRUE(doc.getTrack(midi)->hasVoiceInput()) << "a refusal changes nothing";
    EXPECT_TRUE(doc.setTrackAudioInput(midi, synth::AudioInputChoice{}));
    EXPECT_FALSE(doc.getTrack(midi)->hasVoiceInput());

    const auto audio = doc.addTrack(TrackKind::Audio, "Vox");
    EXPECT_FALSE(doc.getTrack(audio)->hasVoiceInput()) << "an audio track records its input, it has no voice notes";
}

TEST_F(TimelineDocTest, VoiceSnapIsAMidiTrackSettingWithOneUndoStep) {
    AppUndoManager undo;
    const auto midi = doc.addTrack(TrackKind::Midi, "Hum");
    const auto audio = doc.addTrack(TrackKind::Audio, "Vox");
    EXPECT_FALSE(doc.getTrack(midi)->voiceSnapToKey);
    EXPECT_FALSE(doc.setTrackVoiceSnap(audio, true));
    EXPECT_FALSE(doc.setTrackVoiceSnap(synth::TrackId{999}, true));

    const auto before = doc.getRevision();
    EXPECT_TRUE(doc.setTrackVoiceSnap(midi, false));
    EXPECT_EQ(doc.getRevision(), before) << "no change, no notification";

    ASSERT_TRUE(undo.recordTimelineChange(doc, [&] { doc.setTrackVoiceSnap(midi, true); }));
    EXPECT_TRUE(doc.getTrack(midi)->voiceSnapToKey);
    ASSERT_TRUE(undo.undo());
    EXPECT_FALSE(doc.getTrack(midi)->voiceSnapToKey);
}

TEST_F(TimelineDocTest, VoiceInputAndSnapSurviveDuplicationAndTheRoundTrip) {
    const auto midi = doc.addTrack(TrackKind::Midi, "Hum");
    ASSERT_TRUE(doc.setTrackAudioInput(midi, deviceInput(2)));
    ASSERT_TRUE(doc.setTrackMonitorMode(midi, synth::MonitorMode::On));
    ASSERT_TRUE(doc.setTrackVoiceSnap(midi, true));
    const auto plain = doc.addTrack(TrackKind::Midi, "Keys");

    const auto copy = doc.duplicateTrack(midi, "Hum 2", 0xff00ff00, {});
    ASSERT_TRUE(copy.isValid());
    EXPECT_TRUE(doc.getTrack(copy)->voiceSnapToKey);
    EXPECT_EQ(doc.getTrack(copy)->audioInput, doc.getTrack(midi)->audioInput);

    const auto text = juce::JSON::toString(doc.toVar());
    EXPECT_EQ(text.indexOfWholeWord("voiceSnap") >= 0, true) << text;
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(text)));
    EXPECT_TRUE(loaded.getTrack(midi)->hasVoiceInput());
    EXPECT_TRUE(loaded.getTrack(midi)->voiceSnapToKey);
    EXPECT_EQ(loaded.getTrack(midi)->monitorMode, synth::MonitorMode::On);
    EXPECT_FALSE(loaded.getTrack(plain)->voiceSnapToKey);
    EXPECT_EQ(dump(loaded), dump(doc));

    ASSERT_TRUE(doc.setTrackVoiceSnap(midi, false));
    ASSERT_TRUE(doc.setTrackVoiceSnap(copy, false));
    ASSERT_TRUE(doc.setTrackVoiceSnap(copy, false));
    EXPECT_FALSE(juce::JSON::toString(doc.toVar()).contains("\"voiceSnap\": true")) << "the default is left out";
}

TEST_F(TimelineDocTest, FromVarAcceptsVoiceKeysAndRejectsABadOne) {
    const juce::String good = R"({"version":1,"tracks":[{"id":1,"kind":0,"voiceSnap":true,
        "audioInput":{"kind":"device","channel":1,"channels":1,"device":"X"},"monitor":"on"}]})";
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(good)));
    EXPECT_TRUE(loaded.getTracks().front().hasVoiceInput());
    EXPECT_TRUE(loaded.getTracks().front().voiceSnapToKey);

    for (const juce::String bad : {R"("yes")", R"(1)"}) {
        TimelineDoc other;
        EXPECT_FALSE(
            other.fromVar(juce::JSON::parse(R"({"version":1,"tracks":[{"id":1,"kind":0,"voiceSnap":)" + bad + "}]}")))
            << bad;
    }
    TimelineDoc mix;
    EXPECT_FALSE(
        mix.fromVar(juce::JSON::parse(R"({"version":1,"tracks":[{"id":1,"kind":0,"audioInput":{"kind":"mix"}}]})")))
        << "a MIDI track's only audio input is a device's";
}

TEST_F(TimelineDocTest, AVoiceTrackRecordsItsVoiceNotEveryMidiInput) {
    const auto midi = doc.addTrack(TrackKind::Midi, "Hum");
    EXPECT_TRUE(doc.getTrack(midi)->recordsEveryMidiInput());
    ASSERT_TRUE(doc.setTrackAudioInput(midi, deviceInput()));
    EXPECT_FALSE(doc.getTrack(midi)->recordsEveryMidiInput());
}
