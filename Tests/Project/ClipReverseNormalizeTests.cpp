// ClipReverseNormalizeTests.cpp -- Reverse and Normalize through MainComponent: the audio file a Reverse writes into
// the project, one undo step for any number of clips, what Normalize writes (a clip gain, never audio), and the
// messages when a clip cannot be processed.
#include "../TestSettingsHelpers.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentAudioImport.h"
#include "Timeline/AudioClipProcess.h"
#include "UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

using synth::TrackKind;

// Declared here rather than through UI/Layout/PopupHost.h, which pulls in far more than this file needs.
namespace synth::ui::test_hooks {
using PopoverLauncher = std::function<juce::CallOutBox*(std::unique_ptr<juce::Component>, juce::Rectangle<int>)>;
PopoverLauncher& popoverLauncherForTest();
} // namespace synth::ui::test_hooks

namespace {

using synth::test::PersistedKeysGuard;

class QuietProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "Quiet"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"M"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        AIResponse response;
        response.success = true;
        callback(response);
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "M";
    int requestTimeoutMs = 1000;
};

constexpr double kRate = 44100.0;

// Frame i of a source file: a rising ramp, so a reversed copy is easy to tell from the original.
float rampAt(juce::int64 i, double scale) { return (float)(scale * (double)(i + 1) / (2.0 * kRate)); }

bool writeRamp(const juce::File& file, juce::int64 frames, double scale) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 1, 32, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    juce::AudioBuffer<float> data(1, (int)frames);
    for (juce::int64 i = 0; i < frames; ++i)
        data.setSample(0, (int)i, rampAt(i, scale));
    return writer->writeFromAudioSampleBuffer(data, 0, (int)frames);
}

juce::AudioBuffer<float> readFile(const juce::File& file) {
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    juce::AudioBuffer<float> data;
    if (reader != nullptr) {
        data.setSize(1, (int)reader->lengthInSamples);
        reader->read(&data, 0, data.getNumSamples(), 0, true, false);
    }
    return data;
}

} // namespace

class ClipReverseNormalizeTest : public ::testing::Test {
protected:
    void resetKeys() {
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::test::userSettingsTestOptions());
        if (auto* s = props.getUserSettings()) {
            s->setValue("librarySidebarVisible", "1");
            s->setValue("aiPanelVisible", "0");
            s->setValue("minimapVisible", "1");
            s->setValue("bottomDockVisible", "0");
            s->removeValue(synth::kNormalizeLevelSettingKey);
            s->saveIfNeeded();
        }
    }
    void SetUp() override {
        recentProjectsGuard_.emplace(juce::StringArray{"recentProjects", synth::kNormalizeLevelSettingKey});
        resetKeys();
        root = synth::userSettingsRootDirectory().getChildFile("agentsynth-clip-process");
        root.deleteRecursively();
        root.createDirectory();
    }
    void TearDown() override {
        resetKeys();
        root.deleteRecursively();
        recentProjectsGuard_.reset();
    }

    // A saved project with an audio track and one clip of `frames` frames of a ramp at `scale`, ready to process.
    struct Project {
        MainComponent mc{std::make_unique<QuietProvider>()};
        synth::TrackId track;
        juce::File bundle;
    };
    void open(Project& p, const juce::String& name) {
        p.mc.setSize(1600, 900);
        p.mc.getAudioEngine().suspendDeviceCallback();
        p.track = p.mc.getTimelineDoc().addTrack(TrackKind::Audio, "Audio 1");
        p.bundle = root.getChildFile(name + ".agsproj");
        ASSERT_TRUE(p.mc.saveProjectForTest(p.bundle));
    }
    synth::ClipId addClip(Project& p, const juce::String& name, juce::int64 frames, double scale, double startBeat) {
        const auto source = root.getChildFile(name + ".wav");
        EXPECT_TRUE(writeRamp(source, frames, scale));
        p.mc.importAudioFileToClipForTest(p.track, startBeat, source);
        return p.mc.getTimelineDoc().getTrack(p.track)->clips.back().id;
    }
    juce::File fileOf(Project& p, synth::ClipId id) {
        return p.mc.getAudioEngine().getAudioClipStreamer().resolveAssetRef(
            p.mc.getTimelineDoc().getClip(id)->assetRef);
    }

    juce::File root;
    std::optional<PersistedKeysGuard> recentProjectsGuard_;
};

