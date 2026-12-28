// "Make a sound" end to end through MainComponent (docs/timeline/take-comping.md#make-a-sound): the flatten of a comp
// to one file (and that it sounds like the comp it came from), the panel's keyboard path, Create as ONE undo step, a
// saved project that comes back with the file and the Sampler's mode, the shortcut and the clip menu's entry. Then New
// audio clip and Cut into slices: the new track sounds like what it was made from, is one undo step and comes back with
// the project.
#include "../../TestWait.h"
#include "../../UI/Layout/RealKeyDelivery.h"
#include "MainComponent/MakeASoundSlices.h"
#include "MakeASoundTestFixture.h"
#include "ShortcutManager/AppCommands.h"

using namespace make_a_sound_test;
using synth::makeasound::kBlendFrames;
using synth::makeasound::kFirstSliceKey;
using synth::makeasound::kMaxSlices;
using synth::makeasound::planSlices;
using synth::makeasound::Slice;

// Make a sound's default: Cmd+Alt+M on macOS, Ctrl+Alt+U elsewhere, where Ctrl+Alt+M toggles the mod matrix.
#if JUCE_MAC
constexpr int kMakeSoundKeyCode = 'm';
#else
constexpr int kMakeSoundKeyCode = 'o';
#endif
const juce::KeyPress kMakeSoundKey{kMakeSoundKeyCode,
                                   juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0};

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

TEST_F(MakeASoundTest, TheShortcutIsRebindableAndHasItsPlatformDefault) {
    ShortcutManager manager;
    manager.resetToDefaults();
    EXPECT_EQ(manager.getBinding("timelineMakeSound"), kMakeSoundKey);
    EXPECT_EQ(ShortcutManager::getActionDescription("timelineMakeSound"), "Make a Sound");
}

