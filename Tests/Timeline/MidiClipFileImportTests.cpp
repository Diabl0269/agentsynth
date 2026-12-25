// Bringing a user's .mid in (MidiClipFile::importFromFile): controller changes become clip curves, and a file that is
// too big, has too many tracks or notes, or is not a MIDI file at all is refused.

#include "../UniqueTempDir.h"
#include "Timeline/ControllerLanes.h"
#include "Timeline/MidiClipFile.h"
#include <gtest/gtest.h>

using synth::MidiClipFile;
using synth::TimelineDoc;
using synth::TrackKind;

namespace {

juce::MidiMessage at(juce::MidiMessage message, double tick) {
    message.setTimeStamp(tick);
    return message;
}

void writeMidi(const juce::File& file, const std::vector<juce::MidiMessageSequence>& tracks) {
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(960);
    for (const auto& track : tracks)
        midi.addTrack(track);
    file.deleteFile();
    juce::FileOutputStream out(file);
    ASSERT_TRUE(midi.writeTo(out, 1));
}

juce::MidiMessageSequence oneNote() {
    juce::MidiMessageSequence sequence;
    sequence.addEvent(at(juce::MidiMessage::noteOn(1, 60, (juce::uint8)90), 0));
    sequence.addEvent(at(juce::MidiMessage::noteOff(1, 60), 960));
    return sequence;
}

} // namespace

TEST(MidiClipFileImportTest, ControllerChangesBecomeHeldCurvesAndOnlyFromAFile) {
    juce::TemporaryFile temp(".mid");
    auto sequence = oneNote();
    sequence.addEvent(at(juce::MidiMessage::controllerEvent(1, 1, 10), 0));
    sequence.addEvent(at(juce::MidiMessage::controllerEvent(1, 1, 10), 480)); // unchanged: no new point
    sequence.addEvent(at(juce::MidiMessage::controllerEvent(1, 1, 100), 1920));
    sequence.addEvent(at(juce::MidiMessage::controllerEvent(1, 123, 0), 0)); // a channel mode message, never data
    writeMidi(temp.getFile(), {sequence});

    const auto result = MidiClipFile::importFromFile(temp.getFile());
    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_EQ(result.tracks.size(), 1u);
    ASSERT_EQ(result.tracks[0].ccLanes.size(), 1u);
    const auto& points = result.tracks[0].ccLanes[0].points;
    ASSERT_EQ(points.size(), 2u);
    EXPECT_DOUBLE_EQ(synth::evaluateCc(points, 1.5), 10.0) << "held, not ramped";
    EXPECT_DOUBLE_EQ(MidiClipFile::clipLengthBeats(result.tracks[0]), 2.0) << "the last change is inside the clip";

    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Midi, "T");
    ASSERT_TRUE(MidiClipFile::importIntoTrack(doc, track, 0.0, result));
    ASSERT_EQ(doc.getTrack(track)->clips[0].ccLanes.size(), 1u);
    EXPECT_EQ(doc.getTrack(track)->clips[0].ccLanes[0].points.size(), 2u);

    juce::FileInputStream stream(temp.getFile());
    const auto notesOnly = MidiClipFile::importFromStream(stream); // the assistant's path
    ASSERT_TRUE(notesOnly.ok);
    EXPECT_TRUE(notesOnly.tracks[0].ccLanes.empty());
}

TEST(MidiClipFileImportTest, AFileThatIsNotMidiOrIsTooLargeIsRefused) {
    juce::TemporaryFile temp(".mid");
    ASSERT_TRUE(temp.getFile().replaceWithText("not a midi file"));
    auto result = MidiClipFile::importFromFile(temp.getFile());
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("Not a readable"));

    juce::MemoryBlock big((size_t)MidiClipFile::kMaxImportFileBytes + 1, true);
    ASSERT_TRUE(temp.getFile().replaceWithData(big.getData(), big.getSize()));
    result = MidiClipFile::importFromFile(temp.getFile());
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("larger than")) << result.message;
}

TEST(MidiClipFileImportTest, TooManyTracksOrOpenNotesAreRefused) {
    juce::TemporaryFile temp(".mid");
    writeMidi(temp.getFile(), std::vector<juce::MidiMessageSequence>(MidiClipFile::kMaxImportTracks + 1, oneNote()));
    auto result = MidiClipFile::importFromFile(temp.getFile());
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.tracks.empty());

    juce::MidiMessageSequence endless; // note-ons that never end
    for (int i = 0; i <= TimelineDoc::kMaxNotesPerClip; ++i)
        endless.addEvent(at(juce::MidiMessage::noteOn(1, 60, (juce::uint8)90), i));
    writeMidi(temp.getFile(), {endless});
    result = MidiClipFile::importFromFile(temp.getFile());
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.message.contains("notes per clip"));
}
