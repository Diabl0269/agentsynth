// "Render to audio track" end to end through MainComponent (docs/timeline/render-to-audio.md): the render runs on the
// message thread behind its timer, the files land in the project like takes, and ONE undo step adds the audio tracks
// and mutes what they replace. The null test proves the point of the feature: the rendered track is not heard
// differently from the source it replaces.

#include "../../Timeline/AudioClipPlaybackRig.h"
#include "../../Timeline/TakeFileTestHelpers.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/TimelineAudition.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/MainComponentRenderToAudio.h"
#include "MainComponent/ToastHost.h"
#include "Mixer/FreezeChain.h"
#include "Mixer/TrackChannelLink.h"
#include "ProjectBundle.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/PeaksFile.h"
#include "Timeline/TrackFolders.h"
#include "Transport/BounceExporter.h"
#include "Transport/StemSession.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

using synth::test::readTakeWav;
using synth::ui::RenderSpan;

class MinimalProviderRT : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "RenderMock"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"mock-model"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        if (callback)
            callback(AIResponse{true, "Mock response.", {}, {}});
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "mock-model";
    int requestTimeoutMs = 240000;
};

// Delivers a key the way JUCE does: to the focused component, then up its parents until one handles it.
bool dispatchKeyFrom(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* component = &focused; component != nullptr; component = component->getParentComponent())
        if (component->keyPressed(key))
            return true;
    return false;
}

} // namespace

class RenderToAudioTest : public ::testing::Test {
protected:
    void resetKeys() {
        juce::ApplicationProperties props;
        props.setStorageParameters(synth::userSettingsOptions());
        if (auto* s = props.getUserSettings()) {
            s->setValue("librarySidebarVisible", "1");
            s->setValue("aiPanelVisible", "0");
            s->setValue("minimapVisible", "1");
            s->setValue("bottomDockVisible", "0");
            s->setValue("timelineCountInBars", 0);
            s->saveIfNeeded();
        }
    }

    void SetUp() override {
        resetKeys();
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(false);
        bundleDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("agentsynth_render_audio_" + juce::Uuid().toString() + ".agsproj");
        bundleDir.deleteRecursively();
        mc = std::make_unique<MainComponent>(std::make_unique<MinimalProviderRT>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->getGraphEditor().newPatch();
        mc->getGraphEditor().addModuleAtCanvasPosition("Poly MIDI", {200, 200}, {});
    }
    void TearDown() override {
        mc.reset();
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(true);
        resetKeys();
        bundleDir.deleteRecursively();
        for (const auto& file : recordingsToClean)
            file.deleteFile();
    }

    // An Oscillator instrument track holding one clip over beats 0..8 with two notes, so the render has sound and gaps.
    synth::TrackId addLead(int firstPitch = 60) {
        auto& doc = mc->getTimelineDoc();
        const auto before = doc.getTracks().size();
        mc->simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
        EXPECT_EQ(doc.getTracks().size(), before + 1);
        const auto track = doc.getTracks().back().id;
        const auto clip = doc.addClip(track, 0.0, 8.0, "Riff");
        for (const double beat : {0.0, 4.0}) {
            synth::MidiNote note;
            note.startBeat = beat;
            note.lengthBeats = 2.0;
            note.pitch = firstPitch + (beat > 0.0 ? 7 : 0);
            EXPECT_TRUE(doc.addNote(clip, note).isValid());
        }
        return track;
    }

    // The null test at the rate the engine was last prepared at (a device's rate, when one was open).
    void checkNullTest(double engineRate);

    // Starts a render and pumps the message loop until it and its commit are done.
    bool render(const std::vector<RenderSpan>& spans) {
        if (!MainComponentRenderToAudio::request(*mc, spans))
            return false;
        const auto deadline = juce::Time::getMillisecondCounter() + 60000;
        while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        return MainComponentRenderToAudio::isIdleForTest(*mc);
    }

    int stripCount() { return (int)synth::collectStemStrips(mc->getAudioEngine().getGraph()).size(); }
    ChannelStripModule* stripOf(synth::TrackId track) {
        const auto link = synth::resolveTrackChannelLink(mc->getAudioEngine().getGraph(), mc->getTimelineDoc(), track);
        auto* node = link.hasChannel ? mc->getAudioEngine().getGraph().getNodeForId(link.stripId) : nullptr;
        return node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    }
    static void setParam(juce::AudioProcessor& processor, const juce::String& id, float value) {
        for (auto* p : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
                if (ranged->getParameterID() == id)
                    ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
    }
    juce::String status() { return mc->getStatusBar().getTransientMessageForTest(); }
    // A refusal is a warning toast over the timeline, never a status-bar line (docs/timeline/freeze.md).
    juce::String refusal() {
        EXPECT_EQ(mc->getToastHostForTest().view().getSeverityForTest(), synth::ui::ToastComponent::Severity::warning);
        return mc->getToastHostForTest().view().getMessageForTest();
    }

    // ---- Freeze (docs/timeline/freeze.md) ----
    void pumpUntilIdle() {
        const auto deadline = juce::Time::getMillisecondCounter() + 60000;
        while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    }
    bool freeze(synth::TrackId track) {
        if (!MainComponentRenderToAudio::freezeTrack(*mc, track))
            return false;
        pumpUntilIdle();
        return MainComponentRenderToAudio::isIdleForTest(*mc);
    }
    bool isFrozen(synth::TrackId track) { return mc->getTimelineDoc().getTrack(track)->freeze.active(); }
    // True when every module in the track's chain renders nothing: a block full of ones comes out as silence.
    bool chainIsOff(synth::TrackId track) {
        const auto chain = synth::resolveFreezeChain(mc->getAudioEngine().getGraph(), mc->getTimelineDoc(), track);
        if (!chain.ok() || chain.nodes.empty())
            return false;
        for (const auto id : chain.nodes) {
            auto* node = mc->getAudioEngine().getGraph().getNodeForId(id);
            auto* processor = node != nullptr ? node->getProcessor() : nullptr;
            if (processor == nullptr)
                return false;
            juce::AudioBuffer<float> block(
                juce::jmax(2, processor->getTotalNumInputChannels(), processor->getTotalNumOutputChannels()), 64);
            for (int ch = 0; ch < block.getNumChannels(); ++ch)
                juce::FloatVectorOperations::fill(block.getWritePointer(ch), 1.0f, 64);
            juce::MidiBuffer midi;
            processor->processBlock(block, midi);
            // An input above the outputs may be another module's buffer, so it is left as it came.
            for (int ch = 0; ch < processor->getTotalNumOutputChannels(); ++ch)
                if (block.getMagnitude(ch, 0, 64) != 0.0f)
                    return false;
        }
        return true;
    }
    synth::test::TakeWav bounceMaster(double sampleRate, const juce::String& name) {
        synth::BounceOptions options;
        options.startBeat = 0.0;
        options.endBeat = 8.0;
        options.tailSeconds = 1.5; // past the last note, so a release ringing out is compared too
        options.sampleRate = sampleRate;
        options.bitDepth = 32;
        const auto file = bundleDir.getSiblingFile(bundleDir.getFileName() + "_" + name + ".wav");
        const auto result = synth::BounceExporter::bounce(mc->getAudioEngine(), file, options);
        EXPECT_TRUE(result.ok) << result.message;
        EXPECT_EQ(result.streamDropouts, 0) << "the streamed copy was ready for every block";
        auto wav = readTakeWav(file);
        file.deleteFile();
        return wav;
    }
    static double residualDb(const synth::test::TakeWav& a, const synth::test::TakeWav& b) {
        float diff = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < (int)std::min(a.lengthInSamples, b.lengthInSamples); ++i)
                diff = std::max(diff, std::abs(a.audio.getSample(ch, i) - b.audio.getSample(ch, i)));
        return diff > 0.0f ? 20.0 * std::log10((double)diff) : -200.0;
    }
    static float peakOf(const synth::test::TakeWav& wav) {
        float peak = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            peak = std::max(peak, wav.audio.getMagnitude(ch, 0, (int)wav.lengthInSamples));
        return peak;
    }
    void checkFrozenSoundsLive(double engineRate);

    std::unique_ptr<MainComponent> mc;
    juce::File bundleDir;
    std::vector<juce::File> recordingsToClean;
};

TEST_F(RenderToAudioTest, AddsTheTrackRightBelowItsSourceAsOneUndoStep) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    const auto leadName = doc.getTrack(lead)->name;
    const auto leadColour = doc.getTrack(lead)->colourArgb;
    const int strips = stripCount();
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(render({{lead, 2.0, 6.0}}));
    EXPECT_EQ(status(), "Rendered 1 track to audio");

