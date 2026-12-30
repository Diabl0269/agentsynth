// Put in the song on a real MainComponent: where the clip lands, that the card stops so nothing plays twice, that one
// undo takes all of it back, and what the toast says. The notes themselves are covered in Timeline/PatternCopy.
#include "SequencerClipsTestFixture.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Layout/PatternDrag.h"
#include "UI/ModuleViews/StepGrid/StepGridComponent.h"

namespace drum_ids = synth::drum_sequencer_ids;
namespace seq_ids = synth::sequencer_ids;

using PutInSongTest = SequencerClipsTest;

TEST_F(PutInSongTest, TheClipLandsOnTheTrackThatPlaysTheCardsKitAndTheCardStops) {
    const auto kit = add("Drum Kit");
    const auto other = trackPlaying(add("Oscillator"));
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0, 4, 8, 12});
    cable(sequencer, kit);
    set(sequencer, drum_ids::kRun, 1.0f);
    const auto tracks = doc().getTracks().size();
    mc->getUndoManager().clearUndoHistory();

    put(sequencer);

    ASSERT_EQ(doc().getTracks().size(), tracks) << "no new track";
    EXPECT_TRUE(doc().getTrack(other)->clips.empty());
    ASSERT_EQ(doc().getTrack(track)->clips.size(), 1u);
    const auto& clip = doc().getTrack(track)->clips[0];
    EXPECT_DOUBLE_EQ(clip.startBeat, 0.0);
    EXPECT_DOUBLE_EQ(clip.lengthBeats, 4.0);
    EXPECT_EQ(clip.notes.size(), 4u);
    EXPECT_FALSE(clip.muted);
    EXPECT_EQ(get(sequencer, drum_ids::kRun), 0.0f) << "or the pattern would play twice";
    EXPECT_TRUE(toast().isEmpty()) << "nothing was left out: " << toast();

    EXPECT_EQ(undoEverything(), 1);
    EXPECT_TRUE(doc().getTrack(track)->clips.empty());
    EXPECT_EQ(get(sequencer, drum_ids::kRun), 1.0f);
}

TEST_F(PutInSongTest, WithNoTrackForTheKitANewOneIsMadeCabledToItInTheSameUndoStep) {
    const auto decoy = add("Oscillator");
    const auto kit = add("Drum Kit");
    const auto sequencer = addDrumSequencer({0, 8});
    cable(sequencer, kit);
    const auto tracks = doc().getTracks().size();
    const auto nodes = graph().getNumNodes();
    mc->getUndoManager().clearUndoHistory();

    put(sequencer);

    ASSERT_EQ(doc().getTracks().size(), tracks + 1);
    const auto& made = doc().getTracks().back();
    EXPECT_EQ(made.kind, synth::TrackKind::Midi);
    ASSERT_EQ(made.clips.size(), 1u);
    EXPECT_EQ(playedFrom(trackInOf(made.id)), std::vector<NodeID>{kit}) << "the kit, not node " << decoy.uid;

    EXPECT_EQ(undoEverything(), 1);
    EXPECT_EQ(doc().getTracks().size(), tracks);
    EXPECT_EQ(graph().getNumNodes(), nodes);
}

TEST_F(PutInSongTest, TheClipGoesAtThePlayheadAndAfterOneThatIsThere) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0});
    cable(sequencer, kit);
    addClip(track, {note(0.0, kKick)}, 2.0, 6.0);
    mc->getAudioEngine().getTransport().locateBeat(4.0);
    mc->getAudioEngine().getTransport().tick(64);

    put(sequencer);
    put(sequencer);

    const auto& clips = doc().getTrack(track)->clips;
    ASSERT_EQ(clips.size(), 3u);
    std::vector<double> starts;
    for (const auto& clip : clips)
        starts.push_back(clip.startBeat);
    std::sort(starts.begin(), starts.end());
    EXPECT_EQ(starts, (std::vector<double>{2.0, 8.0, 12.0}));
}

