// TrackInVoiceTests.cpp -- the voice half of a Track In node: notes merged at their sample positions, and exactly one
// note-off owed for the note it started, whichever way the voice ends.
#include "Timeline/TrackInVoice.h"
#include <gtest/gtest.h>
#include <vector>

namespace {

struct Out {
    int sample;
    bool on;
    int pitch;
};

std::vector<Out> read(const juce::MidiBuffer& midi) {
    std::vector<Out> out;
    for (const auto meta : midi) {
        const auto message = meta.getMessage();
        out.push_back({meta.samplePosition, message.isNoteOn(), message.getNoteNumber()});
    }
    return out;
}

synth::VoiceNoteTable::Entry entryWith(std::initializer_list<synth::VoiceNoteTable::Event> events, int sounding) {
    synth::VoiceNoteTable::Entry entry;
    entry.sounding = sounding;
    for (const auto& event : events)
        entry.events[(std::size_t)entry.count++] = event;
    return entry;
}

} // namespace

TEST(TrackInVoiceTest, MergesNotesAtTheirOffsetsAndKeepsTheOneHeld) {
    synth::TrackInVoice voice;
    juce::MidiBuffer midi;
    const auto first = entryWith({{100, true, 60, 90}}, 60);
    voice.apply(&first, true, 512, midi);
    auto out = read(midi);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_TRUE(out[0].on);
    EXPECT_EQ(out[0].sample, 100);
    EXPECT_TRUE(voice.isHeld());

    midi.clear();
    const auto change = entryWith({{10, false, 60, 0}, {10, true, 62, 80}}, 62);
    voice.apply(&change, true, 512, midi);
    out = read(midi);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_FALSE(out[0].on);
    EXPECT_EQ(out[0].pitch, 60);
    EXPECT_TRUE(out[1].on);
    EXPECT_EQ(out[1].pitch, 62);
}

TEST(TrackInVoiceTest, NotPlayingReleasesExactlyOnce) {
    synth::TrackInVoice voice;
    juce::MidiBuffer midi;
    const auto on = entryWith({{0, true, 64, 90}}, 64);
    voice.apply(&on, true, 512, midi);
    midi.clear();
    voice.apply(&on, false, 512, midi); // bypassed, muted or the track lost
    EXPECT_EQ(read(midi).size(), 1u);
    EXPECT_FALSE(voice.isHeld());
    midi.clear();
    voice.apply(nullptr, false, 512, midi);
    voice.apply(nullptr, true, 512, midi);
    EXPECT_TRUE(read(midi).empty()) << "nothing owed twice";
}

TEST(TrackInVoiceTest, ANoteTheTableNoLongerHoldsIsReleasedAndAStrayOffIsDropped) {
    synth::TrackInVoice voice;
    juce::MidiBuffer midi;
    const auto held = entryWith({{0, true, 64, 90}}, 64);
    voice.apply(&held, true, 512, midi);
    midi.clear();
    voice.apply(nullptr, true, 512, midi); // the monitor was reset: no entry
    auto out = read(midi);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_FALSE(out[0].on);

    midi.clear();
    const auto stray = entryWith({{5, false, 70, 0}}, -1);
    voice.apply(&stray, true, 512, midi);
    EXPECT_TRUE(read(midi).empty()) << "an off for a note never played here is not forwarded";
}