    ASSERT_EQ(doc.getTracks().size(), 2u);
    const auto& rendered = doc.getTracks()[1];
    EXPECT_EQ(rendered.kind, synth::TrackKind::Audio);
    EXPECT_EQ(rendered.name, leadName + " audio");
    EXPECT_EQ(rendered.colourArgb, leadColour);
    EXPECT_EQ(rendered.audioInput.kind, synth::AudioInputChoice::Kind::None);
    ASSERT_EQ(rendered.clips.size(), 1u);
    const auto& clip = rendered.clips[0];
    EXPECT_DOUBLE_EQ(clip.startBeat, 2.0);
    EXPECT_DOUBLE_EQ(clip.lengthBeats, 4.0);
    EXPECT_EQ(clip.name, leadName);
    EXPECT_EQ(clip.assetRef, "Audio/render-1.wav");
    EXPECT_DOUBLE_EQ(clip.sourceStartSeconds, 0.0);
    EXPECT_EQ(stripCount(), strips + 1) << "the new track has its own mixer channel";

    const auto wav = readTakeWav(bundleDir.getChildFile(clip.assetRef));
    ASSERT_TRUE(wav.ok);
    EXPECT_EQ(wav.numChannels, 2);
    const double secondsPerBeat = 0.5; // 120 bpm
    EXPECT_GE(wav.lengthInSamples, (juce::int64)((4.0 * secondsPerBeat + 2.0) * wav.sampleRate - 1024))
        << "the 2 second tail is in the file past the clip's end";
    synth::PeaksFile::Data peaks;
    EXPECT_TRUE(synth::PeaksFile::read(bundleDir.getChildFile("Peaks/render-1.agpk"), peaks))
        << "the waveform draws at once";
    EXPECT_FALSE(peaks.buckets.empty());