TEST_F(ClipReverseNormalizeTest, ReverseWritesTheAudioBackwardsAndIsOneUndoStep) {
    Project p;
    open(p, "reverse");
    const auto id = addClip(p, "hit", (juce::int64)(2.0 * kRate), 1.0, 0.0);
    auto& doc = p.mc.getTimelineDoc();
    const auto original = fileOf(p, id);
    const double length = doc.getClip(id)->lengthBeats;
    p.mc.getUndoManager().clearUndoHistory();

    MainComponentAudioImport::reverseAudioClips(p.mc, {id});

    const auto* clip = doc.getClip(id);
    EXPECT_EQ(clip->assetRef, juce::String("Audio/hit-reversed.wav"));
    EXPECT_DOUBLE_EQ(clip->lengthBeats, length) << "the clip keeps its span";
    EXPECT_DOUBLE_EQ(clip->sourceStartSeconds, 0.0);
    EXPECT_TRUE(p.bundle.getChildFile("Peaks/hit-reversed.agpk").existsAsFile()) << "it shows a waveform at once";
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "Reversed hit");
    const auto reversed = readFile(fileOf(p, id));
    ASSERT_EQ(reversed.getNumSamples(), (int)(2.0 * kRate));
    for (int i : {0, 1000, 44100, 88199})
        EXPECT_NEAR(reversed.getSample(0, i), rampAt(88199 - i, 1.0), 1e-6) << "frame " << i;

    ASSERT_TRUE(p.mc.getUndoManager().canUndo());
    p.mc.getUndoManager().undo();
    EXPECT_EQ(doc.getClip(id)->assetRef, juce::String("Audio/hit.wav"));
    EXPECT_FALSE(p.mc.getUndoManager().canUndo()) << "one step for the whole reverse";
    EXPECT_TRUE(original.existsAsFile()) << "the original stays in the project";
    p.mc.getUndoManager().redo();
    EXPECT_EQ(doc.getClip(id)->assetRef, juce::String("Audio/hit-reversed.wav"));
}

TEST_F(ClipReverseNormalizeTest, ReversingAReversedClipPlaysTheOriginalAudioAgain) {
    Project p;
    open(p, "twice");
    const auto id = addClip(p, "riser", (juce::int64)(2.0 * kRate), 1.0, 0.0);
    MainComponentAudioImport::reverseAudioClips(p.mc, {id});
    MainComponentAudioImport::reverseAudioClips(p.mc, {id});

    const auto back = readFile(fileOf(p, id));
    ASSERT_EQ(back.getNumSamples(), (int)(2.0 * kRate));
    for (int i : {0, 5000, 70000, 88199})
        EXPECT_NEAR(back.getSample(0, i), rampAt(i, 1.0), 1e-6) << "frame " << i;
}

TEST_F(ClipReverseNormalizeTest, ReverseOfATrimmedClipReversesJustWhatItPlays) {
    Project p;
    open(p, "trim");
    const auto id = addClip(p, "long", (juce::int64)(4.0 * kRate), 1.0, 0.0);
    auto& doc = p.mc.getTimelineDoc();
    // Show 1 s of the 4 s file, from 2 s in: the quarter of the clip's length, from half way.
    const double secondsPerBeat = 0.5; // 120 BPM
    ASSERT_TRUE(doc.setClipAsset(id, doc.getClip(id)->assetRef, 2.0));
    ASSERT_TRUE(doc.resizeClip(id, 1.0 / secondsPerBeat));

    MainComponentAudioImport::reverseAudioClips(p.mc, {id});

    const auto reversed = readFile(fileOf(p, id));
    ASSERT_NEAR(reversed.getNumSamples(), (int)kRate, 2);
    EXPECT_NEAR(reversed.getSample(0, 0), rampAt((juce::int64)(3.0 * kRate) - 1, 1.0), 1e-6);
    EXPECT_DOUBLE_EQ(doc.getClip(id)->sourceStartSeconds, 0.0) << "the copy holds only the shown part";
}