// Off the Mac Cmd is Ctrl, so two chords that differ only in those are one key there, whatever this host is.
TEST(MakeASoundShortcut, NoOtherActionHoldsItsDefaultOnEitherPlatform) {
    using Platform = ShortcutManager::DefaultsPlatform;
    for (const auto platform : {Platform::Mac, Platform::Other}) {
        ShortcutManager manager;
        manager.setDefaultsPlatform(platform);
        manager.resetToDefaults();
        const auto pressedAs = [platform](const juce::KeyPress& key) {
            int flags = key.getModifiers().getRawFlags();
            if (platform == Platform::Other && (flags & juce::ModifierKeys::commandModifier) != 0)
                flags = (flags & ~juce::ModifierKeys::commandModifier) | juce::ModifierKeys::ctrlModifier;
            return juce::KeyPress(key.getKeyCode(), juce::ModifierKeys(flags), 0);
        };
        const auto mine = pressedAs(manager.getBinding("timelineMakeSound"));
        ASSERT_TRUE(mine.isValid());
        juce::StringArray holders;
        for (const auto& id : manager.getActionIds())
            if (manager.getBinding(id).isValid() && pressedAs(manager.getBinding(id)) == mine)
                holders.add(id);
        EXPECT_EQ(holders.joinIntoString(", "), "timelineMakeSound") << (platform == Platform::Mac ? "Mac" : "other");
    }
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
    EXPECT_TRUE(panel.keyPressed(kMakeSoundKey));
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
        if (!track.takeLanes.empty() && !source.isValid())
            source = track.id;
    ASSERT_TRUE(source.isValid()) << "the project has a track with takes";
    if (MainComponentRenderToAudio::flattenProblem(*mc, source).isNotEmpty()) {
        // The project's takes sit on a track with no mixer channel: play the same comp from a fresh audio track.
        const synth::Track original = *doc.getTrack(source); // by value: adding a track moves the doc's tracks
        mc->simulateAddAudioTrackClick();
        source = doc.getTracks().back().id;
        std::vector<synth::TakeLaneId> copies;
        for (const auto& lane : original.takeLanes) {
            copies.push_back(doc.addTakeLane(source, lane.name));
            for (const auto& take : lane.clips) {
                const auto id = doc.addClip({source, copies.back()}, take.startBeat, take.lengthBeats, take.name);
                ASSERT_TRUE(doc.setClipAsset(id, take.assetRef, take.sourceStartSeconds));
            }
        }
        for (std::size_t i = 0; i < original.takeLanes.size(); ++i)
            for (const auto& take : original.takeLanes[i].clips)
                for (const auto& lit : synth::litSpansOf(original, original.takeLanes[i], take, {0.5}))
                    doc.compTakeLane(copies[i], lit.startBeat, lit.endBeat, 0.5);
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

    writeCompAndItsCopies(*span, file, outDir);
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

namespace {

int trackIndex(const synth::TimelineDoc& doc, const juce::String& name) {
    const auto& tracks = doc.getTracks();
    for (int i = 0; i < (int)tracks.size(); ++i)
        if (tracks[(size_t)i].name == name)
            return i;
    return -1;
}

} // namespace

TEST_F(MakeASoundTest, ANewAudioClipNullsAgainstTheCompAndIsOneUndoStepUnderTheSource) {
    const auto track = addTrackWithTakes();
    auto& doc = mc->getTimelineDoc();
    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, 0.0, 8.0, file));
    const auto flat = readTakeWav(file.wavFile);
    const auto comp = bounce("comp", flat.sampleRate);
    ASSERT_GT(comp.audio.getMagnitude(0, 0, (int)comp.lengthInSamples), 0.05f);
    const auto tracks = doc.getTracks().size();
    const auto nodes = mc->getAudioEngine().getGraph().getNumNodes();
    const auto sourceName = doc.getTrack(track)->name;
    mc->getUndoManager().clearUndoHistory();

    ASSERT_TRUE(MainComponentMakeASound::buildClipTrack(*mc, {track, 0.0, 8.0}, file));
    ASSERT_EQ(doc.getTracks().size(), tracks + 1);
    const int made = trackIndex(doc, sourceName + " audio");
    ASSERT_EQ(made, 1) << "right under its source";
    const auto& added = doc.getTracks()[(size_t)made];
    EXPECT_EQ(added.kind, synth::TrackKind::Audio);
    ASSERT_EQ(added.clips.size(), 1u);
    EXPECT_EQ(added.clips[0].assetRef, file.assetRef);
    EXPECT_DOUBLE_EQ(added.clips[0].startBeat, 0.0);
    EXPECT_DOUBLE_EQ(added.clips[0].lengthBeats, 8.0);
    EXPECT_EQ(samplerCount(*mc), 0);

    doc.setTrackMuted(track, true);
    const auto played = bounce("new-clip", flat.sampleRate);
    const double residual = peakDifferenceDb(comp, played);
    std::printf("[ NULL TEST ] new audio clip against the comp, residual %.2f dBFS\n", residual);
    EXPECT_LT(residual, -60.0);
    doc.setTrackMuted(track, false);

    mc->getUndoManager().undo();
    EXPECT_EQ(doc.getTracks().size(), tracks);
    EXPECT_EQ(mc->getAudioEngine().getGraph().getNumNodes(), nodes) << "the channel goes with the track";
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "the whole Create was ONE undo step";
    mc->getUndoManager().redo();
    ASSERT_EQ(doc.getTracks().size(), tracks + 1);
    EXPECT_TRUE(file.wavFile.existsAsFile());
}