    // The source is split at both edges and what lies inside is muted.
    const auto& sourceClips = doc.getTrack(lead)->clips;
    ASSERT_EQ(sourceClips.size(), 3u);
    int muted = 0;
    for (const auto& each : sourceClips) {
        const bool inside = each.startBeat >= 2.0 && each.startBeat + each.lengthBeats <= 6.0;
        EXPECT_EQ(each.muted, inside) << "clip at " << each.startBeat;
        muted += each.muted ? 1 : 0;
    }
    EXPECT_EQ(muted, 1);

    mc->simulateUndoClick();
    EXPECT_EQ(doc.getTracks().size(), 1u);
    EXPECT_EQ(doc.getTrack(lead)->clips.size(), 1u) << "undo un-splits the source";
    EXPECT_FALSE(doc.getTrack(lead)->clips[0].muted);
    EXPECT_EQ(stripCount(), strips) << "and removes the new channel";
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "the whole render was ONE undo step";

    mc->simulateRedoClick();
    EXPECT_EQ(doc.getTracks().size(), 2u);
    EXPECT_EQ(doc.getTrack(lead)->clips.size(), 3u);
    EXPECT_EQ(stripCount(), strips + 1);
}

// Regression test for FRO3333: the source was split at the render's average tempo, so what was left read the wrong
// audio.
TEST_F(RenderToAudioTest, UnderATempoChangeTheSourceKeepsItsAudioAroundTheRender) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    auto& transport = mc->getAudioEngine().getTransport();
    ASSERT_TRUE(transport.setTimeSignature(1, 4)); // one beat a bar, so the change can fall on beat 1
    synth::TempoChangeList changes;
    changes.items[0].bar = 1;
    changes.items[0].bpm = 60.0;
    changes.count = 1;
    ASSERT_TRUE(transport.setTempoChanges(changes));
    mc->simulateAddAudioTrackClick();
    auto& doc = mc->getTimelineDoc();
    const auto track = doc.getTracks().back().id;
    const auto wav = bundleDir.getSiblingFile(bundleDir.getFileName() + "_tempo.wav");
    recordingsToClean.push_back(wav);
    ASSERT_TRUE(audio_clip_rig::writeSourceWav(wav, 6 * (juce::int64)audio_clip_rig::kSampleRate));
    mc->importAudioFileToClipForTest(track, 0.0, wav);
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 1u);
    ASSERT_TRUE(doc.resizeClip(doc.getTrack(track)->clips.front().id, 5.0));

    ASSERT_TRUE(render({{track, 2.0, 3.0}})) << status();
    ASSERT_EQ(doc.getTrack(track)->clips.size(), 3u);
    for (const auto& clip : doc.getTrack(track)->clips)
        EXPECT_NEAR(clip.sourceStartSeconds, transport.getTempoMap().secondsFromBeat(clip.startBeat), 1.0e-9)
            << "beat " << clip.startBeat;
}

TEST_F(RenderToAudioTest, ADropPutsTheRenderOnThatAudioTrackAsOneUndoStep) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    const auto target = doc.addTrack(synth::TrackKind::Audio, "Takes");
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(render({{lead, 0.0, 8.0, target, 12.0}}));
    EXPECT_EQ(status(), "Rendered to Takes");
    ASSERT_EQ(doc.getTracks().size(), 2u) << "no new track";
    ASSERT_EQ(doc.getTrack(target)->clips.size(), 1u);
    const auto& clip = doc.getTrack(target)->clips[0];
    EXPECT_DOUBLE_EQ(clip.startBeat, 12.0);
    EXPECT_DOUBLE_EQ(clip.lengthBeats, 8.0);
    EXPECT_TRUE(clip.assetRef.isNotEmpty());
    EXPECT_TRUE(doc.getTrack(lead)->clips[0].muted) << "the source is kept and muted";

    mc->simulateUndoClick();
    EXPECT_TRUE(doc.getTrack(target)->clips.empty());
    EXPECT_FALSE(doc.getTrack(lead)->clips[0].muted);
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "the drop was ONE undo step";
}

TEST_F(RenderToAudioTest, ARangeOverTwoTracksMakesATrackUnderEachSource) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto a = addLead(60);
    const auto b = addLead(64);
    auto& doc = mc->getTimelineDoc();
    ASSERT_TRUE(render({{a, 0.0, 8.0}, {b, 0.0, 8.0}}));
    EXPECT_EQ(status(), "Rendered 2 tracks to audio");

    ASSERT_EQ(doc.getTracks().size(), 4u);
    EXPECT_EQ(doc.getTracks()[0].id, a);
    EXPECT_EQ(doc.getTracks()[1].name, doc.getTracks()[0].name + " audio");
    EXPECT_EQ(doc.getTracks()[2].id, b);
    EXPECT_EQ(doc.getTracks()[3].name, doc.getTracks()[2].name + " audio");
    EXPECT_NE(doc.getTracks()[1].clips[0].assetRef, doc.getTracks()[3].clips[0].assetRef);
}

