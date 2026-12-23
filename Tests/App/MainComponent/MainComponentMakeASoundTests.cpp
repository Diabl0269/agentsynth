// "Make a sound" end to end through MainComponent (docs/timeline/take-comping.md#make-a-sound): the flatten of a comp
// to one file (and that it sounds like the comp it came from), the panel's keyboard path, Create as ONE undo step, a
// saved project that comes back with the file and the Sampler's mode, the shortcut and the clip menu's entry.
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

using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
using synth::makeasound::Kind;
using synth::test::readTakeWav;

namespace {

constexpr double kRate = 48000.0;

SamplerModule* samplerOnTrack(MainComponent& mc, int skip = 0) {
    for (auto* node : mc.getAudioEngine().getGraph().getNodes())
        if (auto* sampler = dynamic_cast<SamplerModule*>(node->getProcessor()))
            if (skip-- == 0)
                return sampler;
    return nullptr;
}

int samplerCount(MainComponent& mc) {
    int n = 0;
    while (samplerOnTrack(mc, n) != nullptr)
        ++n;
    return n;
}

int playModeOf(SamplerModule& sampler) {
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

synth::ui::TimelineTrackHeaderComponent* findHeader(juce::Component& root, synth::TrackId track) {
    if (auto* header = dynamic_cast<synth::ui::TimelineTrackHeaderComponent*>(&root))
        if (header->getTrackId() == track)
            return header;
    for (auto* child : root.getChildren())
        if (auto* found = findHeader(*child, track))
            return found;
    return nullptr;
}

std::optional<juce::PopupMenu::Item> findItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == text)
            return it.getItem();
    return std::nullopt;
}

// An audio track with one plain clip (no takes) holding a sine.
synth::ClipId addPlainClip(synth::TimelineDoc& doc, synth::TrackId track, const juce::File& bundle, double startBeat,
                           double lengthBeats) {
    EXPECT_TRUE(sampler_test::writeWav(
        bundle.getChildFile("Audio/plain.wav"), (int)(4.0 * kRate), 2, kRate, [](int, int frame) {
            return 0.4f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * frame / kRate);
        }));
    const auto clip = doc.addClip(track, startBeat, lengthBeats, "plain");
    doc.setClipAsset(clip, "Audio/plain.wav", 0.0);
    return clip;
}

bool dispatchKey(juce::Component& focused, const juce::KeyPress& key) {
    for (auto* c = &focused; c != nullptr; c = c->getParentComponent())
        if (c->keyPressed(key))
            return true;
    return false;
}

} // namespace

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
        const int setId = synth::addTakeSet(doc, track, takes, 0.5);
        EXPECT_TRUE(synth::swipeTakeComp(doc, track, setId, 2.0, 4.0, 1, 0.5));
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

TEST_F(MakeASoundTest, FlatteningACompRendersOneFileThatNullsAgainstTheCompAndChangesNothingElse) {
    const auto track = addTrackWithTakes();
    auto& doc = mc->getTimelineDoc();
    const auto clipsBefore = doc.getTrack(track)->clips.size();
    const auto trackCount = doc.getTracks().size();
    mc->getUndoManager().clearUndoHistory();

    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, 0.0, 8.0, file));
    const auto flat = readTakeWav(file.wavFile);
    ASSERT_TRUE(flat.ok);
    EXPECT_TRUE(file.assetRef.startsWith("Audio/"));
    EXPECT_NEAR((double)flat.lengthInSamples, 4.0 * flat.sampleRate, 2048.0) << "the span, with no tail";
    EXPECT_EQ(doc.getTrack(track)->clips.size(), clipsBefore) << "a flatten adds and removes nothing";
    EXPECT_EQ(doc.getTracks().size(), trackCount);
    EXPECT_FALSE(mc->getUndoManager().canUndo());
    EXPECT_TRUE(juce::File(bundle.getChildFile(file.assetRef)).existsAsFile());

    const auto comp = bounce("comp", flat.sampleRate);
    ASSERT_TRUE(comp.ok);
    float peak = comp.audio.getMagnitude(0, 0, (int)comp.lengthInSamples);
    EXPECT_GT(peak, 0.05f) << "the comp is audible, so a null means something";

    // The flattened file plays in place of the comp clips, through the same strip.
    for (const auto& clip : doc.getTrack(track)->clips)
        doc.setClipMuted(clip.id, true);
    const auto added = doc.addClip(track, 0.0, 8.0, "flat");
    ASSERT_TRUE(added.isValid());
    doc.setClipAsset(added, file.assetRef, 0.0);
    const auto flatPlayed = bounce("flat", flat.sampleRate);
    ASSERT_TRUE(flatPlayed.ok);
    const double residual = peakDifferenceDb(comp, flatPlayed);
    std::printf("[ NULL TEST ] comp peak %.4f, residual %.2f dBFS\n", (double)peak, residual);
    EXPECT_LT(residual, -60.0);

    // Positive control: the file and the comp together are not the comp alone.
    for (const auto& clip : doc.getTrack(track)->clips)
        if (clip.id != added)
            doc.setClipMuted(clip.id, false);
    const auto both = bounce("both", flat.sampleRate);
    EXPECT_GT(peakDifferenceDb(comp, both), -20.0);
}