TEST_F(MakeASoundTest, ANewAudioClipStartsWhereTheSoundStartedAndComesBackWithTheProject) {
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    mc->simulateAddAudioTrackClick();
    auto& doc = mc->getTimelineDoc();
    const auto track = doc.getTracks().back().id;
    addPlainClip(doc, track, bundle, 2.0, 4.0);
    const auto sourceName = doc.getTrack(track)->name;
    const auto span = MainComponentMakeASound::spanOfTrack(*mc, track);
    ASSERT_TRUE(span.has_value());
    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, span->startBeat, span->endBeat, file));
    const auto flat = readTakeWav(file.wavFile);
    // Two seconds at 120 bpm and not a sample more: a longer file would fade a second time at the new clip's end.
    const auto spanSamples = std::llround((span->endBeat - span->startBeat) * 0.5 * flat.sampleRate);
    EXPECT_EQ(flat.lengthInSamples, (juce::int64)spanSamples);
    const auto before = bounce("source", flat.sampleRate);
    ASSERT_GT(before.audio.getMagnitude(0, 0, (int)before.lengthInSamples), 0.05f);

    ASSERT_TRUE(MainComponentMakeASound::buildClipTrack(*mc, *span, file));
    doc.setTrackMuted(track, true);
    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    EXPECT_TRUE(file.wavFile.isAChildOf(bundle) && file.wavFile.existsAsFile());

    mc->newPatchForTest();
    ASSERT_TRUE(mc->openProjectForTest(bundle));
    const int made = trackIndex(doc, sourceName + " audio");
    ASSERT_GE(made, 0);
    ASSERT_EQ(doc.getTracks()[(size_t)made].clips.size(), 1u);
    EXPECT_DOUBLE_EQ(doc.getTracks()[(size_t)made].clips[0].startBeat, 2.0);
    EXPECT_EQ(doc.getTracks()[(size_t)made].clips[0].assetRef, file.assetRef);
    const auto reloaded = bounce("reloaded", flat.sampleRate);
    EXPECT_LT(peakDifferenceDb(before, reloaded), -60.0) << "the saved clip plays as the source did";
}

TEST_F(MakeASoundTest, ThePanelsNewAudioClipTileListensAndCreatesFromTheKeyboardAndKeepsItsFile) {
    KeptPanel kept;
    const auto track = addTrackWithTakes();
    ASSERT_TRUE(MainComponentMakeASound::open(*mc, {track, 0.0, 8.0}, {0, 0, 10, 10}, nullptr));
    auto* panel = dynamic_cast<synth::ui::MakeASoundPanel*>(kept.content.get());
    ASSERT_NE(panel, nullptr);
    const auto deadline = juce::Time::getMillisecondCounter() + 60000;
    while (!panel->isReady() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    auto* tile = panel->tile(Kind::NewClip);
    ASSERT_NE(tile, nullptr);
    const auto flat = MainComponentMakeASound::flattenedFileForTest(*mc);

    EXPECT_TRUE(dispatchKey(*tile, juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys(), ' ')));
    EXPECT_EQ(MainComponentMakeASound::listenCountForTest(*mc), 1);
    const auto tracks = mc->getTimelineDoc().getTracks().size();
    EXPECT_TRUE(dispatchKey(*tile, juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys(), 0)));
    EXPECT_EQ(mc->getTimelineDoc().getTracks().size(), tracks + 1);
    kept.content.reset();
    mc.reset();
    EXPECT_TRUE(flat.existsAsFile()) << "the clip plays this file, so it stays";
}

namespace {

// Decaying bursts of noise-like tone, one starting at each of `seconds`.
float burstsAt(const std::vector<double>& seconds, int frame) {
    float value = 0.0f;
    const double t = frame / kRate;
    for (size_t i = 0; i < seconds.size(); ++i) {
        const double since = t - seconds[i];
        if (since >= 0.0 && since < 0.2)
            value += 0.5f * (float)(std::exp(-since * 25.0) *
                                    std::sin(2.0 * juce::MathConstants<double>::pi * (300.0 + 90.0 * i) * since + 1.2));
    }
    return value;
}

juce::AudioBuffer<float> bursts(const std::vector<double>& seconds, double length) {
    juce::AudioBuffer<float> audio(2, (int)(length * kRate));
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < audio.getNumSamples(); ++i)
            audio.setSample(ch, i, burstsAt(seconds, i));
    return audio;
}