TEST_F(RenderToAudioTest, ATrackWithoutAMixerChannelIsSkippedAndNoneLeftRefuses) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    const auto loose = doc.addTrack(synth::TrackKind::Midi, "Loose");
    EXPECT_EQ(MainComponentRenderToAudio::renderableTracks(*mc, {lead, loose}), std::vector<synth::TrackId>{lead});
    EXPECT_TRUE(MainComponentRenderToAudio::renderableTracks(*mc, {loose}).empty());

    EXPECT_FALSE(MainComponentRenderToAudio::request(*mc, {{loose, 0.0, 4.0}}));
    EXPECT_EQ(refusal(), "Nothing to render: no track in the selection has a mixer channel");
    EXPECT_TRUE(MainComponentRenderToAudio::isIdleForTest(*mc));
    EXPECT_EQ(doc.getTracks().size(), 2u);

    ASSERT_TRUE(render({{lead, 0.0, 4.0}, {loose, 0.0, 4.0}}));
    EXPECT_EQ(status(), "Rendered 1 track to audio") << "the channel-less track is skipped";
}

TEST_F(RenderToAudioTest, IsRefusedWhileRecording) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    ASSERT_TRUE(mc->getTimelineDoc().setTrackArmed(lead, true));
    mc->getTimelinePanel().getTransportBar().getRecordButton().onClick();
    ASSERT_TRUE(mc->isRecordingActiveForTest());

    EXPECT_FALSE(MainComponentRenderToAudio::request(*mc, {{lead, 0.0, 4.0}}));
    EXPECT_EQ(refusal(), "Can't render to audio while recording");
    EXPECT_EQ(mc->getTimelineDoc().getTracks().size(), 1u);
    mc->getTimelinePanel().getTransportBar().getRecordButton().onClick();
}

TEST_F(RenderToAudioTest, IsRefusedWhileAnotherRenderRuns) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    ASSERT_TRUE(MainComponentRenderToAudio::request(*mc, {{lead, 0.0, 8.0}}));
    EXPECT_FALSE(MainComponentRenderToAudio::isIdleForTest(*mc))
        << "autosave, export and graph edits see the same busy flag as an export";
    EXPECT_FALSE(MainComponentRenderToAudio::request(*mc, {{lead, 0.0, 8.0}}));
    EXPECT_EQ(refusal(), "Can't render to audio while an export or another render is running");
    MainComponentRenderToAudio::cancelForTest(*mc);
    const auto deadline = juce::Time::getMillisecondCounter() + 30000;
    while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    EXPECT_TRUE(MainComponentRenderToAudio::isIdleForTest(*mc));
}

TEST_F(RenderToAudioTest, CancelAddsNothingLeavesNoFilesAndRestoresTheMute) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    strip->setMuted(true);
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(MainComponentRenderToAudio::request(*mc, {{lead, 0.0, 8.0}}));
    MainComponentRenderToAudio::cancelForTest(*mc);
    const auto deadline = juce::Time::getMillisecondCounter() + 30000;
    while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);

    EXPECT_EQ(status(), "Render cancelled");
    EXPECT_EQ(mc->getTimelineDoc().getTracks().size(), 1u);
    EXPECT_FALSE(mc->getUndoManager().canUndo());
    EXPECT_TRUE(strip->isMuted()) << "the source's mute is back";
    EXPECT_EQ(strip->getLiveTapBuffer(), nullptr);
    EXPECT_EQ(bundleDir.getChildFile("Audio").findChildFiles(juce::File::findFiles, false, "render-*").size(), 0);
}

TEST_F(RenderToAudioTest, AMutedSourceRendersItsSoundAndStaysMuted) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    strip->setMuted(true);

    ASSERT_TRUE(render({{lead, 0.0, 8.0}}));
    const auto wav = readTakeWav(bundleDir.getChildFile("Audio/render-1.wav"));
    ASSERT_TRUE(wav.ok);
    EXPECT_GT(wav.audio.getMagnitude(0, 0, (int)wav.lengthInSamples), 0.01f)
        << "the muted source is heard in the render";
    EXPECT_TRUE(strip->isMuted());
}

TEST_F(RenderToAudioTest, AnUnsavedProjectRendersIntoRecordingsAndTheFirstSaveAdoptsIt) {
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    ASSERT_TRUE(render({{lead, 0.0, 4.0}}));
    const auto ref = doc.getTracks()[1].clips[0].assetRef;
    EXPECT_TRUE(ref.startsWith("Recordings/render-")) << ref;
    const auto recorded = synth::userSettingsRootDirectory().getChildFile(ref);
    recordingsToClean = {recorded, recorded.withFileExtension("agpk")};
    EXPECT_TRUE(recorded.existsAsFile());
    EXPECT_TRUE(recorded.withFileExtension("agpk").existsAsFile());

    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto adopted = doc.getTracks()[1].clips[0].assetRef;
    EXPECT_TRUE(adopted.startsWith("Audio/render-")) << adopted;
    EXPECT_TRUE(bundleDir.getChildFile(adopted).existsAsFile());
    EXPECT_TRUE(bundleDir.getChildFile("Peaks")
                    .getChildFile(juce::File(adopted).getFileNameWithoutExtension() + ".agpk")
                    .existsAsFile());
}

TEST_F(RenderToAudioTest, ASavedAndReloadedProjectRestoresTheRenderedTrackAndItsChannel) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    ASSERT_TRUE(render({{lead, 2.0, 6.0}}));
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    ASSERT_TRUE(mc->openProjectForTest(bundleDir));

    auto& doc = mc->getTimelineDoc();
    ASSERT_EQ(doc.getTracks().size(), 2u);
    const auto& rendered = doc.getTracks()[1];
    EXPECT_EQ(rendered.kind, synth::TrackKind::Audio);
    ASSERT_EQ(rendered.clips.size(), 1u);
    EXPECT_EQ(rendered.clips[0].assetRef, "Audio/render-1.wav");
    EXPECT_TRUE(bundleDir.getChildFile(rendered.clips[0].assetRef).existsAsFile());
    EXPECT_TRUE(synth::resolveTrackChannelLink(mc->getAudioEngine().getGraph(), doc, rendered.id).hasChannel)
        << "the macro-boxed channel came back with the track";
    int muted = 0;
    for (const auto& clip : doc.getTracks()[0].clips)
        muted += clip.muted ? 1 : 0;
    EXPECT_EQ(muted, 1) << "the source's muted clip came back";
}