// The owner's Vocal track has no mixer channel (its node feeds Audio Output directly), so it is flattened from the
// track's own "Track Audio" output instead of a strip: the same clips, crossfades, gains and fades the timeline plays.
TEST_F(MakeASoundTest, AnAudioTrackWithNoMixerChannelFlattensAndNullsAgainstTheCompAndCreateWorks) {
    const auto track = addTrackWithTakes(/*channelless=*/true);
    auto& doc = mc->getTimelineDoc();
    ASSERT_FALSE(synth::TrackChannelLinkMap(mc->getAudioEngine().getGraph()).resolve(doc, track).hasChannel);
    EXPECT_EQ(MainComponentRenderToAudio::flattenProblem(*mc, track), juce::String()) << "never a refusal";
    const auto clipsBefore = doc.getTrack(track)->clips.size();
    const auto trackCount = doc.getTracks().size();

    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, 0.0, 8.0, file)) << mc->getStatusBar().getTransientMessageForTest();
    const auto flat = readTakeWav(file.wavFile);
    ASSERT_TRUE(flat.ok);
    EXPECT_NEAR((double)flat.lengthInSamples, 4.0 * flat.sampleRate, 2048.0) << "the span, with no tail";
    EXPECT_EQ(doc.getTrack(track)->clips.size(), clipsBefore);
    EXPECT_EQ(doc.getTracks().size(), trackCount);

    // The comp as the timeline plays it: the whole mix, which here is this one track.
    const auto comp = bounce("comp-channelless", flat.sampleRate);
    ASSERT_TRUE(comp.ok);
    const float peak = comp.audio.getMagnitude(0, 0, (int)comp.lengthInSamples);
    EXPECT_GT(peak, 0.05f) << "the comp is audible, so a null means something";
    const auto compPlayed = flat.lengthInSamples;
    ASSERT_GT(compPlayed, 0);
    const double residual = peakDifferenceDb(comp, flat);
    std::printf("[ NULL TEST ] channel-less comp peak %.4f, residual %.2f dBFS\n", (double)peak, residual);
    EXPECT_LT(residual, -60.0);

    // Positive control: the flattened file is not silence and not a different take.
    EXPECT_GT(flat.audio.getMagnitude(0, 0, (int)flat.lengthInSamples), 0.05f);

    ASSERT_TRUE(MainComponentMakeASound::buildTrack(*mc, {track, 0.0, 8.0}, file.wavFile, Kind::Grains));
    EXPECT_EQ(doc.getTracks().size(), trackCount + 1);
    EXPECT_EQ(samplerCount(*mc), 1);
}

TEST_F(MakeASoundTest, AMutedTrackCannotBeFlattenedAndSaysWhy) {
    const auto track = addTrackWithTakes();
    mc->getTimelineDoc().setTrackMuted(track, true);
    EXPECT_TRUE(MainComponentRenderToAudio::flattenProblem(*mc, track).contains("Unmute"));
    EXPECT_FALSE(MainComponentRenderToAudio::flatten(*mc, track, 0.0, 8.0, [](bool, const auto&) {}));
}

