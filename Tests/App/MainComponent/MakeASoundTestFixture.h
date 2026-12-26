#pragma once

// The project, panel and render helpers the Make a sound test files share.

#include "../../Modules/Sampler/SamplerTestWavs.h"
#include "../../Timeline/TakeFileTestHelpers.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentMakeASound.h"
#include "MainComponent/MainComponentRenderToAudio.h"
#include "MainComponent/MainComponentTypes.h"
#include "MainComponentTestFixture.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/SamplerModule.h"
#include "Modules/TimelineAudioSourceModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TakeComp.h"
#include "Transport/BounceExporter.h"
#include "UI/Chrome/StatusBarComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Timeline/MakeASoundPanel.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <cmath>
#include <cstdlib>

namespace make_a_sound_test {

using synth::makeasound::Kind;
using synth::test::readTakeWav;

constexpr double kRate = 48000.0;
using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;

inline SamplerModule* samplerOnTrack(MainComponent& mc, int skip = 0) {
    for (auto* node : mc.getAudioEngine().getGraph().getNodes())
        if (auto* sampler = dynamic_cast<SamplerModule*>(node->getProcessor()))
            if (skip-- == 0)
                return sampler;
    return nullptr;
}

inline int samplerCount(MainComponent& mc) {
    int n = 0;
    while (samplerOnTrack(mc, n) != nullptr)
        ++n;
    return n;
}

inline int playModeOf(SamplerModule& sampler) {
    auto* mode = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&sampler, "playMode"));
    return mode != nullptr ? mode->getIndex() : -1;
}

// Keeps the popover content a launch opens (nothing needs a display).
struct KeptPanel {
    KeptPanel() {
        MainComponentMakeASound::keepPanelForTest([this](std::unique_ptr<juce::Component> c, juce::Rectangle<int> a) {
            ++opened;
            area = a;
            content = std::move(c);
        });
    }
    ~KeptPanel() { MainComponentMakeASound::keepPanelForTest(nullptr); }
    int opened = 0;
    juce::Rectangle<int> area;
    std::unique_ptr<juce::Component> content;
};

inline synth::ui::TimelineTrackHeaderComponent* findHeader(juce::Component& root, synth::TrackId track) {
    if (auto* header = dynamic_cast<synth::ui::TimelineTrackHeaderComponent*>(&root))
        if (header->getTrackId() == track)
            return header;
    for (auto* child : root.getChildren())
        if (auto* found = findHeader(*child, track))
            return found;
    return nullptr;
}

inline std::optional<juce::PopupMenu::Item> findItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == text)
            return it.getItem();
    return std::nullopt;
}

// An audio track with one plain clip (no takes) holding a sine.
inline synth::ClipId addPlainClip(synth::TimelineDoc& doc, synth::TrackId track, const juce::File& bundle,
                                  double startBeat, double lengthBeats) {
    EXPECT_TRUE(sampler_test::writeWav(
        bundle.getChildFile("Audio/plain.wav"), (int)(4.0 * kRate), 2, kRate, [](int, int frame) {
            return 0.4f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * frame / kRate);
        }));
    const auto clip = doc.addClip(track, startBeat, lengthBeats, "plain");
    doc.setClipAsset(clip, "Audio/plain.wav", 0.0);
    return clip;
}

inline bool dispatchKey(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed(key))
            return true;
    return false;
}

class MakeASoundTest : public MainComponentTest {
protected:
    void SetUp() override {
        MainComponentTest::SetUp();
        mc = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
        mc->setSize(1600, 900);
        mc->getAudioEngine().suspendDeviceCallback();
        mc->getAudioEngine().prepareForHost(kRate, 512, 0, 2);
        bundle = tempRoot.getChildFile("make-a-sound.agsproj");
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(false);
    }
    void TearDown() override {
        mc.reset();
        MainComponentRenderToAudio::setProgressDialogEnabledForTest(true);
        MainComponentTest::TearDown();
    }

