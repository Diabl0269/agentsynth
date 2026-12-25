// RealVoiceMelodyTests.cpp -- Convert to melody on a real singing voice (RealVoicePhrase.h). Generated hums are
// steady and clean; a person's voice scoops, breathes and repeats a note, so these notes are the ones that count.
#include "RealVoicePhrase.h"
#include "Timeline/Melody/HumToMelody.h"

using namespace synth::melody;

TEST(RealVoiceMelodyTests, ConvertToMelodyGivesTheHandLabelledNotes) {
    std::vector<float> audio;
    double sampleRate = 0.0;
    ASSERT_NO_FATAL_FAILURE(realvoice::readPhrase(audio, sampleRate));

    MelodyOptions options;
    options.secondsPerBeat = 0.5;
    options.lengthBeats = (double)audio.size() / sampleRate / options.secondsPerBeat;
    const auto notes = humToMelody(audio.data(), (int)audio.size(), sampleRate, options);

    std::vector<int> pitches, expected;
    for (const auto& note : notes)
        pitches.push_back(note.pitch);
    for (const auto& label : realvoice::labels())
        expected.push_back(label.pitch);
    ASSERT_EQ(pitches, expected);
    for (std::size_t i = 0; i < notes.size(); ++i)
        EXPECT_NEAR(notes[i].startBeat * options.secondsPerBeat, realvoice::labels()[i].startSec, 0.1) << "note " << i;
}