TEST_F(MakeASoundTest, CreatingGrainsMakesASamplerTrackUnderTheSourceInOneUndoStep) {
    const auto track = addTrackWithTakes();
    auto& doc = mc->getTimelineDoc();
    const auto nodes = mc->getAudioEngine().getGraph().getNumNodes();
    const auto tracks = doc.getTracks().size();
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(MainComponentMakeASound::buildTrack(*mc, {track, 0.0, 8.0}, writeSoundFile(), Kind::Grains));
    ASSERT_EQ(doc.getTracks().size(), tracks + 1);
    EXPECT_EQ(doc.getTracks()[1].name, doc.getTracks()[0].name + " grains") << "named after its source";
    ASSERT_EQ(samplerCount(*mc), 1);
    auto& sampler = *samplerOnTrack(*mc);
    EXPECT_EQ(playModeOf(sampler), SamplerModule::kModeGranular);
    EXPECT_EQ(juce::File(sampler.getSampleFilePath()), tempRoot.getChildFile("flat.wav"));

    ASSERT_TRUE(mc->getUndoManager().canUndo());
    mc->getUndoManager().undo();
    EXPECT_EQ(doc.getTracks().size(), tracks) << "one undo removes the track";
    EXPECT_EQ(samplerCount(*mc), 0) << "and its card";
    EXPECT_EQ(mc->getAudioEngine().getGraph().getNumNodes(), nodes);
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "the whole Create was ONE undo step";

    mc->getUndoManager().redo();
    ASSERT_EQ(samplerCount(*mc), 1) << "redo brings it back with the file in place";
    EXPECT_EQ(juce::File(samplerOnTrack(*mc)->getSampleFilePath()), tempRoot.getChildFile("flat.wav"));
    EXPECT_EQ(playModeOf(*samplerOnTrack(*mc)), SamplerModule::kModeGranular);
}

TEST_F(MakeASoundTest, ALoopedInstrumentIsInstrumentModeWithTheWholeFileLoopedOnEveryKey) {
    const auto track = addTrackWithTakes();
    ASSERT_TRUE(MainComponentMakeASound::buildTrack(*mc, {track, 0.0, 8.0}, writeSoundFile(), Kind::Looped));
    ASSERT_EQ(samplerCount(*mc), 1);
    auto& sampler = *samplerOnTrack(*mc);
    EXPECT_EQ(playModeOf(sampler), SamplerModule::kModeInstrument);
    const auto& regions = sampler.getInstrumentRegions();
    ASSERT_EQ(regions.size(), 1u);
    EXPECT_EQ(regions[0].loop, synth::sampler::RegionSpec::Loop::Continuous);
    EXPECT_EQ(regions[0].loKey, 0);
    EXPECT_EQ(regions[0].hiKey, 127);
    EXPECT_EQ(regions[0].rootKey, synth::makeasound::kRootKey);
}

TEST_F(MakeASoundTest, ASavedProjectComesBackWithTheFileAndTheSamplersMode) {
    const auto track = addTrackWithTakes();
    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, 0.0, 8.0, file));
    ASSERT_TRUE(MainComponentMakeASound::buildTrack(*mc, {track, 0.0, 8.0}, file.wavFile, Kind::Grains));
    ASSERT_TRUE(MainComponentMakeASound::buildTrack(*mc, {track, 0.0, 8.0}, file.wavFile, Kind::Looped));
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    EXPECT_TRUE(file.wavFile.isAChildOf(bundle)) << "the flattened file lives inside the project";

    mc->newPatchForTest();
    ASSERT_EQ(samplerCount(*mc), 0);
    ASSERT_TRUE(mc->openProjectForTest(bundle));
    ASSERT_EQ(samplerCount(*mc), 2);
    int granular = 0, instrument = 0;
    for (int i = 0; i < 2; ++i) {
        auto& sampler = *samplerOnTrack(*mc, i);
        if (playModeOf(sampler) == SamplerModule::kModeGranular) {
            ++granular;
            EXPECT_EQ(juce::File(sampler.getSampleFilePath()), file.wavFile);
        } else {
            ++instrument;
            ASSERT_EQ(sampler.getInstrumentRegions().size(), 1u);
            EXPECT_EQ(juce::File(sampler.getInstrumentRegions()[0].samplePath), file.wavFile);
            EXPECT_EQ(sampler.getInstrumentRegions()[0].loop, synth::sampler::RegionSpec::Loop::Continuous);
        }
    }
    EXPECT_EQ(granular, 1);
    EXPECT_EQ(instrument, 1);
    EXPECT_TRUE(file.wavFile.existsAsFile());
}

