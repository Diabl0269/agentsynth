// Concern: "Convert to MIDI" in the app: a recorded hum on an audio clip becomes a new instrument track with a MIDI
// clip of its notes, in one undo step, after an analysis that runs off the message thread.
#include "../../TestWait.h"
#include "../../Timeline/HumSynth.h"
#include "../../Timeline/MessyHum.h"
#include "../../UI/Layout/BottomDockActiveTabResetGuard.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentConvertToMelody.h"
#include "MainComponentTestFixture.h"
#include "Timeline/Melody/HumTake.h"
#include "Timeline/Melody/TakeFixes.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollFixes.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace {

void writeHumWav(const juce::File& file, const std::vector<float>& samples, double sampleRate) {
    file.getParentDirectory().createDirectory();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> out(file.createOutputStream());
    ASSERT_NE(out, nullptr);
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(out.get(), sampleRate, 1, 16, {}, 0));
    ASSERT_NE(writer, nullptr);
    out.release();
    juce::AudioBuffer<float> buffer(1, (int)samples.size());
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        buffer.setSample(0, i, samples[(size_t)i]);
    writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
}

// A saved project with one audio track holding a clip over `samples`.
synth::ClipId addHumClip(MainComponent& mc, const juce::File& bundleDir, const std::vector<float>& samples) {
    EXPECT_TRUE(mc.saveProjectForTest(bundleDir));
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.addTrack(synth::TrackKind::Audio, "Hum");
    const auto clip = doc.addClip(track, 0.0, 8.0, "Hum take");
    writeHumWav(bundleDir.getChildFile("Audio/hum.wav"), samples, 22050.0);
    EXPECT_TRUE(doc.setClipAsset(clip, "Audio/hum.wav", 0.0));
    EXPECT_TRUE(mc.saveProjectForTest(bundleDir));
    return clip;
}

} // namespace

TEST_F(MainComponentTest, ConvertToMelodyAddsOneInstrumentTrackWithTheNotesInOneUndoStep) {
    const BottomDockActiveTabResetGuardMDT keepsTheMainView;
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    ASSERT_TRUE(mc.setMainViewForTest(synth::ui::BottomDockComponent::Tab::Timeline));
    mc.getAudioEngine().suspendDeviceCallback();
    humsynth::Spec spec;
    spec.notes = {60, 62, 64, 65, 67, 65, 64, 62};
    const auto clip = addHumClip(mc, tempRoot.getChildFile("Hum.agsproj"), humsynth::render(spec));
    auto& doc = mc.getTimelineDoc();
    ASSERT_FALSE(mc.getAudioEngine().getTransport().getDocumentState().songKey.has_value());
    mc.getUndoManager().clearUndoHistory();
    // The hum's notes are 0.8 beat long; a one-beat grid would merge some of them.
    mc.getTimelinePanel().getViewState().snap = synth::ui::TimelineViewState::Snap::Sixteenth;

    MainComponentConvertToMelody::request(mc, clip, /*snapToKey=*/true);
    synth::test::waitUntil([&] { return doc.getTracks().size() == 2; }, 60000);
    ASSERT_EQ(doc.getTracks().size(), 2u);
    auto& roll = mc.getTimelinePanel().getPianoRoll();
    synth::test::waitUntil([&] { return roll.isOpen(); }, 5000);
    ASSERT_TRUE(roll.isOpen()) << "the clip editor opens on the new clip";
    EXPECT_EQ(roll.getClipId(), doc.getTracks().back().clips.at(0).id);
    EXPECT_FALSE(roll.getFixes().isLit(synth::ui::PianoRollComponent::HeaderButtonId::Quantise))
        << "a snapped melody is on the grid and the key";
    mc.getTimelinePanel().closeClipEditor();

    const auto& track = doc.getTracks().back();
    EXPECT_EQ(track.kind, synth::TrackKind::Midi);
    EXPECT_EQ(track.name, juce::String("Hum take melody"));
    ASSERT_EQ(track.clips.size(), 1u);
    const auto& melody = track.clips[0];
    EXPECT_DOUBLE_EQ(melody.startBeat, 0.0);
    EXPECT_DOUBLE_EQ(melody.lengthBeats, 8.0);
    std::vector<int> pitches;
    for (const auto& note : melody.notes)
        pitches.push_back(note.pitch);
    EXPECT_EQ(pitches, (std::vector<int>{60, 62, 64, 65, 67, 65, 64, 62}));
    EXPECT_TRUE(melody.scale.has_value()) << "no song key, so the clip carries the key found in the hum";
    EXPECT_TRUE(mc.getTimelinePanel().getClipSelection().contains(melody.id));
    ASSERT_TRUE(melody.humTake != nullptr) << "the clip keeps the take for later fixes";
    EXPECT_EQ(synth::melody::takeMelody(*melody.humTake).size(), melody.notes.size());

    const auto take = *melody.humTake;
    ASSERT_TRUE(mc.getTimelinePanel().copySelectedClips());
    ASSERT_TRUE(mc.getTimelinePanel().pasteClipsAtPlayhead());
    for (const auto& clip : doc.getTracks().back().clips) {
        ASSERT_TRUE(clip.humTake != nullptr) << "a pasted copy keeps the take";
        EXPECT_TRUE(*clip.humTake == take);
    }
    mc.getUndoManager().undo();

    ASSERT_TRUE(mc.getUndoManager().canUndo());
    mc.getUndoManager().undo();
    EXPECT_EQ(doc.getTracks().size(), 1u) << "one undo removes the track and its clip";
    EXPECT_FALSE(mc.getUndoManager().canUndo()) << "the conversion was a single undo step";
    mc.getUndoManager().redo();
    ASSERT_EQ(doc.getTracks().size(), 2u);
    ASSERT_TRUE(doc.getTracks().back().clips.at(0).humTake != nullptr) << "redo brings the take back";
    EXPECT_TRUE(*doc.getTracks().back().clips[0].humTake == take);
}

