#include "Modules/ChannelStripModule.h"
#include "Modules/OscillatorModule.h"
#include "PatchDocument.h"
#include "Project/ProjectTemplates.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UserSettings.h"
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>

// Project templates (docs/architecture/project-bundle.md "Project templates"): what a template keeps and drops, that a
// save never touches the open project, names, and the audio of "Keep clips".

using synth::ProjectBundle;
using synth::ProjectTemplates;
using synth::TemplateSaveStatus;
using synth::TrackKind;

namespace {

void writeTone(const juce::File& file) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), 44100.0, 1u, 16, {}, 0));
    ASSERT_NE(writer, nullptr);
    stream.release();
    juce::AudioBuffer<float> buffer(1, 4410);
    for (int i = 0; i < 4410; ++i)
        buffer.setSample(0, i, 0.5f * std::sin(0.05f * (float)i));
    writer->writeFromAudioSampleBuffer(buffer, 0, 4410);
}

// Every file under `dir` with its bytes: what "the source project is untouched" compares.
std::map<juce::String, juce::String> snapshot(const juce::File& dir) {
    std::map<juce::String, juce::String> out;
    for (const auto& entry : juce::RangedDirectoryIterator(dir, true, "*", juce::File::findFiles))
        out[entry.getFile().getRelativePathFrom(dir)] = juce::String(entry.getFile().loadFileAsString().hashCode64());
    return out;
}

// A small project: a Midi track with a clip, a lane with points, a marker, an Audio track with an audio clip, a tempo.
struct Project {
    juce::AudioProcessorGraph graph;
    synth::TimelineDoc timeline;
    synth::PatchDocument patchDocument;
    synth::MacroSet macros;
    synth::MidiRemoteProjectDoc midiRemote;
    synth::TransportDoc transport;
    ChannelStripModule* strip = nullptr;
    juce::File sourceBundle;

    explicit Project(const juce::File& root) {
        graph.addNode(std::make_unique<OscillatorModule>())->properties.set("uuid", "osc-1");
        auto stripNode = graph.addNode(std::make_unique<ChannelStripModule>());
        stripNode->properties.set("uuid", "strip-1");
        strip = dynamic_cast<ChannelStripModule*>(stripNode->getProcessor());
        strip->setSoloed(true);
        transport.bpm = 97.0;

        const auto midi = timeline.addTrack(TrackKind::Midi, "Lead");
        const auto clip = timeline.addClip(midi, 0.0, 4.0, "Riff");
        synth::MidiNote note;
        note.pitch = 60;
        note.lengthBeats = 1.0;
        timeline.addNote(clip, note);
        synth::AutomationLane::RangeSnapshot range;
        const auto lane = timeline.addLane(midi, "osc-1", "freq", range);
        timeline.addBreakpoint(lane, 0.0, 0.2, 0.0f, 1);
        timeline.addBreakpoint(lane, 2.0, 0.8, 0.0f, 1);
        timeline.addMarker(8.0, "Chorus", 0xff112233);
        timeline.setTrackSoloed(midi, true);

        sourceBundle = root.getChildFile("Source.agsproj");
        const auto audio = timeline.addTrack(TrackKind::Audio, "Vocal");
        const auto take = timeline.addClip(audio, 0.0, 2.0, "Take");
        writeTone(sourceBundle.getChildFile("Audio/tone.wav"));
        timeline.setClipAsset(take, "Audio/tone.wav", 0.0);
        EXPECT_TRUE(ProjectBundle::save(sourceBundle, graph, timeline, patchDocument, macros, midiRemote,
                                        synth::MixerPanLaw::Balance, nullptr, &transport)
                        .ok);
    }

    synth::TemplateSource source() {
        return {graph,   timeline,   patchDocument, macros,  midiRemote,   synth::MixerPanLaw::Balance,
                nullptr, &transport, nullptr,       nullptr, sourceBundle, root_.getChildFile("Recordings")};
    }
    juce::File root_;
};

class ProjectTemplatesTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = synth::userSettingsRootDirectory().getChildFile("agentsynth-project-templates-tests");
        root.deleteRecursively();
        root.createDirectory();
        templates = root.getChildFile("templates");
    }
    void TearDown() override { root.deleteRecursively(); }

    struct Loaded {
        juce::AudioProcessorGraph graph;
        synth::TimelineDoc timeline;
        synth::PatchDocument patchDocument;
        synth::MacroSet macros;
        synth::MidiRemoteProjectDoc midiRemote;
        synth::TransportDoc transport;
        synth::ProjectLoadResult result;
    };
    std::unique_ptr<Loaded> load(const juce::File& dir) {
        auto out = std::make_unique<Loaded>();
        out->result = ProjectBundle::load(dir, out->graph, out->timeline, out->patchDocument, out->macros,
                                          out->midiRemote, nullptr, nullptr, &out->transport);
        return out;
    }
    synth::TemplateSaveResult save(Project& project, const juce::String& name, bool keep, bool replace = false) {
        project.root_ = root;
        return ProjectTemplates::save(templates, name, keep, replace, project.source());
    }

    juce::File root, templates;
};

} // namespace