const synth::Track* madeSliceTrack(const synth::TimelineDoc& doc) {
    for (const auto& track : doc.getTracks())
        if (track.name.endsWith(" slices"))
            return &track;
    return nullptr;
}

// An audio track with one clip holding bursts at `seconds` (a clip of `beats` beats at 120 bpm).
synth::TrackId addBurstTrack(MainComponent& mc, const juce::File& bundle, const std::vector<double>& seconds,
                             double beats) {
    EXPECT_TRUE(mc.saveProjectForTest(bundle));
    mc.simulateAddAudioTrackClick();
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.getTracks().back().id;
    EXPECT_TRUE(sampler_test::writeWav(bundle.getChildFile("Audio/bursts.wav"), (int)(beats * 0.5 * kRate), 2, kRate,
                                       [&seconds](int, int frame) { return burstsAt(seconds, frame); }));
    doc.setClipAsset(doc.addClip(track, 0.0, beats, "bursts"), "Audio/bursts.wav", 0.0);
    return track;
}

} // namespace

TEST(MakeASoundSlicePlan, CutsAtTheHitsInOrderAndAtACompsEdgesInstead) {
    const auto audio = bursts({0.0, 0.5, 1.0, 1.5}, 2.0);
    const auto hits = planSlices(audio, kRate, {}, {});
    ASSERT_EQ(hits.size(), 4u);
    const double expected[] = {0.0, 0.5, 1.0, 1.5};
    for (size_t i = 0; i < hits.size(); ++i) {
        EXPECT_NEAR((double)hits[i].start / kRate, expected[i], 0.006) << i;
        EXPECT_EQ(hits[i].end, i + 1 < hits.size() ? hits[i + 1].start : audio.getNumSamples()) << i;
    }
    const std::vector<std::int64_t> edges{(std::int64_t)(0.75 * kRate)};
    const auto comped = planSlices(audio, kRate, edges, {});
    ASSERT_EQ(comped.size(), 2u);
    EXPECT_EQ(comped[1].start, edges[0]);
}

TEST(MakeASoundSlicePlan, ASteadySoundIsCutOnTheFallbackAndSilenceIsLeftOutButCutBackInto) {
    juce::AudioBuffer<float> steady(2, (int)(2.0 * kRate));
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < steady.getNumSamples(); ++i)
            steady.setSample(ch, i, 0.3f);
    const std::vector<std::int64_t> beats{(std::int64_t)(0.5 * kRate), (std::int64_t)kRate};
    ASSERT_EQ(planSlices(steady, kRate, {}, beats).size(), 3u);

    // Sound, 1.4 s of silence, sound: no hit detector needed to cut where it comes back.
    juce::AudioBuffer<float> gap(2, (int)(3.0 * kRate));
    gap.clear();
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < gap.getNumSamples(); ++i)
            if (i < (int)(0.6 * kRate) || i >= (int)(2.0 * kRate))
                gap.setSample(ch, i, 0.3f);
    const auto slices = planSlices(gap, kRate, {(std::int64_t)(1.0 * kRate)}, {});
    ASSERT_EQ(slices.size(), 2u) << "the all-silent piece is left out";
    EXPECT_EQ(slices[1].start, (std::int64_t)(2.0 * kRate) - kBlendFrames);

    juce::AudioBuffer<float> silent(2, 1000);
    silent.clear();
    EXPECT_TRUE(planSlices(silent, kRate, {}, {}).empty());
}