TEST_F(MainComponentTest, ConvertToMelodyWithNoNotesChangesNothing) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    const auto clip = addHumClip(mc, tempRoot.getChildFile("Silent.agsproj"), std::vector<float>(44100, 0.0f));
    mc.getUndoManager().clearUndoHistory();

    MainComponentConvertToMelody::request(mc, clip, false);
    // The analysis finds nothing; wait for the result to have been delivered (at the clip, or in the status bar when
    // the clip is not in view).
    const juce::String text = "No melody found in this clip. Try a cleaner take with one voice.";
    const auto said = [&] {
        return mc.getTimelinePanel().getClipLaneArea().clipFixes().tipText() == text ||
               mc.getStatusBar().getAccessibilityText() == text;
    };
    synth::test::waitUntil(said, 60000);
    EXPECT_TRUE(said());
    EXPECT_EQ(mc.getStatusBar().getAccessibilityText(), text) << "it no longer says it is finding the melody";
    EXPECT_FALSE(mc.getTimelinePanel().getPianoRoll().isOpen());
    EXPECT_EQ(mc.getTimelineDoc().getTracks().size(), 1u);
    EXPECT_FALSE(mc.getUndoManager().canUndo());
}

TEST_F(MainComponentTest, ConvertToMelodyIgnoresAClipDeletedDuringTheAnalysis) {
    MainComponent mc(std::make_unique<MockProvider>());
    mc.setSize(1600, 900);
    mc.getAudioEngine().suspendDeviceCallback();
    const auto clip = addHumClip(mc, tempRoot.getChildFile("Gone.agsproj"), std::vector<float>(22050, 0.1f));
    ASSERT_TRUE(mc.getTimelineDoc().removeClip(clip));
    mc.getUndoManager().clearUndoHistory();

    const synth::melody::MelodyNote note{0.0, 1.0, 60, 100};
    const auto made = MainComponentConvertToMelody::apply(mc, clip, {note}, std::nullopt);
    EXPECT_FALSE(made.isValid());
    EXPECT_EQ(mc.getTimelineDoc().getTracks().size(), 1u);
    EXPECT_FALSE(mc.getUndoManager().canUndo());
}