// The default template keeps the shape of the project and none of its timed content.
TEST_F(ProjectTemplatesTest, ADefaultTemplateKeepsTracksChannelsAndTempoButNoClips) {
    Project project(root);
    const auto saved = save(project, "My start", false);
    ASSERT_TRUE(saved.ok()) << saved.message.toStdString();

    auto loaded = load(templates.getChildFile("My start.agsproj"));
    ASSERT_TRUE(loaded->result.ok) << loaded->result.message.toStdString();
    ASSERT_EQ(loaded->timeline.getTracks().size(), 2u);
    EXPECT_EQ(loaded->timeline.getTracks()[0].name, "Lead");
    EXPECT_EQ(loaded->timeline.getTracks()[1].name, "Vocal");
    for (const auto& track : loaded->timeline.getTracks()) {
        EXPECT_TRUE(track.clips.empty()) << "a template carries no clips";
        EXPECT_TRUE(track.takeLanes.empty());
        EXPECT_FALSE(track.soloed);
    }
    ASSERT_EQ(loaded->timeline.getTracks()[0].lanes.size(), 1u) << "the lane stays, it is part of the setup";
    EXPECT_TRUE(loaded->timeline.getTracks()[0].lanes[0].points.empty());
    EXPECT_TRUE(loaded->timeline.getMarkers().empty());
    EXPECT_TRUE(loaded->timeline.getSections().empty());
    EXPECT_EQ(loaded->graph.getNumNodes(), 2) << "the channel's modules come along";
    EXPECT_DOUBLE_EQ(loaded->transport.bpm, 97.0);
}

// A recording must never travel inside a template unless Keep clips was chosen.
TEST_F(ProjectTemplatesTest, ADefaultTemplateHoldsNoAudioFilesAndNoAudioReferences) {
    Project project(root);
    ASSERT_TRUE(save(project, "No audio", false).ok());
    const auto bundle = templates.getChildFile("No audio.agsproj");
    EXPECT_EQ(bundle.getChildFile("Audio").findChildFiles(juce::File::findFiles, false).size(), 0);
    EXPECT_EQ(bundle.getChildFile("Peaks").findChildFiles(juce::File::findFiles, false).size(), 0);
    const auto json = bundle.getChildFile("project.json").loadFileAsString();
    EXPECT_FALSE(json.contains("Audio/")) << "no clip or freeze reference to a recording";
    EXPECT_FALSE(json.contains("Recordings/"));
}

TEST_F(ProjectTemplatesTest, KeepClipsCopiesTheClipsAndTheirAudioIntoTheTemplate) {
    Project project(root);
    ASSERT_TRUE(save(project, "With clips", true).ok());
    const auto bundle = templates.getChildFile("With clips.agsproj");
    EXPECT_TRUE(bundle.getChildFile("Audio/tone.wav").existsAsFile()) << "the audio is copied in";
    EXPECT_TRUE(project.sourceBundle.getChildFile("Audio/tone.wav").existsAsFile()) << "and never moved";

    auto loaded = load(bundle);
    ASSERT_TRUE(loaded->result.ok);
    ASSERT_EQ(loaded->timeline.getTracks()[0].clips.size(), 1u);
    EXPECT_EQ(loaded->timeline.getTracks()[0].clips[0].notes.size(), 1u);
    ASSERT_EQ(loaded->timeline.getTracks()[1].clips.size(), 1u);
    EXPECT_EQ(loaded->timeline.getTracks()[1].clips[0].assetRef, "Audio/tone.wav");
    EXPECT_EQ(loaded->timeline.getTracks()[0].lanes[0].points.size(), 2u);
    EXPECT_EQ(loaded->timeline.getMarkers().size(), 1u);
    EXPECT_FALSE(loaded->timeline.getTracks()[0].soloed) << "solo never travels, with or without clips";
}

// Cutting a template reads the open project and writes nowhere near it.
TEST_F(ProjectTemplatesTest, SavingNeverWritesToTheSourceProject) {
    Project project(root);
    const auto before = snapshot(project.sourceBundle);
    const auto timelineBefore = juce::JSON::toString(project.timeline.toVar());
    ASSERT_TRUE(save(project, "Copy", true).ok());
    ASSERT_TRUE(save(project, "Copy", false, true).ok());
    EXPECT_EQ(snapshot(project.sourceBundle), before) << "the source bundle on disk is byte-identical";
    EXPECT_EQ(juce::JSON::toString(project.timeline.toVar()), timelineBefore)
        << "the live document keeps its clips, refs, solo and markers";
    EXPECT_TRUE(project.strip->isSoloed()) << "the live channel is still soloed";
}