    // An audio track whose three takes are sines of different pitch, the composite swiped to take 2 over beats 2-4.
    synth::TrackId addTrackWithTakes(bool channelless = false) {
        EXPECT_TRUE(mc->saveProjectForTest(bundle));
        auto& doc = mc->getTimelineDoc();
        if (channelless) {
            // The owner's comp project: the track's own node cabled straight to Audio Output, no strip.
            auto& graph = mc->getAudioEngine().getGraph();
            mc->getGraphEditor().detachAllModuleComponents();
            graph.clear();
            graph.setPlayConfigDetails(0, 2, kRate, 512);
            auto source = std::make_unique<TimelineAudioSourceModule>();
            source->setNodeUuid("c1170000-0000-0000-0000-0000000000a1");
            const auto in = graph.addNode(std::move(source));
            in->properties.set("uuid", "c1170000-0000-0000-0000-0000000000a1");
            const auto out = graph.addNode(std::make_unique<IOProcessor>(IOProcessor::audioOutputNode));
            for (int channel = 0; channel < 2; ++channel)
                graph.addConnection({{in->nodeID, channel}, {out->nodeID, channel}});
            const auto added = doc.addTrack(synth::TrackKind::Audio, "Vocal");
            EXPECT_TRUE(doc.setTrackBinding(added, "c1170000-0000-0000-0000-0000000000a1"));
        } else {
            mc->simulateAddAudioTrackClick();
        }
        const auto track = doc.getTracks().back().id;
        std::vector<synth::Take> takes;
        for (int i = 0; i < 3; ++i) {
            const double hz = 220.0 * std::pow(1.5, i);
            const auto ref = "Audio/take-" + juce::String(i + 1) + ".wav";
            EXPECT_TRUE(
                sampler_test::writeWav(bundle.getChildFile(ref), (int)(4.0 * kRate), 2, kRate, [hz](int, int frame) {
                    return 0.4f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * hz * frame / kRate);
                }));
            takes.push_back({ref, 0.0, 0.0, 8.0, {}});
        }
        EXPECT_TRUE(synth::addTakes(doc, track, takes, {0.5}));
        EXPECT_TRUE(doc.compTakeLane(doc.getTrack(track)->takeLanes.at(1).id, 2.0, 4.0, 0.5));
        return track;
    }

    bool flatten(synth::TrackId track, double start, double end, synth::maincomponent::AudioTake& out) {
        bool done = false, ok = false;
        if (!MainComponentRenderToAudio::flatten(*mc, track, start, end,
                                                 [&](bool success, const synth::maincomponent::AudioTake& file) {
                                                     done = true;
                                                     ok = success;
                                                     out = file;
                                                 }))
            return false;
        const auto deadline = juce::Time::getMillisecondCounter() + 60000;
        while (!done && juce::Time::getMillisecondCounter() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        return done && ok;
    }

    synth::test::TakeWav bounce(const juce::String& name, double rate) {
        synth::BounceOptions options;
        options.startBeat = 0.0;
        options.endBeat = 8.0;
        options.tailSeconds = 0.0;
        options.sampleRate = rate;
        options.bitDepth = 32;
        const auto file = tempRoot.getChildFile(name + ".wav");
        const auto result = synth::BounceExporter::bounce(mc->getAudioEngine(), file, options);
        EXPECT_TRUE(result.ok) << result.message;
        auto wav = readTakeWav(file);
        file.deleteFile();
        return wav;
    }

    // comp.wav (the source alone), then new-audio-clip.wav and slices-replay.wav: what each Create plays in its place.
    void writeCompAndItsCopies(const MainComponentMakeASound::Span& span, const synth::maincomponent::AudioTake& file,
                               const juce::File& outDir) {
        auto& doc = mc->getTimelineDoc();
        std::vector<std::pair<synth::TrackId, bool>> mutes;
        for (const auto& track : doc.getTracks())
            mutes.push_back({track.id, track.muted});
        for (const auto& mute : mutes)
            doc.setTrackMuted(mute.first, mute.first != span.track);
        const auto write = [&](const juce::String& name) {
            synth::BounceOptions options;
            options.startBeat = span.startBeat;
            options.endBeat = span.endBeat;
            options.tailSeconds = 0.0;
            options.sampleRate = kRate;
            options.bitDepth = 24;
            const auto result = synth::BounceExporter::bounce(mc->getAudioEngine(), outDir.getChildFile(name), options);
            EXPECT_TRUE(result.ok) << result.message;
        };
        write("comp.wav");
        ASSERT_TRUE(MainComponentMakeASound::buildClipTrack(*mc, span, file));
        doc.setTrackMuted(span.track, true);
        write("new-audio-clip.wav");
        mc->getUndoManager().undo();
        ASSERT_TRUE(MainComponentMakeASound::buildSlicesTrack(*mc, span, file.wavFile));
        doc.setTrackMuted(span.track, true);
        write("slices-replay.wav");
        mc->getUndoManager().undo();
        for (const auto& mute : mutes)
            doc.setTrackMuted(mute.first, mute.second);
    }

    static double peakDifferenceDb(const synth::test::TakeWav& a, const synth::test::TakeWav& b) {
        float diff = 0.0f;
        const auto n = (int)std::min(a.lengthInSamples, b.lengthInSamples);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < n; ++i)
                diff = std::max(diff, std::abs(a.audio.getSample(ch, i) - b.audio.getSample(ch, i)));
        return diff > 0.0f ? 20.0 * std::log10((double)diff) : -200.0;
    }

    juce::File writeSoundFile() {
        const auto file = tempRoot.getChildFile("flat.wav");
        EXPECT_TRUE(sampler_test::writeWav(file, (int)(2.0 * kRate), 2, kRate, [](int, int frame) {
            return 0.3f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * frame / kRate);
        }));
        return file;
    }

    std::unique_ptr<MainComponent> mc;
    juce::File bundle;
};

} // namespace make_a_sound_test