TEST_F(RenderToAudioTest, TheShortcutTriggersTheSameRender) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& lane = mc->getTimelinePanel().getClipLaneArea();
    lane.setRange(lead, 2.0, lead, 6.0);
    ASSERT_TRUE(dispatchKeyFrom(lane, ShortcutManager().getBinding("timelineRenderToAudioTrack")));
    const auto deadline = juce::Time::getMillisecondCounter() + 60000;
    while (!MainComponentRenderToAudio::isIdleForTest(*mc) && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    EXPECT_EQ(status(), "Rendered 1 track to audio");
    EXPECT_EQ(mc->getTimelineDoc().getTracks().size(), 2u);
}

// The null test: the rendered track is not heard differently from the source it replaces. The same bars are bounced
// twice through the master, once with the source playing and the rendered track muted, once the way the command leaves
// the project (source clips muted, rendered track playing); the difference must vanish under -60 dBFS.
void RenderToAudioTest::checkNullTest(double engineRate) {
    mc->getAudioEngine().prepareForHost(engineRate, 512, 0, 2);
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    setParam(*strip, "gain", -4.0f); // the render includes the channel's fader and pan
    setParam(*strip, "pan", 0.3f);

    ASSERT_TRUE(render({{lead, 0.0, 8.0}}));
    auto& doc = mc->getTimelineDoc();
    ASSERT_EQ(doc.getTracks().size(), 2u);
    const auto rendered = doc.getTracks()[1].id;

    const auto renderedWav = readTakeWav(bundleDir.getChildFile(doc.getTracks()[1].clips[0].assetRef));
    ASSERT_TRUE(renderedWav.ok);
    synth::BounceOptions options;
    options.startBeat = 0.0;
    options.endBeat = 8.0;
    options.sampleRate = renderedWav.sampleRate; // the rate the render used
    options.bitDepth = 32;
    const auto bounce = [&](const juce::String& name) {
        const auto file = bundleDir.getSiblingFile(bundleDir.getFileName() + "_" + name + ".wav");
        const auto result = synth::BounceExporter::bounce(mc->getAudioEngine(), file, options);
        EXPECT_TRUE(result.ok) << result.message;
        EXPECT_EQ(result.streamDropouts, 0) << "the streamed clip was ready for every block";
        auto wav = readTakeWav(file);
        file.deleteFile();
        return wav;
    };
    // The rendered clip fades its first and last 4 ms where the render is not silent there (the note at beat 0 sounds
    // from the first sample), so those windows are the fade, not what the null compares.
    const int fadeWindow = (int)std::lround(0.005 * renderedWav.sampleRate);
    const auto peakDifference = [fadeWindow](const synth::test::TakeWav& a, const synth::test::TakeWav& b) {
        float diff = 0.0f;
        const int length = (int)std::min(a.lengthInSamples, b.lengthInSamples);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = fadeWindow; i < length - fadeWindow; ++i)
                diff = std::max(diff, std::abs(a.audio.getSample(ch, i) - b.audio.getSample(ch, i)));
        return diff > 0.0f ? 20.0 * std::log10((double)diff) : -200.0;
    };

    const auto heardAsRendered = bounce("rendered"); // the project as the command left it
    ASSERT_TRUE(heardAsRendered.ok);

    ASSERT_TRUE(doc.setTrackMuted(rendered, true));
    for (const auto& clip : doc.getTrack(doc.getTracks()[0].id)->clips)
        doc.setClipMuted(clip.id, false);
    const auto heardAsSource = bounce("source");
    ASSERT_TRUE(heardAsSource.ok);
    ASSERT_EQ(heardAsRendered.lengthInSamples, heardAsSource.lengthInSamples);

    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        peak = std::max(peak, heardAsSource.audio.getMagnitude(ch, 0, (int)heardAsSource.lengthInSamples));
    const double residualDb = peakDifference(heardAsSource, heardAsRendered);
    std::printf("[ NULL TEST ] source peak %.4f, residual peak %.2f dBFS\n", (double)peak, residualDb);
    RecordProperty("residual_dbfs", std::to_string(residualDb));
    EXPECT_GT(peak, 0.05f) << "the source is audible, so a null means something";
    EXPECT_LT(residualDb, -60.0);

    // Positive control: with both the source and the rendered track playing the two bounces differ, so the mutes
    // above really reached the audio thread and the null is not two identical renders.
    ASSERT_TRUE(doc.setTrackMuted(rendered, false));
    const auto bothPlaying = bounce("both");
    ASSERT_TRUE(bothPlaying.ok);
    EXPECT_GT(peakDifference(heardAsSource, bothPlaying), -20.0);
}