TEST_F(MakeASoundTest, ThePanelOpensReadyListensAndCreatesFromTheKeyboardAndClosesWithoutLeavingAFile) {
    KeptPanel kept;
    const auto track = addTrackWithTakes();
    ASSERT_TRUE(MainComponentMakeASound::open(*mc, {track, 0.0, 8.0}, {10, 10, 30, 20}, nullptr));
    EXPECT_EQ(kept.opened, 1);
    EXPECT_EQ(kept.area, juce::Rectangle<int>(10, 10, 30, 20)) << "it points at where it grew from";
    auto* panel = dynamic_cast<synth::ui::MakeASoundPanel*>(kept.content.get());
    ASSERT_NE(panel, nullptr);
    EXPECT_FALSE(panel->isReady()) << "the tiles wait for the flatten";
    auto* grains = panel->tile(Kind::Grains);
    auto* looped = panel->tile(Kind::Looped);
    ASSERT_NE(grains, nullptr);
    ASSERT_NE(looped, nullptr);
    EXPECT_FALSE(grains->createButton().isEnabled());

    const auto deadline = juce::Time::getMillisecondCounter() + 60000;
    while (!panel->isReady() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    ASSERT_TRUE(panel->isReady());
    const auto flat = MainComponentMakeASound::flattenedFileForTest(*mc);
    ASSERT_TRUE(flat.existsAsFile());

    const juce::KeyPress space(juce::KeyPress::spaceKey, juce::ModifierKeys(), ' ');
    const juce::KeyPress enter(juce::KeyPress::returnKey, juce::ModifierKeys(), 0);
    const juce::KeyPress right(juce::KeyPress::rightKey, juce::ModifierKeys(), 0);
    EXPECT_TRUE(dispatchKey(*grains, space));
    EXPECT_EQ(MainComponentMakeASound::listenCountForTest(*mc), 1) << "Space listens";
    EXPECT_EQ(samplerCount(*mc), 0) << "listening changes nothing in the project";
    EXPECT_TRUE(dispatchKey(*grains, right));
    EXPECT_EQ(panel->lastMovedToForTest(), 1) << "Right goes to the next tile";
    EXPECT_TRUE(dispatchKey(*looped, space));
    EXPECT_EQ(MainComponentMakeASound::listenCountForTest(*mc), 2);

    mc->getUndoManager().clearUndoHistory();
    EXPECT_TRUE(dispatchKey(*looped, enter)) << "Enter creates";
    ASSERT_EQ(samplerCount(*mc), 1);
    EXPECT_EQ(playModeOf(*samplerOnTrack(*mc)), SamplerModule::kModeInstrument);
    EXPECT_TRUE(flat.existsAsFile()) << "the Sampler holds the file, so it stays";
    kept.content.reset();
}

TEST_F(MakeASoundTest, ClosingThePanelWithoutCreatingDeletesTheFlattenedFile) {
    KeptPanel kept;
    const auto track = addTrackWithTakes();
    ASSERT_TRUE(MainComponentMakeASound::open(*mc, {track, 0.0, 8.0}, {0, 0, 10, 10}, nullptr));
    auto* panel = dynamic_cast<synth::ui::MakeASoundPanel*>(kept.content.get());
    ASSERT_NE(panel, nullptr);
    const auto deadline = juce::Time::getMillisecondCounter() + 60000;
    while (!panel->isReady() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    const auto flat = MainComponentMakeASound::flattenedFileForTest(*mc);
    ASSERT_TRUE(flat.existsAsFile());
    panel->onPopoverCancel(); // Escape
    kept.content.reset();
    MainComponentMakeASound::close(*mc);
    mc.reset(); // the last holder of the session goes with the component
    EXPECT_FALSE(flat.existsAsFile());
}

TEST_F(MakeASoundTest, TheShortcutIsRebindableAndDefaultsToCmdAltM) {
    ShortcutManager manager;
    manager.resetToDefaults();
    EXPECT_EQ(manager.getBinding("timelineMakeSound"),
              juce::KeyPress('m', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0));
    EXPECT_EQ(ShortcutManager::getActionDescription("timelineMakeSound"), "Make a Sound");
}

TEST_F(MakeASoundTest, TheHeaderMenuTheClipMenuAndTheKeyOpenTheSamePanelOnAPlainTrack) {
    KeptPanel kept;
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    mc->simulateAddAudioTrackClick();
    auto& doc = mc->getTimelineDoc();
    const auto track = doc.getTracks().back().id;
    const auto clip = addPlainClip(doc, track, bundle, 0.0, 4.0);
    auto& panel = mc->getTimelinePanel();
    auto* header = findHeader(panel, track);
    ASSERT_NE(header, nullptr);

    const auto openedFrom = [&](const juce::String& how, const juce::String& madeFrom) {
        auto* opened = dynamic_cast<synth::ui::MakeASoundPanel*>(kept.content.get());
        ASSERT_NE(opened, nullptr) << how;
        EXPECT_TRUE(opened->sentenceText().contains(madeFrom)) << how << ": " << opened->sentenceText();
        const auto deadline = juce::Time::getMillisecondCounter() + 60000;
        while (!opened->isReady() && juce::Time::getMillisecondCounter() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10); // one flatten at a time
        EXPECT_TRUE(opened->isReady()) << how;
        kept.content.reset();
        MainComponentMakeASound::close(*mc);
    };

    const auto headerItem = findItem(header->buildContextMenu(), "Make a sound");
    ASSERT_TRUE(headerItem.has_value());
    EXPECT_TRUE(headerItem->isEnabled);
    headerItem->action();
    EXPECT_EQ(kept.area, header->getScreenBounds()) << "it grows out of the header";
    openedFrom("header menu", "the track's audio");

    const auto clipItem = findItem(panel.getClipLaneArea().buildClipContextMenu(clip, {4, 4}), "Make a sound");
    ASSERT_TRUE(clipItem.has_value());
    clipItem->action();
    openedFrom("clip menu", "this clip");

    panel.focusTrackRow(track);
    EXPECT_TRUE(panel.keyPressed(
        juce::KeyPress('m', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0)));
    EXPECT_EQ(kept.area, header->getScreenBounds());
    openedFrom("key", "the track's audio");
    EXPECT_EQ(kept.opened, 3);
}

TEST_F(MakeASoundTest, TheHeaderItemIsGreyedWithoutAudioAndMidiTracksHaveNone) {
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    mc->simulateAddAudioTrackClick();
    auto& doc = mc->getTimelineDoc();
    const auto audio = doc.getTracks().back().id;
    auto* empty = findHeader(mc->getTimelinePanel(), audio);
    ASSERT_NE(empty, nullptr);
    const auto item = findItem(empty->buildContextMenu(), "Make a sound");
    ASSERT_TRUE(item.has_value());
    EXPECT_FALSE(item->isEnabled);

    const auto midi = doc.addTrack(synth::TrackKind::Midi, "m");
    auto* other = findHeader(mc->getTimelinePanel(), midi);
    ASSERT_NE(other, nullptr);
    EXPECT_FALSE(findItem(other->buildContextMenu(), "Make a sound").has_value());
}

TEST_F(MakeASoundTest, ACompedTrackAndItsCompClipsMeanTheWholeComp) {
    const auto track = addTrackWithTakes();
    auto& doc = mc->getTimelineDoc();
    const auto span = MainComponentMakeASound::spanOfTrack(*mc, track);
    ASSERT_TRUE(span.has_value());
    EXPECT_DOUBLE_EQ(span->startBeat, 0.0);
    EXPECT_DOUBLE_EQ(span->endBeat, 8.0);
    EXPECT_EQ(span->source, MainComponentMakeASound::Span::Source::Comp);
    ASSERT_GT(doc.getTrack(track)->clips.size(), 1u);
    const auto fromClip = MainComponentMakeASound::spanOfClip(*mc, doc.getTrack(track)->clips[1].id);
    ASSERT_TRUE(fromClip.has_value());
    EXPECT_DOUBLE_EQ(fromClip->startBeat, 0.0);
    EXPECT_DOUBLE_EQ(fromClip->endBeat, 8.0);

    // A clip that is not part of the comp is only itself, and the header still means the comp.
    const auto extra = addPlainClip(doc, track, bundle, 12.0, 2.0);
    const auto own = MainComponentMakeASound::spanOfClip(*mc, extra);
    ASSERT_TRUE(own.has_value());
    EXPECT_DOUBLE_EQ(own->startBeat, 12.0);
    EXPECT_EQ(own->source, MainComponentMakeASound::Span::Source::Clip);
    EXPECT_DOUBLE_EQ(MainComponentMakeASound::spanOfTrack(*mc, track)->endBeat, 8.0);
    EXPECT_FALSE(MainComponentMakeASound::spanOfTrack(*mc, doc.addTrack(synth::TrackKind::Midi, "m")));
}

// Writes the two renders and the project of Tal's own comp; a developer sets AGENTSYNTH_MAKE_SOUND_PROJECT (a COPY of
// the project), AGENTSYNTH_MAKE_SOUND_OUT (a folder) and runs this test alone.
TEST_F(MakeASoundTest, WritesTheGrainsAndLoopedRendersOfARealCompWhenAsked) {
    const char* project = std::getenv("AGENTSYNTH_MAKE_SOUND_PROJECT");
    const char* out = std::getenv("AGENTSYNTH_MAKE_SOUND_OUT");
    if (project == nullptr || out == nullptr)
        GTEST_SKIP() << "set AGENTSYNTH_MAKE_SOUND_PROJECT and AGENTSYNTH_MAKE_SOUND_OUT to write the renders";
    const juce::File outDir(out);
    outDir.createDirectory();
    ASSERT_TRUE(mc->openProjectForTest(juce::File(project)));
    auto& doc = mc->getTimelineDoc();
    synth::TrackId source;
    for (const auto& track : doc.getTracks())
        if (!track.takeSets.empty() && !source.isValid())
            source = track.id;
    ASSERT_TRUE(source.isValid()) << "the project has a track with takes";
    if (MainComponentRenderToAudio::flattenProblem(*mc, source).isNotEmpty()) {
        // The project's takes sit on a track with no mixer channel: play the same comp from a fresh audio track.
        const auto set = doc.getTrack(source)->takeSets.front();
        mc->simulateAddAudioTrackClick();
        source = doc.getTracks().back().id;
        const int id = synth::addTakeSet(doc, source, set.takes, 0.5);
        for (const auto& seg : set.comp)
            synth::swipeTakeComp(doc, source, id, seg.startBeat, seg.endBeat, seg.take, 0.5);
    }
    const auto span = MainComponentMakeASound::spanOfTrack(*mc, source);
    ASSERT_TRUE(span.has_value());
    const char* saveAs = std::getenv("AGENTSYNTH_MAKE_SOUND_SAVE_AS");
    if (saveAs != nullptr)
        ASSERT_TRUE(
            mc->saveProjectForTest(juce::File(saveAs))); // first, so the flattened file lands inside that bundle
    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(source, span->startBeat, span->endBeat, file))
        << MainComponentRenderToAudio::flattenProblem(*mc, source);

    const std::vector<int> notes{60, 64, 67}; // C3, E3, G3
    for (const auto kind : {Kind::Grains, Kind::Looped}) {
        const auto audio = synth::makeasound::renderNotes(file.wavFile, kind, notes, kRate, 1.5, 1.0);
        ASSERT_GT(audio.getNumSamples(), 0);
        EXPECT_GT(audio.getMagnitude(0, audio.getNumSamples()), 0.01f) << "the render is not silent";
        const auto target = outDir.getChildFile(kind == Kind::Grains ? "grains.wav" : "looped.wav");
        target.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> stream(target.createOutputStream());
        ASSERT_NE(stream, nullptr);
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 2, 24, {}, 0));
        ASSERT_NE(writer, nullptr);
        stream.release();
        ASSERT_TRUE(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()));
        EXPECT_TRUE(MainComponentMakeASound::buildTrack(*mc, *span, file.wavFile, kind));
    }
    if (saveAs != nullptr)
        EXPECT_TRUE(mc->saveProjectForTest(juce::File(saveAs)));
}