TEST(MakeASoundSlicePlan, NeverMakesMoreSlicesThanThereAreKeys) {
    juce::AudioBuffer<float> steady(2, (int)(10.0 * kRate));
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < steady.getNumSamples(); ++i)
            steady.setSample(ch, i, 0.3f);
    std::vector<std::int64_t> cuts;
    for (int i = 1; i < 200; ++i)
        cuts.push_back(i * (std::int64_t)(0.05 * kRate));
    const auto slices = planSlices(steady, kRate, cuts, {});
    ASSERT_EQ((int)slices.size(), kMaxSlices);
    EXPECT_EQ(slices.front().start, 0);
    EXPECT_EQ(slices.back().end, steady.getNumSamples());
    for (size_t i = 1; i < slices.size(); ++i)
        ASSERT_EQ(slices[i].start, slices[i - 1].end) << "joined, never dropped";
}

TEST_F(MakeASoundTest, SlicesGoOnAKeyEachAndTheirClipNullsAgainstTheSoundInOneUndoStep) {
    // A gap longer than a second in the middle: the Sampler must not give up on the voice that spans it.
    const auto track = addBurstTrack(*mc, bundle, {0.0, 0.5, 1.25, 2.75, 3.5}, 8.0);
    auto& doc = mc->getTimelineDoc();
    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, 0.0, 8.0, file));
    const auto flat = readTakeWav(file.wavFile);
    const auto source = bounce("source", flat.sampleRate);
    ASSERT_GT(source.audio.getMagnitude(0, 0, (int)source.lengthInSamples), 0.05f);
    const auto tracks = doc.getTracks().size();
    const auto nodes = mc->getAudioEngine().getGraph().getNumNodes();
    mc->getUndoManager().clearUndoHistory();

    const auto span = MainComponentMakeASound::spanOfTrack(*mc, track);
    ASSERT_TRUE(span.has_value());
    ASSERT_TRUE(MainComponentMakeASound::buildSlicesTrack(*mc, *span, file.wavFile));
    const auto* made = madeSliceTrack(doc);
    ASSERT_NE(made, nullptr);
    EXPECT_EQ(made->kind, synth::TrackKind::Midi);
    EXPECT_EQ(doc.getTracks()[1].id, made->id) << "right under its source";
    ASSERT_EQ(made->clips.size(), 1u);
    const auto notes = made->clips[0].notes;
    ASSERT_GE(notes.size(), 5u);
    for (size_t i = 0; i < notes.size(); ++i) {
        EXPECT_EQ(notes[i].pitch, kFirstSliceKey + (int)i) << "a key each, in order";
        EXPECT_EQ(notes[i].velocity, 127);
        if (i > 0)
            EXPECT_GT(notes[i].startBeat, notes[i - 1].startBeat);
    }
    ASSERT_EQ(samplerCount(*mc), 1);
    auto& sampler = *samplerOnTrack(*mc);
    EXPECT_EQ(playModeOf(sampler), SamplerModule::kModeInstrument);
    ASSERT_EQ(sampler.getInstrumentRegions().size(), notes.size());
    for (const auto& region : sampler.getInstrumentRegions()) {
        EXPECT_EQ(region.loKey, region.hiKey);
        EXPECT_TRUE(juce::File(region.samplePath).isAChildOf(bundle));
    }

    doc.setTrackMuted(track, true);
    const auto replay = bounce("replay", flat.sampleRate);
    // The first blend is the one part with nothing to add the attack to. It starts where the sound does, which is after
    // the mix's own latency.
    int first = 0;
    while (first < (int)source.lengthInSamples && std::abs(source.audio.getSample(0, first)) < 1.0e-4f)
        ++first;
    ASSERT_LT(first, 512);
    float worst = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = first + kBlendFrames; i < (int)source.lengthInSamples; ++i)
            worst = std::max(worst, std::abs(source.audio.getSample(ch, i) - replay.audio.getSample(ch, i)));
    const double residual = worst > 0.0f ? 20.0 * std::log10((double)worst) : -200.0;
    std::printf("[ NULL TEST ] slices replay (%d slices) against the sound, residual %.2f dBFS\n", (int)notes.size(),
                residual);
    EXPECT_LT(residual, -60.0);
    doc.setTrackMuted(track, false);

    mc->getUndoManager().undo();
    EXPECT_EQ(doc.getTracks().size(), tracks) << "one undo removes the track and its clip";
    EXPECT_EQ(mc->getAudioEngine().getGraph().getNumNodes(), nodes);
    EXPECT_EQ(samplerCount(*mc), 0);
    EXPECT_FALSE(mc->getUndoManager().canUndo()) << "the whole Create was ONE undo step";
    mc->getUndoManager().redo();
    ASSERT_EQ(samplerCount(*mc), 1);
    EXPECT_EQ(samplerOnTrack(*mc)->getInstrumentRegions().size(), notes.size());

    ASSERT_TRUE(mc->saveProjectForTest(bundle));
    mc->newPatchForTest();
    ASSERT_TRUE(mc->openProjectForTest(bundle));
    ASSERT_EQ(samplerCount(*mc), 1);
    EXPECT_EQ(samplerOnTrack(*mc)->getInstrumentRegions().size(), notes.size());
    ASSERT_NE(madeSliceTrack(doc), nullptr);
    EXPECT_EQ(madeSliceTrack(doc)->clips[0].notes.size(), notes.size());
    doc.setTrackMuted(track, true);
    const auto reloaded = bounce("reloaded", flat.sampleRate);
    EXPECT_LT(peakDifferenceDb(replay, reloaded), -60.0) << "the reopened project plays the same slices";
}