// The strip's solo would silence a project started from the template.
TEST_F(ProjectTemplatesTest, ASoloedChannelIsSavedNotSoloed) {
    Project project(root);
    ASSERT_TRUE(save(project, "Quiet", false).ok());
    auto loaded = load(templates.getChildFile("Quiet.agsproj"));
    ASSERT_TRUE(loaded->result.ok);
    bool found = false;
    for (auto* node : loaded->graph.getNodes())
        if (auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor())) {
            found = true;
            EXPECT_FALSE(strip->isSoloed());
        }
    EXPECT_TRUE(found);
}

TEST_F(ProjectTemplatesTest, NamesAreCleanedRefusedOrAskedAboutWhenTaken) {
    Project project(root);
    EXPECT_EQ(save(project, "   ", false).status, TemplateSaveStatus::InvalidName);
    EXPECT_EQ(save(project, "..", false).status, TemplateSaveStatus::InvalidName);
    EXPECT_EQ(save(project, "///", false).status, TemplateSaveStatus::InvalidName);
    EXPECT_FALSE(templates.exists() && templates.getNumberOfChildFiles(juce::File::findFilesAndDirectories) > 0)
        << "a refused name writes nothing";

    const auto traversal = save(project, "../escape", false);
    ASSERT_TRUE(traversal.ok());
    EXPECT_FALSE(root.getChildFile("escape.agsproj").exists());
    EXPECT_EQ(ProjectTemplates::fileForName(templates, "../escape").getParentDirectory(), templates);

    const juce::String longName = juce::String::repeatedString("x", 200);
    ASSERT_TRUE(save(project, longName, false).ok());
    EXPECT_EQ(ProjectTemplates::sanitiseName(longName).length(), ProjectTemplates::kMaxNameLength);

    ASSERT_TRUE(save(project, "Twice", false).ok());
    const auto taken = save(project, "Twice", true);
    EXPECT_EQ(taken.status, TemplateSaveStatus::NameTaken);
    auto old = load(templates.getChildFile("Twice.agsproj"));
    EXPECT_TRUE(old->timeline.getTracks()[0].clips.empty()) << "a taken name leaves the old template alone";
    ASSERT_TRUE(save(project, "Twice", true, true).ok());
    auto replaced = load(templates.getChildFile("Twice.agsproj"));
    EXPECT_EQ(replaced->timeline.getTracks()[0].clips.size(), 1u) << "Replace swaps in the new one";
}

TEST_F(ProjectTemplatesTest, TheListIsSortedAndSkipsWhatIsNotATemplate) {
    Project project(root);
    ASSERT_TRUE(save(project, "bravo", true).ok());
    ASSERT_TRUE(save(project, "Alpha", false).ok());
    templates.getChildFile("stray.txt").create();
    templates.getChildFile("Not a bundle.agsproj").createDirectory();
    templates.getChildFile(".saving-half").createDirectory();

    const auto list = ProjectTemplates::list(templates);
    ASSERT_EQ(list.size(), 2);
    EXPECT_EQ(list[0].name, "Alpha");
    EXPECT_FALSE(list[0].hasClips);
    EXPECT_EQ(list[0].trackCount, 2);
    EXPECT_DOUBLE_EQ(list[0].bpm, 97.0);
    EXPECT_EQ(list[1].name, "bravo");
    EXPECT_TRUE(list[1].hasClips);
}

// A new project from a Keep clips template plays its audio from Recordings/ until its first save adopts it.
TEST_F(ProjectTemplatesTest, StagingMovesTheKeptAudioToRecordingsForAnUntitledProject) {
    Project project(root);
    ASSERT_TRUE(save(project, "Kit", true).ok());
    const auto bundle = templates.getChildFile("Kit.agsproj");
    auto loaded = load(bundle);
    ASSERT_TRUE(loaded->result.ok);
    const auto recordings = root.getChildFile("Recordings");
    EXPECT_EQ(ProjectTemplates::stageClipAudio(loaded->timeline, bundle, recordings), 1);
    const auto ref = loaded->timeline.getTracks()[1].clips[0].assetRef;
    EXPECT_TRUE(ref.startsWith("Recordings/")) << ref.toStdString();
    EXPECT_TRUE(root.getChildFile(ref).existsAsFile());
    EXPECT_TRUE(bundle.getChildFile("Audio/tone.wav").existsAsFile()) << "the template keeps its own copy";
}