TEST_F(ClipReverseNormalizeTest, SeveralClipsReverseTogetherInOneStep) {
    Project p;
    open(p, "several");
    const auto a = addClip(p, "a", (juce::int64)kRate, 1.0, 0.0);
    const auto b = addClip(p, "b", (juce::int64)kRate, 0.5, 8.0);
    const auto midi =
        p.mc.getTimelineDoc().addClip(p.mc.getTimelineDoc().addTrack(TrackKind::Midi, "Keys"), 0.0, 4.0, "m");
    p.mc.getUndoManager().clearUndoHistory();

    MainComponentAudioImport::reverseAudioClips(p.mc, {a, b, midi});

    EXPECT_EQ(p.mc.getTimelineDoc().getClip(a)->assetRef, juce::String("Audio/a-reversed.wav"));
    EXPECT_EQ(p.mc.getTimelineDoc().getClip(b)->assetRef, juce::String("Audio/b-reversed.wav"));
    EXPECT_TRUE(p.mc.getTimelineDoc().getClip(midi)->assetRef.isEmpty()) << "a MIDI clip is left alone";
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "Reversed 2 clips");
    p.mc.getUndoManager().undo();
    EXPECT_EQ(p.mc.getTimelineDoc().getClip(a)->assetRef, juce::String("Audio/a.wav"));
    EXPECT_EQ(p.mc.getTimelineDoc().getClip(b)->assetRef, juce::String("Audio/b.wav"));
    EXPECT_FALSE(p.mc.getUndoManager().canUndo());
}

TEST_F(ClipReverseNormalizeTest, AClipWhoseAudioIsMissingSaysSoAndChangesNothing) {
    Project p;
    open(p, "missing");
    auto& doc = p.mc.getTimelineDoc();
    const auto id = doc.addClip(p.track, 0.0, 4.0, "gone");
    ASSERT_TRUE(doc.setClipAsset(id, "Audio/gone.wav", 0.0));
    p.mc.getUndoManager().clearUndoHistory();

    MainComponentAudioImport::reverseAudioClips(p.mc, {id});
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "The clip's audio file is missing");
    MainComponentAudioImport::normalizeAudioClips(p.mc, {id});
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "The clip's audio file is missing");
    EXPECT_EQ(doc.getClip(id)->assetRef, juce::String("Audio/gone.wav"));
    EXPECT_FALSE(p.mc.getUndoManager().canUndo());
}

TEST_F(ClipReverseNormalizeTest, NormalizeWritesTheClipGainAndNoAudio) {
    Project p;
    open(p, "normalize");
    // The ramp reaches 0.25 at its last frame of 1 s at scale 0.5: peak -12.04 dBFS.
    const auto id = addClip(p, "quiet", (juce::int64)kRate, 0.5, 0.0);
    auto& doc = p.mc.getTimelineDoc();
    const auto audioFiles = p.bundle.getChildFile("Audio").findChildFiles(juce::File::findFiles, false).size();
    p.mc.getUndoManager().clearUndoHistory();

    MainComponentAudioImport::normalizeAudioClips(p.mc, {id});

    const double expected = std::round((synth::kNormalizeTargetDb - 20.0 * std::log10(0.25)) * 10.0) / 10.0;
    EXPECT_NEAR(doc.getClip(id)->gainDb, expected, 1e-9);
    EXPECT_NEAR(doc.getClip(id)->gainDb, 11.0, 0.05);
    EXPECT_EQ(doc.getClip(id)->assetRef, juce::String("Audio/quiet.wav")) << "non-destructive: the audio is untouched";
    EXPECT_EQ(p.bundle.getChildFile("Audio").findChildFiles(juce::File::findFiles, false).size(), audioFiles);
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "Normalized quiet to -1.0 dB (gain 11.0 dB)");

    p.mc.getUndoManager().undo();
    EXPECT_DOUBLE_EQ(doc.getClip(id)->gainDb, 0.0);
    EXPECT_FALSE(p.mc.getUndoManager().canUndo());
}

TEST_F(ClipReverseNormalizeTest, NormalizeReadsOnlyThePartTheClipPlaysAndEachClipByItself) {
    Project p;
    open(p, "parts");
    const auto loud = addClip(p, "loud", (juce::int64)(2.0 * kRate), 1.0, 0.0);
    auto& doc = p.mc.getTimelineDoc();
    // The first second only: the ramp is at 0.5 there, not 1.0 (no peak above 0.5 is read).
    ASSERT_TRUE(doc.resizeClip(loud, 1.0 / 0.5));
    const auto quiet = addClip(p, "soft", (juce::int64)kRate, 0.5, 16.0);

    MainComponentAudioImport::normalizeAudioClips(p.mc, {loud, quiet});

    EXPECT_NEAR(doc.getClip(loud)->gainDb, synth::normalizeGainFor(0.5f)->gainDb, 1e-9);
    EXPECT_NEAR(doc.getClip(quiet)->gainDb, synth::normalizeGainFor(0.25f)->gainDb, 1e-9);
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "Normalized 2 clips to -1.0 dB");
}