TEST_F(PutInSongTest, ADropGoesToThatTrackAndBeatAndUnderTheTracksToANewOne) {
    const auto kit = add("Drum Kit");
    const auto own = trackPlaying(kit);
    const auto dropped = trackPlaying(add("Oscillator"));
    const auto sequencer = addDrumSequencer({0});
    cable(sequencer, kit);

    MainComponentSequencerClips::putInSong(*mc, sequencer, MainComponentSequencerClips::Place{dropped, 8.0}, nullptr);
    EXPECT_TRUE(doc().getTrack(own)->clips.empty());
    ASSERT_EQ(doc().getTrack(dropped)->clips.size(), 1u);
    EXPECT_DOUBLE_EQ(doc().getTrack(dropped)->clips[0].startBeat, 8.0);

    const auto tracks = doc().getTracks().size();
    MainComponentSequencerClips::putInSong(*mc, sequencer, MainComponentSequencerClips::Place{std::nullopt, 4.0},
                                           nullptr);
    ASSERT_EQ(doc().getTracks().size(), tracks + 1);
    ASSERT_EQ(doc().getTracks().back().clips.size(), 1u);
    EXPECT_DOUBLE_EQ(doc().getTracks().back().clips[0].startBeat, 4.0);
}

TEST_F(PutInSongTest, TheButtonsPayloadDroppedOnALaneMakesTheClipThere) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0});
    mc->showBottomDockTab(synth::ui::BottomDockComponent::Tab::Timeline);
    auto& state = mc->getTimelinePanel().getViewState();
    const auto row = lanes().getRowLayout();
    const juce::Point<int> at((int)state.beatToX(8.0) + 2, row.rowTop((int)doc().getTracks().size() - 1) + 6);

    juce::DragAndDropTarget& target = lanes();
    const juce::DragAndDropTarget::SourceDetails details(synth::ui::makePatternPayload(sequencer.uid), nullptr, at);
    ASSERT_TRUE(target.isInterestedInDragSource(details));
    EXPECT_FALSE(mc->getGraphEditor().isInterestedInDragSource(details)) << "the canvas makes no module of it";
    target.itemDragEnter(details);
    target.itemDragMove(details);
    target.itemDropped(details);

    ASSERT_EQ(doc().getTrack(track)->clips.size(), 1u);
    EXPECT_DOUBLE_EQ(doc().getTrack(track)->clips[0].startBeat, 8.0);
}

TEST_F(PutInSongTest, ADrumSequencersDensityChanceAndVariationComeAlongAndTheKitKeepsItsOwn) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0, 4});
    cable(sequencer, kit);
    set(sequencer, drum_ids::kDensity, 0.8f);
    set(sequencer, drum_ids::kChance, 0.6f);
    set(sequencer, drum_ids::kVariation, 0.3f);
    juce::MemoryBlock kitBefore, kitAfter;
    graph().getNodeForId(kit)->getProcessor()->getStateInformation(kitBefore);

    put(sequencer);

    ASSERT_EQ(doc().getTrack(track)->clips.size(), 1u);
    const auto& clip = doc().getTrack(track)->clips[0];
    EXPECT_NEAR(clip.variation, 0.3, 1e-3);
    ASSERT_EQ(clip.drumRows.size(), 1u);
    EXPECT_NEAR(clip.drumRows[0].density, 0.8, 1e-3);
    EXPECT_NEAR(clip.drumRows[0].chance, 0.6, 1e-2);
    graph().getNodeForId(kit)->getProcessor()->getStateInformation(kitAfter);
    EXPECT_EQ(kitBefore, kitAfter);
}

TEST_F(PutInSongTest, OnlyThePickedPatternIsCopiedAndTheToastSaysSo) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0, 4, 8, 12});
    cable(sequencer, kit);
    ASSERT_TRUE(module<synth::DrumSequencerModule>(sequencer).setPatternClip(1, kicks({2})));
    set(sequencer, drum_ids::kPattern, 2.0f);

    put(sequencer);

    ASSERT_EQ(doc().getTrack(track)->clips.size(), 1u);
    ASSERT_EQ(doc().getTrack(track)->clips[0].notes.size(), 1u);
    EXPECT_DOUBLE_EQ(doc().getTrack(track)->clips[0].notes[0].startBeat, 0.5);
    EXPECT_EQ(toast(), "The other patterns stay on the card.");
}

TEST_F(PutInSongTest, ACardAtItsOwnTempoSaysTheClipFollowsTheSong) {
    const auto kit = add("Drum Kit");
    trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0});
    cable(sequencer, kit);
    set(sequencer, drum_ids::kSync, 0.0f);
    set(sequencer, drum_ids::kBpm, 90.0f);
    put(sequencer);
    EXPECT_EQ(toast(), "The clip follows the song's tempo.");
}

