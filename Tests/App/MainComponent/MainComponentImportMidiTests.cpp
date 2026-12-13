// Import MIDI on a real MainComponent: what an export writes comes back as the same notes, one undo step takes a whole
// import away (new tracks included), and a bad file changes nothing and says why.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentMidiImport.h"
#include "MainComponentTestFixture.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/MidiClipFile.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

class ImportMidiTest : public MainComponentTest {
protected:
    void SetUp() override {
        MainComponentTest::SetUp();
        mc = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
    }
    void TearDown() override {
        mc.reset();
        MainComponentTest::TearDown();
    }

    synth::TrackId addMidiTrack() {
        mc->getTimelinePanel().applyAddTrackMenuChoice(synth::ui::TimelinePanelComponent::kAddMidiTrackMenuId);
        return mc->getTimelineDoc().getTracks().back().id;
    }
    // A two-part file, written the way Export MIDI writes it: parts "Lead" (beat 1) and "Bass" (beat 2).
    juce::File twoParts() {
        synth::TimelineDoc source;
        int beat = 1;
        for (const auto* name : {"Lead", "Bass"}) {
            const auto track = source.addTrack(synth::TrackKind::Midi, name);
            const auto clip = source.addClip(track, 0.0, 8.0, "c");
            synth::MidiNote note;
            note.startBeat = beat++;
            EXPECT_TRUE(source.addNote(clip, note).isValid());
        }
        const auto file = tempRoot.getChildFile("two.mid");
        EXPECT_TRUE(synth::MidiClipFile::exportArrangementToFile(source, {}, file));
        return file;
    }

    std::unique_ptr<MainComponent> mc;
};

TEST_F(ImportMidiTest, TheFirstPartLandsOnTheTrackAndTheRestOnNewTracksInOneUndoStep) {
    auto& doc = mc->getTimelineDoc();
    const auto target = addMidiTrack();
    const auto tracksBefore = doc.getTracks().size();
    const auto nodesBefore = mc->getAudioEngine().getGraph().getNumNodes();
    mc->getUndoManager().clearUndoHistory();

    mc->getTimelinePanel().getClipLaneArea().onMidiFileDropped(target, 4.0, twoParts());

    ASSERT_EQ(doc.getTracks().size(), tracksBefore + 1);
    ASSERT_EQ(doc.getTrack(target)->clips.size(), 1u);
    const auto& first = doc.getTrack(target)->clips[0];
    EXPECT_DOUBLE_EQ(first.startBeat, 4.0);
    EXPECT_EQ(first.name, "Lead");
    ASSERT_EQ(first.notes.size(), 1u);
    EXPECT_DOUBLE_EQ(first.notes[0].startBeat, 1.0);
    const auto& added = doc.getTracks().back();
    EXPECT_EQ(added.kind, synth::TrackKind::Midi);
    EXPECT_EQ(added.name, "Bass");
    ASSERT_EQ(added.clips.size(), 1u);
    EXPECT_GT(mc->getAudioEngine().getGraph().getNumNodes(), nodesBefore) << "the new track got its Track In";

    mc->getUndoManager().undo();
    EXPECT_EQ(doc.getTracks().size(), tracksBefore);
    EXPECT_TRUE(doc.getTrack(target)->clips.empty());
    EXPECT_EQ(mc->getAudioEngine().getGraph().getNumNodes(), nodesBefore);
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "one step";
}

TEST_F(ImportMidiTest, TheMenuImportUsesTheSelectedMidiTrackAndTheSnappedPlayhead) {
    auto& doc = mc->getTimelineDoc();
    const auto target = addMidiTrack();
    mc->getTimelinePanel().selectTracks({target}, target);
    const auto file = twoParts();
    mc->midiExportSeams.importPrompt = [&file](std::function<void(const juce::File&)> onFile) { onFile(file); };

    ASSERT_TRUE(mc->getCommandManager().invokeDirectly(AppCommands::importMidi, false));

    ASSERT_EQ(doc.getTrack(target)->clips.size(), 1u);
    EXPECT_DOUBLE_EQ(doc.getTrack(target)->clips[0].startBeat, 0.0);
}

TEST_F(ImportMidiTest, WithNoTargetEveryPartGetsANewTrack) {
    auto& doc = mc->getTimelineDoc();
    const auto before = doc.getTracks().size();
    MainComponentMidiImport::importFile(*mc, twoParts(), std::nullopt, 0.0);
    ASSERT_EQ(doc.getTracks().size(), before + 2);
}

TEST_F(ImportMidiTest, ABadFileChangesNothingAndSaysWhy) {
    auto& doc = mc->getTimelineDoc();
    const auto target = addMidiTrack();
    mc->getUndoManager().clearUndoHistory();
    const auto file = tempRoot.getChildFile("broken.mid");
    ASSERT_TRUE(file.replaceWithText("MThd but nothing else"));
    const auto tracks = doc.getTracks().size();

    MainComponentMidiImport::importFile(*mc, file, target, 0.0);

    EXPECT_EQ(doc.getTracks().size(), tracks);
    EXPECT_TRUE(doc.getTrack(target)->clips.empty());
    EXPECT_FALSE(mc->getUndoManager().canUndo());
    EXPECT_TRUE(mc->getStatusBar().getTransientMessageForTest().startsWith("Could not import broken.mid"))
        << mc->getStatusBar().getTransientMessageForTest();
}

TEST_F(ImportMidiTest, NotesFarBeyondTheTimelineAreRefused) {
    auto& doc = mc->getTimelineDoc();
    const auto target = addMidiTrack();
    juce::MidiMessageSequence sequence;
    auto on = juce::MidiMessage::noteOn(1, 60, (juce::uint8)90);
    on.setTimeStamp(200000000.0); // at 1 tick per beat, far past the timeline's limit
    auto off = juce::MidiMessage::noteOff(1, 60);
    off.setTimeStamp(200000001.0);
    sequence.addEvent(on);
    sequence.addEvent(off);
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(1);
    midi.addTrack(sequence);
    const auto file = tempRoot.getChildFile("far.mid");
    {
        juce::FileOutputStream out(file);
        ASSERT_TRUE(midi.writeTo(out, 1));
    }

    MainComponentMidiImport::importFile(*mc, file, target, 0.0);

    EXPECT_TRUE(doc.getTrack(target)->clips.empty());
}

// Two new tracks at once: each header reads its own numbered Track In straight away, not on a later tick.
TEST_F(ImportMidiTest, EachNewTracksTrackInIsNumberedAtOnce) {
    MainComponentMidiImport::importFile(*mc, twoParts(), std::nullopt, 0.0);

    juce::StringArray names;
    for (auto* node : mc->getAudioEngine().getGraph().getNodes())
        if (node->getProcessor()->getName().startsWith("Track In"))
            names.add(node->getProcessor()->getName());
    ASSERT_EQ(names.size(), 2);
    EXPECT_NE(names[0], names[1]);
}