TEST_F(ClipReverseNormalizeTest, NormalizeOfAVeryQuietClipHoldsAtTheGainLimitAndSaysSo) {
    Project p;
    open(p, "limit");
    const auto id = addClip(p, "tiny", (juce::int64)kRate, 0.01, 0.0);
    MainComponentAudioImport::normalizeAudioClips(p.mc, {id});
    EXPECT_DOUBLE_EQ(p.mc.getTimelineDoc().getClip(id)->gainDb, synth::kClipGainMaxDb);
    EXPECT_TRUE(p.mc.getStatusBar().getTransientMessageForTest().endsWith("held at the +36 dB gain limit"));
}

TEST_F(ClipReverseNormalizeTest, ASilentClipHasNoLevelToRaise) {
    Project p;
    open(p, "silent");
    const auto id = addClip(p, "silence", (juce::int64)kRate, 0.0, 0.0);
    p.mc.getUndoManager().clearUndoHistory();
    MainComponentAudioImport::normalizeAudioClips(p.mc, {id});
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "The clip is silent, so there is no level to raise");
    EXPECT_DOUBLE_EQ(p.mc.getTimelineDoc().getClip(id)->gainDb, 0.0);
    EXPECT_FALSE(p.mc.getUndoManager().canUndo());
}

// Holds the "Normalize to..." panel a popover would show, in a box on a plain component.
struct CapturedPanel {
    CapturedPanel() {
        host.setSize(800, 800);
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                                 juce::Rectangle<int> area) {
            box.reset();
            held = std::move(content);
            box = std::make_unique<juce::CallOutBox>(*held, area, &host);
            return box.get();
        };
    }
    ~CapturedPanel() {
        synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
        box.reset();
        held.reset();
    }
    synth::ui::NormalizeLevelPanel* panel() { return dynamic_cast<synth::ui::NormalizeLevelPanel*>(held.get()); }
    juce::Component host;
    std::unique_ptr<juce::Component> held;
    std::unique_ptr<juce::CallOutBox> box;
};

TEST_F(ClipReverseNormalizeTest, ALevelTypedInNormalizeToIsAppliedAndRememberedForPlainNormalize) {
    Project p;
    open(p, "level");
    const auto id = addClip(p, "quiet", (juce::int64)kRate, 0.5, 0.0);
    auto& doc = p.mc.getTimelineDoc();
    auto& timeline = p.mc.getTimelinePanel();
    auto& process = timeline.getClipLaneArea().clipProcess();
    CapturedPanel captured;
    timeline.getClipSelection().setSelection({}); // the import selects the clip it adds
    EXPECT_FALSE(process.openNormalizeToSelected()) << "nothing selected, nothing to open";
    timeline.getClipSelection().setSelection({id});
    ASSERT_TRUE(process.openNormalizeToSelected());
    ASSERT_NE(captured.panel(), nullptr);
    auto& field = captured.panel()->fieldForTest();
    EXPECT_EQ(field.getText(), "-1.0") << "the level in use until another is picked";
    EXPECT_FALSE(field.getTitle().isEmpty());

    field.setText("-60", false);
    field.onReturnKey();
    EXPECT_FALSE(captured.panel()->errorTextForTest().isEmpty()) << "outside the range: said, not applied";
    EXPECT_DOUBLE_EQ(doc.getClip(id)->gainDb, 0.0);

    field.setText("-6", false);
    field.onReturnKey();
    EXPECT_NEAR(doc.getClip(id)->gainDb, 6.0, 0.05);
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(), "Normalized quiet to -6.0 dB (gain 6.0 dB)");

    p.mc.getUndoManager().undo();
    MainComponentAudioImport::normalizeAudioClips(p.mc, {id});
    EXPECT_NEAR(doc.getClip(id)->gainDb, 6.0, 0.05) << "plain Normalize uses the remembered level";
}

TEST_F(ClipReverseNormalizeTest, ALimitedNormalizeNamesTheLevelItFellShortOf) {
    Project p;
    open(p, "short");
    const auto id = addClip(p, "tiny", (juce::int64)kRate, 0.01, 0.0);
    MainComponentAudioImport::normalizeAudioClips(p.mc, {id});
    EXPECT_EQ(p.mc.getStatusBar().getTransientMessageForTest(),
              "Normalized tiny short of -1.0 dB, held at the +36 dB gain limit");
}