// The engine's rate is the device's when one is open (44.1 and 48 kHz are the common ones), and the render and the
// bounces run at it; no pass may start from the leftovers of an earlier one at any of them.
TEST_F(RenderToAudioTest, NullTestTheRenderedTrackSoundsLikeTheSourceItReplaces) { checkNullTest(44100.0); }

TEST_F(RenderToAudioTest, NullTestHoldsAtAnEngineRateOf48kHz) { checkNullTest(48000.0); }

// Parallel test shards (and a second app instance) share one temp directory: a scratch folder that was merely checked
// as free was handed out twice, and the first render to finish deleted the second one's half-written file.
// ---- Freeze ----

TEST_F(RenderToAudioTest, FreezeKeepsTheTrackAndItsClipsPlaysACopyAndIsOneUndoStep) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    const auto before = juce::JSON::toString(doc.toVar());
    const int strips = stripCount();
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(freeze(lead));
    EXPECT_EQ(status(), "Froze " + doc.getTrack(lead)->name);
    ASSERT_TRUE(isFrozen(lead));
    const auto& freezeState = doc.getTrack(lead)->freeze;
    EXPECT_EQ(freezeState.assetRef, "Audio/freeze-1.wav");
    EXPECT_DOUBLE_EQ(freezeState.startBeat, 0.0);
    EXPECT_NEAR(freezeState.lengthBeats, 8.0 + 2.0 / 0.5, 1e-9) << "the span and the 2 second tail, at 120 bpm";
    EXPECT_DOUBLE_EQ(freezeState.bpm, 120.0);
    EXPECT_TRUE(bundleDir.getChildFile(freezeState.assetRef).existsAsFile());

    EXPECT_EQ(doc.getTracks().size(), 1u) << "no new track: the freeze lives on the track";
    EXPECT_EQ(stripCount(), strips) << "and no new channel";
    EXPECT_EQ(doc.getTrack(lead)->clips.size(), 1u) << "the clips are not split or muted";
    EXPECT_FALSE(doc.getTrack(lead)->clips[0].muted);
    EXPECT_TRUE(strip->isFrozenPlaybackEnabled()) << "the strip plays the copy";
    EXPECT_TRUE(chainIsOff(lead)) << "and the instrument and inserts do no work";
    EXPECT_EQ(strip->getInputTapBuffer(), nullptr) << "the render let go of its tap";

    mc->simulateUndoClick();
    EXPECT_FALSE(isFrozen(lead));
    EXPECT_FALSE(strip->isFrozenPlaybackEnabled());
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "the whole freeze was ONE undo step";
    EXPECT_EQ(juce::JSON::toString(doc.toVar()), before) << "undo returns the track exactly as it was";

    mc->simulateRedoClick();
    EXPECT_TRUE(isFrozen(lead));
    EXPECT_TRUE(strip->isFrozenPlaybackEnabled());
    EXPECT_TRUE(chainIsOff(lead));
}

TEST_F(RenderToAudioTest, UnfreezeIsOneUndoStepAndBringsTheLiveChainBack) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    ASSERT_TRUE(freeze(lead));
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(MainComponentRenderToAudio::unfreezeTrack(*mc, lead));
    EXPECT_EQ(status(), "Unfroze " + mc->getTimelineDoc().getTrack(lead)->name);
    EXPECT_FALSE(isFrozen(lead));
    EXPECT_FALSE(strip->isFrozenPlaybackEnabled());
    EXPECT_FALSE(chainIsOff(lead)) << "the chain renders again";
    EXPECT_TRUE(mc->getTimelineDoc().moveClip(mc->getTimelineDoc().getTrack(lead)->clips[0].id, 1.0))
        << "and the track is editable";
    EXPECT_FALSE(MainComponentRenderToAudio::unfreezeTrack(*mc, lead)) << "nothing left to unfreeze";

    mc->getUndoManager().clearUndoHistory();
    ASSERT_TRUE(MainComponentRenderToAudio::unfreezeTrack(*mc, lead) == false);
}

// The point of freezing: the copy is not heard differently from the live track, with the fader and pan still live. The
// same bars are bounced through the master live, then frozen (equal), then frozen with the fader moved against the live
// track at the same fader setting (equal again, so the fader acts on the copy exactly as it acts on the instrument).
void RenderToAudioTest::checkFrozenSoundsLive(double engineRate) {
    mc->getAudioEngine().prepareForHost(engineRate, 512, 0, 2);
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    setParam(*strip, "gain", -4.0f);
    setParam(*strip, "pan", 0.3f);

    const auto live = bounceMaster(engineRate, "live");
    ASSERT_TRUE(live.ok);
    ASSERT_GT(peakOf(live), 0.05f) << "the track is audible, so a null means something";

    ASSERT_TRUE(freeze(lead));
    const auto frozen = bounceMaster(engineRate, "frozen");
    ASSERT_TRUE(frozen.ok);
    ASSERT_EQ(live.lengthInSamples, frozen.lengthInSamples);
    const double nullDb = residualDb(live, frozen);
    std::printf("[ FREEZE NULL ] live peak %.4f, residual peak %.2f dBFS\n", (double)peakOf(live), nullDb);
    RecordProperty("residual_dbfs", std::to_string(nullDb));
    EXPECT_LT(nullDb, -60.0);

    setParam(*strip, "gain", -12.0f);
    setParam(*strip, "pan", -0.5f);
    const auto frozenMoved = bounceMaster(engineRate, "frozen-moved");
    ASSERT_TRUE(MainComponentRenderToAudio::unfreezeTrack(*mc, lead));
    const auto liveMoved = bounceMaster(engineRate, "live-moved");
    EXPECT_LT(residualDb(liveMoved, frozenMoved), -60.0) << "the fader and pan still act on a frozen track";
    EXPECT_GT(residualDb(live, liveMoved), -40.0) << "positive control: the moves are audible, so that null is real";
}