TEST_F(MakeASoundTest, ACompIsCutAtItsSegmentEdges) {
    const auto track = addTrackWithTakes(); // take 2 swiped in over beats 2-4
    synth::maincomponent::AudioTake file;
    ASSERT_TRUE(flatten(track, 0.0, 8.0, file));
    const auto span = MainComponentMakeASound::spanOfTrack(*mc, track);
    ASSERT_TRUE(span.has_value());
    ASSERT_TRUE(MainComponentMakeASound::buildSlicesTrack(*mc, *span, file.wavFile));
    const auto* made = madeSliceTrack(mc->getTimelineDoc());
    ASSERT_NE(made, nullptr);
    const auto& notes = made->clips[0].notes;
    ASSERT_EQ(notes.size(), 3u);
    EXPECT_NEAR(notes[1].startBeat, 2.0, 1.0e-3);
    EXPECT_NEAR(notes[2].startBeat, 4.0, 1.0e-3);
}

TEST_F(MakeASoundTest, ThePanelsSlicesTileListensAndCreatesFromTheKeyboardAndLeavesOnlyTheSlices) {
    KeptPanel kept;
    const auto track = addBurstTrack(*mc, bundle, {0.0, 0.5, 1.0}, 4.0);
    ASSERT_TRUE(MainComponentMakeASound::open(*mc, {track, 0.0, 4.0}, {0, 0, 10, 10}, nullptr));
    auto* panel = dynamic_cast<synth::ui::MakeASoundPanel*>(kept.content.get());
    ASSERT_NE(panel, nullptr);
    const auto deadline = juce::Time::getMillisecondCounter() + 60000;
    while (!panel->isReady() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    auto* tile = panel->tile(Kind::Slices);
    ASSERT_NE(tile, nullptr);
    const auto flat = MainComponentMakeASound::flattenedFileForTest(*mc);
    EXPECT_TRUE(dispatchKey(*tile, juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys(), ' ')));
    EXPECT_EQ(MainComponentMakeASound::listenCountForTest(*mc), 1);
    EXPECT_TRUE(dispatchKey(*tile, juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys(), 0)));
    EXPECT_EQ(samplerCount(*mc), 1);
    kept.content.reset();
    mc.reset();
    EXPECT_FALSE(flat.existsAsFile()) << "nothing plays the flattened file, only its slices";
}

namespace real_keys = synth::test::real_keys;

