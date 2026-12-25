// A few seconds of a real solo singing voice and the notes a person heard in them: the one real recording the
// hum-to-melody rules are held to. Audio and labels come from the vocadito dataset (CC BY 4.0); the credit and what was
// changed are in Tests/fixtures/real-voice/CREDIT.md.
#pragma once

#include "TestPaths.h"

#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <memory>
#include <vector>

namespace realvoice {

struct LabelledNote {
    double startSec; // from the first sample of the clip
    double lengthSec;
    int pitch;
};

// Two annotators labelled the recording separately; over this stretch they agree on every pitch and start.
inline const std::vector<LabelledNote>& labels() {
    static const std::vector<LabelledNote> notes{
        {0.150, 0.354, 58}, {0.748, 0.470, 58}, {1.230, 0.209, 57}, {1.729, 0.430, 57},
        {2.240, 0.453, 55}, {2.716, 0.261, 55}, {3.204, 0.412, 53},
    };
    return notes;
}

inline void readPhrase(std::vector<float>& mono, double& sampleRate) {
    const juce::File file(juce::String(TESTS_ROOT_DIR) + "/fixtures/real-voice/vocadito-32-phrase.wav");
    juce::WavAudioFormat format;
    const std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(file.createInputStream().release(), true));
    ASSERT_NE(reader, nullptr) << file.getFullPathName();
    ASSERT_EQ((int)reader->numChannels, 1);
    sampleRate = reader->sampleRate;
    juce::AudioBuffer<float> buffer(1, (int)reader->lengthInSamples);
    ASSERT_TRUE(reader->read(&buffer, 0, buffer.getNumSamples(), 0, true, false));
    mono.assign(buffer.getReadPointer(0), buffer.getReadPointer(0) + buffer.getNumSamples());
}

} // namespace realvoice
