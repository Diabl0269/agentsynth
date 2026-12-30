// Copy to sequencer on a real MainComponent: which cards the clip's menu offers and why there are none, that the copy
// and the muted clip are one undo step, a new card cabled to the clip's instrument, and a clip dragged onto a card.
#include "SequencerClipsTestFixture.h"

namespace drum_ids = synth::drum_sequencer_ids;
namespace seq_ids = synth::sequencer_ids;

namespace {

std::vector<juce::PopupMenu::Item> itemsOf(const juce::PopupMenu& menu) {
    std::vector<juce::PopupMenu::Item> out;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (!it.getItem().isSeparator)
            out.push_back(it.getItem());
    return out;
}

} // namespace

class CopyToSequencerTest : public SequencerClipsTest {
protected:
    std::optional<juce::PopupMenu::Item> menuRow(synth::ClipId clip) {
        for (const auto& item : itemsOf(lanes().buildClipContextMenu(clip, {0, 0})))
            if (item.text.startsWith("Copy to sequencer"))
                return item;
        return std::nullopt;
    }
    juce::StringArray offered(synth::ClipId clip) {
        juce::StringArray names;
        const auto row = menuRow(clip);
        if (row.has_value() && row->subMenu != nullptr)
            for (const auto& item : itemsOf(*row->subMenu))
                names.add(item.text);
        return names;
    }
    /** Takes away the sequencer a new song starts with, so only the test's own cards are offered. */
    void removeTheStartingSequencer() {
        for (const auto id : all<synth::SequencerModuleBase>())
            graph().removeNode(id);
        mc->getGraphEditor().updateComponents();
    }
    /** Chooses `name` under Copy to sequencer. */
    void choose(synth::ClipId clip, const juce::String& name) {
        const auto row = menuRow(clip);
        ASSERT_TRUE(row.has_value() && row->subMenu != nullptr);
        for (const auto& item : itemsOf(*row->subMenu))
            if (item.text == name) {
                ASSERT_TRUE(static_cast<bool>(item.action)) << "a menu row must do something";
                item.action();
                return;
            }
        FAIL() << name << " is not offered: " << offered(clip).joinIntoString(", ");
    }
};

TEST_F(CopyToSequencerTest, ADrumClipReplacesTheCardsPickedPatternAndIsMutedInOneUndoStep) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0, 1, 2});
    ASSERT_TRUE(module<synth::DrumSequencerModule>(sequencer).setPatternClip(1, kicks({3})));
    set(sequencer, drum_ids::kPattern, 2.0f);
    add("Sequencer"); // never offered for a drum clip
    const auto clip = addClip(track, {note(0.0, kKick), note(1.0, kSnare)});
    mc->getUndoManager().clearUndoHistory();
    const auto names = offered(clip);
    ASSERT_EQ(names.size(), 2) << names.joinIntoString(", ");
    EXPECT_EQ(names[1], "New Drum Sequencer");

    choose(clip, names[0]);

    auto& drums = module<synth::DrumSequencerModule>(sequencer);
    ASSERT_EQ(drums.getPattern(1).clip.notes.size(), 2u);
    EXPECT_EQ(drums.getPattern(0).clip.notes.size(), 3u) << "only the picked pattern";
    EXPECT_TRUE(doc().getClip(clip)->muted) << "or both would play";
    EXPECT_TRUE(toast().isEmpty()) << toast();

    EXPECT_EQ(undoEverything(), 1);
    EXPECT_EQ(module<synth::DrumSequencerModule>(sequencer).getPattern(1).clip.notes.size(), 1u);
    EXPECT_FALSE(doc().getClip(clip)->muted);
}

TEST_F(CopyToSequencerTest, HitsThatShareAStepAreCountedInTheToast) {
    const auto track = trackPlaying(add("Drum Kit"));
    const auto sequencer = addDrumSequencer({});
    const auto clip = addClip(track, {note(0.0, kKick), note(0.0, kKick), note(1.0, kSnare)});
    choose(clip, offered(clip)[0]);
    EXPECT_EQ(module<synth::DrumSequencerModule>(sequencer).getPattern(0).clip.notes.size(), 2u);
    EXPECT_EQ(toast(), "Copied 2 of 3 notes. 1 note shared a step.");
}

TEST_F(CopyToSequencerTest, ANewDrumSequencerIsCabledToTheKitAndUndoTakesItAway) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto clip = addClip(track, {note(0.0, kKick), note(2.0, kKick)});
    mc->getUndoManager().clearUndoHistory();

    choose(clip, "New Drum Sequencer");

    const auto made = all<synth::DrumSequencerModule>();
    ASSERT_EQ(made.size(), 1u);
    EXPECT_EQ(playedFrom(made[0]), std::vector<NodeID>{kit});
    EXPECT_EQ(module<synth::DrumSequencerModule>(made[0]).getPattern(0).clip.notes.size(), 2u);
    EXPECT_TRUE(doc().getClip(clip)->muted);

    EXPECT_EQ(undoEverything(), 1) << "the card, its pattern and the mute together";
    EXPECT_TRUE(all<synth::DrumSequencerModule>().empty());
    EXPECT_FALSE(doc().getClip(clip)->muted);
}