TEST_F(PutInSongTest, AnEmptyPatternChangesNothingAndSaysWhy) {
    const auto kit = add("Drum Kit");
    trackPlaying(kit);
    const auto sequencer = add("Drum Sequencer");
    cable(sequencer, kit);
    set(sequencer, drum_ids::kRun, 1.0f);
    mc->getUndoManager().clearUndoHistory();

    put(sequencer);

    EXPECT_FALSE(mc->getUndoManager().canUndo());
    EXPECT_EQ(get(sequencer, drum_ids::kRun), 1.0f);
    EXPECT_EQ(mc->getStatusBar().getTransientMessageForTest(),
              "Could not put the pattern in the song: it has no notes");
}

TEST_F(PutInSongTest, ASequencerAndAPolySequencerLandOnTheirInstrumentsTrackToo) {
    for (const char* type : {"Sequencer", "Poly Sequencer"}) {
        const auto instrument = add("Oscillator");
        const auto track = trackPlaying(instrument);
        const auto sequencer = add(type);
        cable(sequencer, instrument);
        set(sequencer, seq_ids::kRun, 1.0f);
        mc->getUndoManager().clearUndoHistory();

        put(sequencer);

        ASSERT_EQ(doc().getTrack(track)->clips.size(), 1u) << type;
        EXPECT_FALSE(doc().getTrack(track)->clips[0].notes.empty()) << type;
        EXPECT_EQ(get(sequencer, seq_ids::kRun), 0.0f) << type;
        EXPECT_EQ(undoEverything(), 1) << type;
        EXPECT_EQ(get(sequencer, seq_ids::kRun), 1.0f) << type;
    }
}

TEST_F(PutInSongTest, TheButtonOnEachCardMakesTheClip) {
    const auto kit = add("Drum Kit");
    const auto drumTrack = trackPlaying(kit);
    const auto drums = addDrumSequencer({0});
    cable(drums, kit);
    auto* drumCard = card(drums);
    ASSERT_NE(drumCard, nullptr);
    auto* view = synth::ui::drumSequencerViewOf(*drumCard);
    ASSERT_NE(view, nullptr);
    view->poll();
    ASSERT_TRUE(view->getPutInSongButton().isEnabled());
    view->getPutInSongButton().onClick();
    EXPECT_EQ(doc().getTrack(drumTrack)->clips.size(), 1u);

    const auto instrument = add("Oscillator");
    const auto track = trackPlaying(instrument);
    const auto steps = add("Sequencer");
    cable(steps, instrument);
    auto* grid =
        dynamic_cast<synth::ui::StepGridComponent*>(card(steps)->getCardBody()->findView(synth::CardView::StepGrid));
    ASSERT_NE(grid, nullptr);
    grid->getTools().getButton(synth::ui::StepGridTools::Tool::PutInSong).onClick();
    EXPECT_EQ(doc().getTrack(track)->clips.size(), 1u);
}

TEST_F(PutInSongTest, TheClipAndTheStoppedCardAreInTheSavedProject) {
    const auto kit = add("Drum Kit");
    trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0, 6});
    cable(sequencer, kit);
    set(sequencer, drum_ids::kRun, 1.0f);
    set(sequencer, drum_ids::kVariation, 0.4f);
    put(sequencer);
    const auto file = tempRoot.getChildFile("put-in-song.agsproj");
    ASSERT_TRUE(mc->saveProjectForTest(file));

    mc = std::make_unique<MainComponent>(std::make_unique<MockProvider>());
    mc->setSize(1600, 900);
    mc->getAudioEngine().suspendDeviceCallback();
    ASSERT_TRUE(mc->openProjectForTest(file));

    ASSERT_EQ(doc().getTracks().back().clips.size(), 1u);
    const auto& clip = doc().getTracks().back().clips[0];
    EXPECT_EQ(clip.notes.size(), 2u);
    EXPECT_NEAR(clip.variation, 0.4, 1e-3);
    ASSERT_EQ(all<synth::DrumSequencerModule>().size(), 1u);
    EXPECT_EQ(get(all<synth::DrumSequencerModule>()[0], drum_ids::kRun), 0.0f);
}