TEST_F(RenderToAudioTest, FrozenTrackSoundsLikeTheLiveTrackAt44k) { checkFrozenSoundsLive(44100.0); }

TEST_F(RenderToAudioTest, FrozenTrackSoundsLikeTheLiveTrackAt48k) { checkFrozenSoundsLive(48000.0); }

TEST_F(RenderToAudioTest, ASavedAndReloadedFrozenProjectStillPlaysTheCopyAndStaysLocked) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    const auto live = bounceMaster(44100.0, "live");
    ASSERT_TRUE(freeze(lead));
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    ASSERT_TRUE(mc->openProjectForTest(bundleDir));

    auto& doc = mc->getTimelineDoc();
    ASSERT_EQ(doc.getTracks().size(), 1u);
    const auto reloaded = doc.getTracks()[0].id;
    ASSERT_TRUE(isFrozen(reloaded));
    EXPECT_EQ(doc.getTrack(reloaded)->freeze.assetRef, "Audio/freeze-1.wav");
    auto* strip = stripOf(reloaded);
    ASSERT_NE(strip, nullptr);
    EXPECT_TRUE(strip->isFrozenPlaybackEnabled()) << "a load derives the engine state from the doc";
    EXPECT_TRUE(chainIsOff(reloaded));
    EXPECT_FALSE(doc.moveClip(doc.getTrack(reloaded)->clips[0].id, 1.0)) << "the lock came back with the file";
    EXPECT_LT(residualDb(live, bounceMaster(44100.0, "reloaded")), -60.0);

    ASSERT_TRUE(MainComponentRenderToAudio::unfreezeTrack(*mc, reloaded));
    EXPECT_FALSE(isFrozen(reloaded));
}

TEST_F(RenderToAudioTest, AFrozenTrackWhoseFileIsMissingKeepsPlayingLive) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    ASSERT_TRUE(freeze(lead));
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    ASSERT_TRUE(bundleDir.getChildFile("Audio/freeze-1.wav").deleteFile());
    ASSERT_TRUE(mc->openProjectForTest(bundleDir));

    const auto reloaded = mc->getTimelineDoc().getTracks()[0].id;
    EXPECT_TRUE(isFrozen(reloaded)) << "the track still says frozen, and unfreezing works";
    auto* strip = stripOf(reloaded);
    ASSERT_NE(strip, nullptr);
    EXPECT_FALSE(strip->isFrozenPlaybackEnabled()) << "no copy to play, so the chain is not switched off";
    EXPECT_FALSE(chainIsOff(reloaded));
}

TEST_F(RenderToAudioTest, FreezeRefusesWithAPlainReasonAndStartsNothing) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    const auto name = doc.getTrack(lead)->name;
    const auto refused = [&](const juce::String& message) {
        EXPECT_FALSE(MainComponentRenderToAudio::freezeTrack(*mc, lead));
        EXPECT_EQ(refusal(), message);
        EXPECT_TRUE(MainComponentRenderToAudio::isIdleForTest(*mc)) << "no render was started";
        EXPECT_FALSE(isFrozen(lead));
    };

    ASSERT_TRUE(doc.setTrackMuted(lead, true));
    refused("Unmute " + name + " to freeze it");
    ASSERT_TRUE(doc.setTrackMuted(lead, false));

    const auto other = doc.addTrack(synth::TrackKind::Midi, "Other");
    ASSERT_TRUE(doc.setTrackSoloed(other, true));
    refused("Solo " + name + " or clear the solo to freeze it");
    ASSERT_TRUE(doc.setTrackSoloed(other, false));

    ASSERT_TRUE(doc.setTrackArmed(lead, true));
    refused("Disarm " + name + " to freeze it");
    ASSERT_TRUE(doc.setTrackArmed(lead, false));

    EXPECT_FALSE(MainComponentRenderToAudio::freezeTrack(*mc, other));
    EXPECT_EQ(refusal(), "Nothing to freeze: Other has no clips that play");

    ASSERT_TRUE(freeze(lead));
    EXPECT_FALSE(MainComponentRenderToAudio::freezeTrack(*mc, lead));
    EXPECT_EQ(refusal(), name + " is already frozen");
}

TEST_F(RenderToAudioTest, CancellingAFreezeLeavesTheTrackLiveAndNoFile) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    mc->getUndoManager().clearUndoHistory();
    ASSERT_TRUE(MainComponentRenderToAudio::freezeTrack(*mc, lead));
    MainComponentRenderToAudio::cancelForTest(*mc);
    pumpUntilIdle();
    EXPECT_EQ(status(), "Render cancelled");
    EXPECT_FALSE(isFrozen(lead));
    EXPECT_FALSE(mc->getUndoManager().canUndo());
    auto* strip = stripOf(lead);
    ASSERT_NE(strip, nullptr);
    EXPECT_EQ(strip->getInputTapBuffer(), nullptr);
    EXPECT_EQ(bundleDir.getChildFile("Audio").findChildFiles(juce::File::findFiles, false, "freeze-*").size(), 0);
}