TEST_F(CopyToSequencerTest, AMelodicClipGoesToASequencerOrAPolySequencer) {
    removeTheStartingSequencer();
    const auto track = trackPlaying(add("Oscillator"));
    addDrumSequencer({0}); // never offered for a melodic clip
    const auto mono = add("Sequencer");
    const auto poly = add("Poly Sequencer");
    const auto clip = addClip(track, {note(0.0, 60), note(0.25, 64), note(0.5, 67)});
    const auto names = offered(clip);
    ASSERT_EQ(names.size(), 4) << names.joinIntoString(", ");
    EXPECT_TRUE(names.contains("New Sequencer"));
    EXPECT_TRUE(names.contains("New Poly Sequencer"));

    for (const auto id : {mono, poly}) {
        doc().setClipMuted(clip, false);
        mc->getUndoManager().clearUndoHistory();
        const auto name = mc->getGraphEditor().getModuleTitle(id, graph().getNodeForId(id)->getProcessor());
        const auto before = module<synth::SequencerModuleBase>(id).getPattern();
        choose(clip, name);
        const auto& after = module<synth::SequencerModuleBase>(id).getPattern();
        EXPECT_EQ(after.steps[1].pitch, 64) << name;
        EXPECT_TRUE(doc().getClip(clip)->muted) << name;
        EXPECT_EQ(undoEverything(), 1) << name;
        EXPECT_EQ(module<synth::SequencerModuleBase>(id).getPattern().steps, before.steps) << name;
        EXPECT_FALSE(doc().getClip(clip)->muted) << name;
    }
}

TEST_F(CopyToSequencerTest, ADisabledRowSaysWhyThereIsNoTarget) {
    removeTheStartingSequencer();
    const auto track = trackPlaying(add("Drum Kit"));
    const auto empty = addClip(track, {});
    auto row = menuRow(empty);
    ASSERT_TRUE(row.has_value());
    EXPECT_FALSE(row->isEnabled);
    EXPECT_EQ(row->text, "Copy to sequencer (no notes)");

    const auto audio = addTrack(Panel::kAddAudioTrackMenuId);
    const auto sound = doc().addClip(audio, 0.0, 4.0, "Take");
    ASSERT_TRUE(doc().setClipAsset(sound, "Audio/take.wav", 0.0));
    row = menuRow(sound);
    ASSERT_TRUE(row.has_value());
    EXPECT_FALSE(row->isEnabled);
    EXPECT_EQ(row->text, "Copy to sequencer (audio has no notes)");

    const auto silent = addTrack(Panel::kAddMidiTrackMenuId);
    for (const auto& connection : graph().getConnections())
        if (connection.source.nodeID == trackInOf(silent))
            graph().removeConnection(connection);
    const auto clip = addClip(silent, {note(0.0, 60)});
    row = menuRow(clip);
    ASSERT_TRUE(row.has_value());
    EXPECT_FALSE(row->isEnabled);
    EXPECT_EQ(row->text, "Copy to sequencer (its track plays no instrument)");
}

TEST_F(CopyToSequencerTest, AClipLetGoOnAFittingCardIsCopiedAndOnAnotherKindSaysWhy) {
    const auto track = trackPlaying(add("Drum Kit"));
    const auto clip = addClip(track, {note(0.0, kKick)});
    auto& link = lanes().sequencerLink();
    // The header, not the middle: a tall card's middle can lie behind the bottom dock.
    const auto headerOf = [this](NodeID id) { return card(id)->localPointToGlobal(juce::Point<int>(60, 12)); };
    const auto whatIsAt = [this](juce::Point<int> screen) {
        const auto* hit = mc->getComponentAt(mc->getLocalPoint(nullptr, screen));
        return hit != nullptr ? std::string(typeid(*hit).name()) + " " + hit->getBounds().toString().toStdString()
                              : std::string("nothing");
    };
    mc->setVisible(true);                             // what is under a point is only asked of components on show
    mc->getWelcomeScreenForTest()->setVisible(false); // it lies over the canvas until a project is opened
    mc->getGraphEditor().setSize(1200, 800);

    const auto steps = add("Sequencer"); // on top of the canvas at (100, 100)
    card(steps)->toFront(false);
    ASSERT_TRUE(link.clipOver(clip, headerOf(steps)))
        << "over a sequencer the clip is not moved, but the pointer is on " << whatIsAt(headerOf(steps));
    link.clipDropped(clip, headerOf(steps));
    EXPECT_FALSE(doc().getClip(clip)->muted);
    EXPECT_EQ(toast(), "Nothing was copied: a Drum Kit's clip goes to a Drum Sequencer");

    const auto drums = addDrumSequencer({});
    card(drums)->toFront(false);
    ASSERT_TRUE(link.clipOver(clip, headerOf(drums)));
    link.clipDropped(clip, headerOf(drums));
    link.clipOver({}, std::nullopt);
    EXPECT_TRUE(doc().getClip(clip)->muted);
    EXPECT_EQ(module<synth::DrumSequencerModule>(drums).getPattern(0).clip.notes.size(), 1u);
}

// A pattern put in the song and copied back is the pattern it was, and only one of the two is ever heard.
TEST_F(CopyToSequencerTest, ThereAndBackKeepsThePatternAndNeverPlaysBoth) {
    const auto kit = add("Drum Kit");
    const auto track = trackPlaying(kit);
    const auto sequencer = addDrumSequencer({0, 3, 6, 10});
    cable(sequencer, kit);
    set(sequencer, drum_ids::kRun, 1.0f);
    const auto stepsOf = [&] {
        std::vector<double> starts;
        for (const auto& each : module<synth::DrumSequencerModule>(sequencer).getPattern(0).clip.notes)
            starts.push_back(each.startBeat);
        std::sort(starts.begin(), starts.end());
        return starts;
    };
    const auto before = stepsOf();

    put(sequencer);
    ASSERT_EQ(doc().getTrack(track)->clips.size(), 1u);
    const auto clip = doc().getTrack(track)->clips[0].id;
    EXPECT_FALSE(doc().getClip(clip)->muted);
    EXPECT_EQ(get(sequencer, drum_ids::kRun), 0.0f);

    choose(clip, offered(clip)[0]);
    EXPECT_EQ(stepsOf(), before);
    EXPECT_TRUE(doc().getClip(clip)->muted);
}
