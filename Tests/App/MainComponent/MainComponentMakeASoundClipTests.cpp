// Make a sound's New audio clip (docs/timeline/take-comping.md#make-a-sound): the flattened file as one clip on a new
// audio track. It sounds like what it was made from, is one undo step and comes back with the project.
#include "MakeASoundTestFixture.h"

using namespace make_a_sound_test;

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