namespace {
// Two hummed clips on a track of their own, in A minor, with the piano roll's lights to look at.
struct PresentRig {
    BottomDockActiveTabResetGuardMDT keepsTheMainView; // the main view is saved for every later test
    MainComponent mc{std::make_unique<MockProvider>()};
    synth::ClipId first, second;
    PresentRig() {
        mc.setSize(1600, 900);
        mc.getAudioEngine().suspendDeviceCallback();
        mc.getAudioEngine().getTransport().setSongKey(synth::test::kAMinor);
        auto& doc = mc.getTimelineDoc();
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Hum");
        first = synth::test::addHummedClip(doc, track, synth::test::messyHum());
        second = synth::test::addHummedClip(doc, track, synth::test::messyHum(), 8.0);
        EXPECT_TRUE(mc.setMainViewForTest(synth::ui::BottomDockComponent::Tab::Timeline));
    }
    synth::ui::PianoRollComponent& roll() { return mc.getTimelinePanel().getPianoRoll(); }
    bool fitLit() { return roll().getFixes().isLit(synth::ui::PianoRollComponent::HeaderButtonId::QuantisePitches); }
};
} // namespace

TEST_F(MainComponentTest, AConvertedClipOpensLitAndALaterOpenIsPlain) {
    PresentRig t;
    MainComponentConvertToMelody::openWithLights(t.mc, t.first, false);
    ASSERT_TRUE(t.roll().isOpen());
    EXPECT_EQ(t.roll().getClipId(), t.first);
    EXPECT_TRUE(t.fitLit());
    t.mc.getTimelinePanel().closeClipEditor();
    t.mc.getTimelinePanel().openClipEditor(t.first);
    EXPECT_FALSE(t.fitLit());
}

TEST_F(MainComponentTest, AConvertedClipNeverTakesAnotherClipsEditorAndLightsWhenOpenedLater) {
    PresentRig t;
    auto& panel = t.mc.getTimelinePanel();
    panel.openClipEditor(t.second);
    MainComponentConvertToMelody::openWithLights(t.mc, t.first, false);
    EXPECT_EQ(t.roll().getClipId(), t.second) << "the user is editing another clip";
    EXPECT_FALSE(t.fitLit());
    panel.closeClipEditor();
    panel.openClipEditor(t.first);
    EXPECT_TRUE(t.fitLit());
}

TEST_F(MainComponentTest, AConvertedClipUndoneBeforeItOpensIsLeftAlone) {
    PresentRig t;
    t.mc.getTimelineDoc().removeClip(t.first);
    MainComponentConvertToMelody::openWithLights(t.mc, t.first, false);
    EXPECT_FALSE(t.roll().isOpen());
}

TEST_F(MainComponentTest, FixClipOpensTheEditorWithItsLights) {
    PresentRig t;
    t.mc.getTimelinePanel().getClipLaneArea().clipFixes().onFixClip(t.first);
    ASSERT_TRUE(t.roll().isOpen());
    EXPECT_TRUE(t.fitLit());
}

TEST_F(MainComponentTest, TheNothingToFixNoteIsNotUnderTheRuler) {
    PresentRig t;
    auto& panel = t.mc.getTimelinePanel();
    auto& doc = t.mc.getTimelineDoc();
    const auto empty = doc.addClip(doc.getTracks().front().id, 16.0, 8.0, "Empty");
    panel.getClipLaneArea().clipFixes().onFixClip(empty);
    ASSERT_TRUE(t.roll().isOpen());
    ASSERT_EQ(t.roll().getFixes().noteText(), "Nothing to fix in this clip");
    const auto note = panel.getLocalArea(&t.roll(), t.roll().getFixes().noteBounds());
    EXPECT_FALSE(note.isEmpty());
    EXPECT_FALSE(note.intersects(panel.getRuler().getBounds())) << "the ruler is drawn over the editor";
    EXPECT_TRUE(panel.getLocalArea(&t.roll(), t.roll().getLocalBounds()).contains(note));
}