// The panel and the keys around it, in real windows: focus only exists on the desktop.
class MakeASoundKeysTest : public MakeASoundTest {
protected:
    void SetUp() override {
        MakeASoundTest::SetUp();
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "no display";
        mc->addToDesktop(juce::ComponentPeer::windowIsTemporary);
        mc->setVisible(true);
        EXPECT_TRUE(mc->saveProjectForTest(bundle));
        mc->simulateAddAudioTrackClick();
        track = mc->getTimelineDoc().getTracks().back().id;
        clip = addPlainClip(mc->getTimelineDoc(), track, bundle, 0.0, 4.0);
        mc->showBottomDockTab(synth::ui::BottomDockComponent::Tab::Timeline);
    }
    void TearDown() override {
        if (mc != nullptr) {
            MainComponentMakeASound::close(*mc);
            synth::test::waitUntil([this] { return panel() == nullptr; }, 2000, 20);
        }
        MakeASoundTest::TearDown();
    }

    synth::ui::MakeASoundPanel* panel() { return MainComponentMakeASound::panelForTest(*mc); }

    // Presses `key` where the keyboard is and waits for the panel it opens to be ready.
    bool pressOpensPanel() {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (focused == nullptr)
            return false;
        real_keys::deliver(*focused, kMakeSoundKey);
        return synth::test::waitUntil([this] { return panel() != nullptr && panel()->isReady(); }, 60000, 20);
    }

    // Return on the focused tile, then the panel is gone.
    bool createFromTheFocusedTile() {
        auto* tile = panel()->tile(Kind::Grains);
        if (!real_keys::takeFocus(*tile))
            return false;
        real_keys::deliver(*tile, real_keys::kReturn);
        return synth::test::waitUntil([this] { return panel() == nullptr; }, 5000, 20);
    }

    synth::TrackId track;
    synth::ClipId clip;
};

TEST_F(MakeASoundKeysTest, ThePanelTakesTheKeyboardWhenItOpens) {
    auto* header = findHeader(mc->getTimelinePanel(), track);
    ASSERT_NE(header, nullptr);
    ASSERT_TRUE(real_keys::takeFocus(*header));
    ASSERT_TRUE(pressOpensPanel());
    auto* first = panel()->tile(Kind::Grains);
    EXPECT_TRUE(synth::test::waitUntil([first] { return first->hasKeyboardFocus(false); }, 2000, 20))
        << "arrows and Enter would reach nothing";
}

TEST_F(MakeASoundKeysTest, AfterCreateFromATrackHeaderTheKeyOpensThePanelAgain) {
    auto* header = findHeader(mc->getTimelinePanel(), track);
    ASSERT_NE(header, nullptr);
    ASSERT_TRUE(real_keys::takeFocus(*header));
    ASSERT_TRUE(pressOpensPanel());
    ASSERT_TRUE(createFromTheFocusedTile());
    ASSERT_EQ(samplerCount(*mc), 1);
    // The popover hands the keys back as its own window goes, after the fade.
    ASSERT_TRUE(synth::test::waitUntil(
        [this] {
            auto* row = findHeader(mc->getTimelinePanel(), track);
            return row != nullptr && row->hasKeyboardFocus(false);
        },
        2000, 20))
        << "the keys did not come back to the source track";
    EXPECT_TRUE(pressOpensPanel());
}

TEST_F(MakeASoundKeysTest, AfterCreateFromAClipTheKeyOpensThePanelAgain) {
    auto& lanes = mc->getTimelinePanel().getClipLaneArea();
    lanes.setKeyboardClip(clip);
    ASSERT_TRUE(real_keys::takeFocus(lanes));
    ASSERT_TRUE(pressOpensPanel());
    ASSERT_TRUE(createFromTheFocusedTile());
    ASSERT_TRUE(synth::test::waitUntil([&lanes] { return lanes.hasKeyboardFocus(false); }, 2000, 20))
        << "the keys did not come back to the clip lanes";
    EXPECT_TRUE(pressOpensPanel());
}

