#pragma once

// The audio take flow tests' rig: a MainComponent driven by a fake device whose every input carries its own level.

#include "../../FakeAudioIODevice.h"
#include "../../Timeline/TakeFileTestHelpers.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "MainComponent/QuitRequest.h"
#include "Modules/AudioInputModule.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UserSettings.h"
#include <gtest/gtest.h>
#include <vector>

namespace audio_takes_rig {

using synth::test::FakeAudioIODevice;
using synth::test::readTakeWav;
using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;

constexpr int kBlock = synth::test::kFakeDeviceBlockSize;
constexpr double kRate = synth::test::kFakeDeviceSampleRate;
constexpr int kRoundTrip = synth::test::kFakeDeviceInputLatency + synth::test::kFakeDeviceOutputLatency;

inline float levelOf(int input) { return 0.125f * (float)(input + 1); }

class MinimalProviderAT : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "AudioTakesMock"; }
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

inline synth::AudioInputChoice deviceInput(int firstChannel, int numChannels) {
    synth::AudioInputChoice choice;
    choice.kind = synth::AudioInputChoice::Kind::Device;
    choice.firstChannel = firstChannel;
    choice.numChannels = numChannels;
    return choice; // no device name: whatever device is open
}

inline synth::AudioInputChoice wholeMix() {
    synth::AudioInputChoice choice;
    choice.kind = synth::AudioInputChoice::Kind::WholeMix;
    return choice;
}

inline synth::AudioInputChoice trackInput(synth::TrackId source) {
    synth::AudioInputChoice choice;
    choice.kind = synth::AudioInputChoice::Kind::Track;
    choice.sourceTrack = source;
    return choice;
}

} // namespace audio_takes_rig

using namespace audio_takes_rig;

class AudioTakesFlowTest : public ::testing::Test {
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
        bundleDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                        .getChildFile("agentsynth_audio_takes_" + juce::Uuid().toString() + ".agsproj");
        bundleDir.deleteRecursively();
        mc = std::make_unique<MainComponent>(std::make_unique<MinimalProviderAT>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
    }
    void TearDown() override {
        if (device != nullptr)
            mc->getAudioEngine().audioDeviceStopped();
        mc.reset();
        resetKeys();
        bundleDir.deleteRecursively();
    }

    // Audio Input -> Audio Output, so a Whole mix take hears the input through the master.
    void buildInputPatch() {
        auto& graph = mc->getAudioEngine().getGraph();
        mc->getGraphEditor().detachAllModuleComponents();
        graph.clear();
        graph.setPlayConfigDetails(4, 2, kRate, kBlock);
        auto in = graph.addNode(std::make_unique<AudioInputModule>());
        auto out = graph.addNode(std::make_unique<IOProcessor>(IOProcessor::audioOutputNode));
        for (int channel = 0; channel < 2; ++channel)
            graph.addConnection({{in->nodeID, channel}, {out->nodeID, channel}});
    }

    void startDevice(int inputs) {
        device = std::make_unique<FakeAudioIODevice>(inputs, 2);
        mc->getAudioEngine().audioDeviceAboutToStart(device.get());
        numInputs = inputs;
    }

    void driveBlocks(int blocks) {
        std::vector<std::vector<float>> in((std::size_t)numInputs);
        std::vector<const float*> inputs;
        for (int channel = 0; channel < numInputs; ++channel) {
            in[(std::size_t)channel].assign((std::size_t)kBlock, levelOf(channel));
            inputs.push_back(in[(std::size_t)channel].data());
        }
        std::vector<float> outL((std::size_t)kBlock), outR((std::size_t)kBlock);
        float* outputs[] = {outL.data(), outR.data()};
        for (int block = 0; block < blocks; ++block)
            mc->getAudioEngine().audioDeviceIOCallbackWithContext(inputs.data(), numInputs, outputs, 2, kBlock, {});
    }

    synth::TrackId armedAudioTrack(const juce::String& name, const synth::AudioInputChoice& input) {
        auto& doc = mc->getTimelineDoc();
        const auto track = doc.addTrack(synth::TrackKind::Audio, name);
        EXPECT_TRUE(doc.setTrackAudioInput(track, input));
        EXPECT_TRUE(doc.setTrackArmed(track, true));
        return track;
    }

    // A Poly MIDI on an empty canvas, then an Oscillator instrument track whose clip holds one note on beat 1.
    synth::TrackId addInstrumentTrackPlayingOnBeatOne() {
        mc->getGraphEditor().newPatch();
        mc->getGraphEditor().addModuleAtCanvasPosition("Poly MIDI", {200, 200}, {});
        mc->simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
        auto& doc = mc->getTimelineDoc();
        EXPECT_EQ(doc.getTracks().size(), 1u);
        const auto lead = doc.getTracks().front().id;
        const auto clip = doc.addClip(lead, 0.0, 4.0, "Note");
        synth::MidiNote note;
        note.startBeat = 1.0;
        note.lengthBeats = 2.0;
        note.pitch = 69;
        EXPECT_TRUE(doc.addNote(clip, note).isValid());
        return lead;
    }

    void pressRecord() { mc->getTimelinePanel().getTransportBar().getRecordButton().onClick(); }

    // Quits the way Cmd+Q does, answering Save if asked, and returns how often it asked.
    int quitAnsweringSave(int& quits) {
        int asked = 0;
        mc->unsavedChangesPrompt = [&asked](const juce::String&,
                                            std::function<void(MainComponent::UnsavedChangesChoice)> onChoice) {
            ++asked;
            onChoice(MainComponent::UnsavedChangesChoice::Save);
        };
        synth::requestQuit(mc.get(), [&quits] { ++quits; });
        mc->unsavedChangesPrompt = nullptr;
        return asked;
    }

    // The clips on the first track of the project as it is on disk.
    std::vector<synth::Clip> savedClips() {
        MainComponent reopened(std::make_unique<MinimalProviderAT>());
        reopened.setSize(1600, 900);
        reopened.getAudioEngine().suspendDeviceCallback();
        reopened.autosaveRecoveryPrompt = [](std::function<void(MainComponent::AutosaveRecoveryChoice)> onChoice) {
            onChoice(MainComponent::AutosaveRecoveryChoice::Discard);
        };
        EXPECT_TRUE(reopened.openProjectForTest(bundleDir));
        const auto& tracks = reopened.getTimelineDoc().getTracks();
        if (tracks.empty())
            return {};
        return tracks.front().clips;
    }

    std::unique_ptr<MainComponent> mc;
    std::unique_ptr<FakeAudioIODevice> device;
    int numInputs = 0;
    juce::File bundleDir;
};