TEST_F(RenderToAudioTest, AFolderMuteSilencesAFrozenMemberAndTheFolderUnmuteBringsItBack) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    auto& doc = mc->getTimelineDoc();
    const auto folder = doc.groupTracks({lead}, "Group", 0xff3366aa);
    ASSERT_TRUE(folder.isValid());
    ASSERT_TRUE(freeze(lead));
    ASSERT_TRUE(isFrozen(lead));

    const auto heard = bounceMaster(44100.0, "unmuted");
    EXPECT_GT(peakOf(heard), 0.05f);
    ASSERT_TRUE(doc.setTrackMuted(folder, true));
    const auto silent = bounceMaster(44100.0, "folder-muted");
    EXPECT_LT(peakOf(silent), 1.0e-4f) << "the folder's mute silences the frozen member";
    ASSERT_TRUE(doc.setTrackMuted(folder, false));
    EXPECT_LT(residualDb(heard, bounceMaster(44100.0, "unmuted-again")), -60.0);
}

TEST(RenderToAudioScratchTest, EachRenderGetsItsOwnExistingFolder) {
    const auto first = MainComponentRenderToAudio::makeScratchFolder();
    const auto second = MainComponentRenderToAudio::makeScratchFolder();
    EXPECT_TRUE(first.isDirectory());
    EXPECT_TRUE(second.isDirectory());
    EXPECT_NE(first, second);
    first.deleteRecursively();
    second.deleteRecursively();
}

// Regression test for FRO3268: Save As left a frozen track's audio behind, and the next freeze reused its file name.
TEST_F(RenderToAudioTest, SaveAsTakesTheFrozenAudioAlongAndTheNextFreezeGetsItsOwnFile) {
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto lead = addLead();
    ASSERT_TRUE(freeze(lead));
    ASSERT_TRUE(isFrozen(lead));

    const auto copyDir = bundleDir.getSiblingFile(bundleDir.getFileNameWithoutExtension() + "_copy.agsproj");
    EXPECT_TRUE(mc->saveProjectForTest(copyDir));
    auto& doc = mc->getTimelineDoc();
    const auto firstRef = doc.getTrack(lead)->freeze.assetRef;
    EXPECT_TRUE(copyDir.getChildFile(firstRef).existsAsFile()) << firstRef;

    const auto second = addLead(72);
    EXPECT_TRUE(freeze(second));
    EXPECT_TRUE(isFrozen(second));
    if (isFrozen(second))
        EXPECT_NE(doc.getTrack(second)->freeze.assetRef, firstRef) << "two frozen tracks never share a file";
    copyDir.deleteRecursively();
}

// Regression test for FRO3268: a first save left a frozen track's audio outside the project.
TEST_F(RenderToAudioTest, TheFirstSaveTakesAFrozenTracksAudioIntoTheProject) {
    const auto lead = addLead();
    ASSERT_TRUE(freeze(lead));
    ASSERT_TRUE(isFrozen(lead));
    auto& doc = mc->getTimelineDoc();
    const auto recordedRef = doc.getTrack(lead)->freeze.assetRef;
    ASSERT_TRUE(recordedRef.startsWith("Recordings/")) << recordedRef;
    const auto recorded = synth::userSettingsRootDirectory().getChildFile(recordedRef);
    recordingsToClean = {recorded, recorded.withFileExtension("agpk")};

    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));

    const auto adopted = doc.getTrack(lead)->freeze.assetRef;
    EXPECT_TRUE(adopted.startsWith("Audio/")) << adopted;
    EXPECT_TRUE(bundleDir.getChildFile(adopted).existsAsFile()) << adopted;
}

// A change being tried out in a clip editor's panel (docs/architecture/timeline.md#trying-an-edit-out) is never
// printed.
TEST_F(RenderToAudioTest, AFreezeHoldsTheClipsOwnNotesWhileAChangeIsTriedOut) {
    const auto track = addLead();
    ASSERT_TRUE(mc->saveProjectForTest(bundleDir));
    const auto second = mc->getTimelineDoc().getTrack(track)->clips.front().notes.back().id;
    const auto later = std::make_shared<const synth::TimelineEdit>(
        [second](synth::TimelineDoc& doc) { doc.moveNote(second, 6.0, 67); });
    mc->getTimelinePanel().getPianoRoll().onTryEdit(later);
    ASSERT_DOUBLE_EQ(mc->getAudioEngine().getTimelineSnapshots().beginAudioBlock().notes.back().startBeat, 6.0);
    ASSERT_TRUE(freeze(track));
    const auto& frozen = mc->getTimelineDoc().getTrack(track)->freeze;
    ASSERT_TRUE(frozen.active());
    const auto wav = readTakeWav(bundleDir.getChildFile(frozen.assetRef));
    const auto loudestAt = [&](double beat) {
        const double samplesPerBeat = wav.sampleRate * 60.0 / frozen.bpm;
        return wav.audio.getMagnitude(0, (int)((beat - frozen.startBeat) * samplesPerBeat), (int)samplesPerBeat);
    };
    EXPECT_GT(loudestAt(4.5), 0.01f) << "the second note is where the clip has it";
    EXPECT_LT(loudestAt(7.0), 0.1f * loudestAt(4.5)) << "and not where it was tried out";
}