// The flatten behind the panel drives the real transport; nothing the user sees may move with it.
TEST_F(MakeASoundTest, PreparingTheSoundLeavesThePlayButtonAndPlayheadStill) {
    const auto track = addTrackWithTakes();
    auto& transport = mc->getAudioEngine().getTransport();
    auto& panel = mc->getTimelinePanel();
    auto& play = panel.getTransportBar().getPlayStopButton();
    ASSERT_TRUE(mc->getCommandManager().invokeDirectly(AppCommands::focusTimeline, false));
    ASSERT_TRUE(mc->getBottomDock().isTimelineShowing()) << "the playhead poll runs";
    mc->timerCallback();
    const bool loopBefore = transport.getDisplaySnapshot().looping;
    const double drawnBefore = panel.getPlayhead().getDrawnBeat();

    bool done = false, ok = false;
    ASSERT_TRUE(MainComponentRenderToAudio::flatten(*mc, track, 0.0, 800.0,
                                                    [&](bool success, const synth::maincomponent::AudioTake&) {
                                                        done = true;
                                                        ok = success;
                                                    }));
    int samplesWhileRendering = 0;
    // A sanitizer build needs just over a minute for this render; the wait ends as soon as it is done.
    const auto deadline = juce::Time::getMillisecondCounter() + 240000;
    while (!done && juce::Time::getMillisecondCounter() < deadline) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        if (done)
            break;
        mc->timerCallback();
        if (transport.getPositionSnapshot().playing)
            ++samplesWhileRendering; // positive control: the live transport is rolling
        EXPECT_FALSE(play.getToggleState());
        EXPECT_DOUBLE_EQ(panel.getPlayhead().getDrawnBeat(), drawnBefore);
        EXPECT_EQ(transport.getDisplaySnapshot().looping, loopBefore);
        play.onClick(); // Play while it prepares must not stop the render
    }
    EXPECT_GT(samplesWhileRendering, 0);
    ASSERT_TRUE(done);
    EXPECT_TRUE(ok);
    EXPECT_FALSE(transport.isDisplayHeld()) << "released once the sound is ready";
}

// Preparing stops playback: the button shows stopped once and stays there, and a cancel hands the readouts back.
TEST_F(MakeASoundTest, PreparingWhilePlayingStopsOnceAndCancelReleasesTheReadouts) {
    const auto track = addTrackWithTakes();
    auto& transport = mc->getAudioEngine().getTransport();
    auto& panel = mc->getTimelinePanel();
    auto& play = panel.getTransportBar().getPlayStopButton();
    ASSERT_TRUE(mc->getCommandManager().invokeDirectly(AppCommands::focusTimeline, false));
    ASSERT_TRUE(mc->getBottomDock().isTimelineShowing()) << "the playhead poll runs";
    transport.play();

    bool done = false;
    ASSERT_TRUE(MainComponentRenderToAudio::flatten(
        *mc, track, 0.0, 800.0, [&](bool, const synth::maincomponent::AudioTake&) { done = true; }));
    EXPECT_TRUE(transport.isDisplayHeld());
    mc->timerCallback();
    EXPECT_FALSE(play.getToggleState());
    const double drawn = panel.getPlayhead().getDrawnBeat();
    const double liveAt = transport.getPositionSnapshot().ppq;
    ASSERT_TRUE(synth::test::waitUntil([&] { return done || transport.getPositionSnapshot().ppq != liveAt; }));
    mc->timerCallback();
    EXPECT_DOUBLE_EQ(panel.getPlayhead().getDrawnBeat(), drawn);

    MainComponentRenderToAudio::cancelForTest(*mc);
    const auto deadline = juce::Time::getMillisecondCounter() + 60000;
    while (transport.isDisplayHeld() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    EXPECT_FALSE(transport.isDisplayHeld());
    mc->timerCallback();
    EXPECT_FALSE(play.getToggleState()) << "what the button showed while preparing is what it shows after";
}
