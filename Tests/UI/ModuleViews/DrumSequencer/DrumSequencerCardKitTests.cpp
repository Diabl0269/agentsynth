// DrumSequencerCardKitTests.cpp -- the Drum Sequencer and the Drum Kit it plays: the rows follow the cabled kit and go
// back when it is uncabled, and the kit's "Drum machine" button adds one sequencer, cabled, as one undo step, then only
// moves to it. Kinds: sibling-gap, silent-disabled, late-wired-hook.
#include "../../../Modules/DrumSequencer/DrumSequencerTestSupport.h"
#include "DrumSequencerCardFixture.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadShown.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/InstrumentChrome.h"

using namespace drumcard_test;

namespace {

NodeID onlySequencer(CardCanvas& canvas) {
    NodeID found;
    int count = 0;
    for (auto* node : canvas.engine.getGraph().getNodes())
        if (dynamic_cast<synth::DrumSequencerModule*>(node->getProcessor()) != nullptr) {
            found = node->nodeID;
            ++count;
        }
    return count == 1 ? found : NodeID{};
}

struct KitScene {
    CardCanvas canvas;
    NodeID kit;

    KitScene() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        kit = canvas.add(std::make_unique<DrumKitModule>(), 900, 200);
        canvas.editor.updateComponents();
        canvas.undo.getUndoManager().clearUndoHistory();
    }
    DrumKitModule& module() { return *dynamic_cast<DrumKitModule*>(canvas.processor(kit)); }
    juce::Button& button() { return *canvas.card(kit)->getInstrumentChrome()->editorButton(); }
    /** Two seconds of the card's 15 Hz ticks: the button looks for a track and a sequencer now and then. */
    void refresh() {
        for (int i = 0; i < 30; ++i)
            canvas.card(kit)->timerCallback();
    }
    void pressButton() { button().onClick(); }
};

} // namespace

TEST(DrumSequencerCardKit, RowsTakeTheCabledKitsPadsAndGoBackWhenItIsUncabled) {
    DrumCard c;
    c.tick();
    EXPECT_EQ(c.grid().kitRows(), nullptr);
    EXPECT_TRUE(c.view().getHint().contains("Cable Midi Out to a Drum Kit")) << c.view().getHint();

    const auto kitId = c.addKit(900, 40);
    auto& kit = *dynamic_cast<DrumKitModule*>(c.canvas.processor(kitId));
    c.connect(c.id, kitId);
    c.tick();
    ASSERT_NE(c.grid().kitRows(), nullptr);
    EXPECT_FALSE(c.view().getHint().contains("Cable")) << c.view().getHint();
    EXPECT_GE(c.grid().rowOfPitch(kit.pad(0).note), 0);

    synth::ui::setPadShownUndoably(&c.canvas.undo, &c.canvas.engine.getGraph(), kit, 0, false);
    c.tick();
    EXPECT_LT(c.grid().rowOfPitch(kit.pad(0).note), 0) << "a hidden pad has no row";

    c.canvas.engine.getGraph().disconnectNode(kitId);
    c.tick();
    EXPECT_EQ(c.grid().kitRows(), nullptr);
    EXPECT_GE(c.grid().rowOfPitch(kKick), 0) << "the default rows are back";
}

TEST(DrumSequencerCardKit, TheKitCanGoAwayWhileTheCardFollowsIt) {
    DrumCard c;
    const auto kitId = c.addKit(900, 40);
    c.connect(c.id, kitId);
    c.tick();
    ASSERT_NE(c.grid().kitRows(), nullptr);
    c.canvas.editor.selectModule(kitId, false);
    c.canvas.editor.deleteSelection();
    c.tick();
    EXPECT_EQ(c.grid().kitRows(), nullptr);
    c.click(kKick, 0);
    EXPECT_EQ(c.notes().size(), 1u);
}

TEST(DrumSequencerCardKit, TheKitsButtonIsLiveAndSaysItWillAddASequencer) {
    KitScene scene;
    auto& button = scene.button();
    EXPECT_TRUE(button.isEnabled());
    EXPECT_EQ(button.getTitle(), "Drum machine");
    EXPECT_TRUE(button.getTooltip().contains("Add a Drum Sequencer")) << button.getTooltip();
    EXPECT_TRUE(button.getWantsKeyboardFocus());
}

TEST(DrumSequencerCardKit, TheKitsButtonAddsOneCabledSequencerAsOneUndoStepThenOnlyMovesToIt) {
    KitScene scene;
    scene.pressButton();
    const auto added = onlySequencer(scene.canvas);
    ASSERT_NE(added, NodeID{});
    EXPECT_EQ(synth::ui::kitPlayedBy(scene.canvas.engine.getGraph(), added), scene.kit);
    EXPECT_EQ(synth::ui::drumSequencerPlaying(scene.canvas.engine.getGraph(), scene.kit), added);
    scene.refresh();
    EXPECT_TRUE(scene.button().getTooltip().contains("Go to"));

    scene.pressButton();
    EXPECT_EQ(onlySequencer(scene.canvas), added) << "pressed again it adds nothing";

    ASSERT_TRUE(scene.canvas.undo.undo());
    EXPECT_EQ(onlySequencer(scene.canvas), NodeID{});
    EXPECT_TRUE(scene.canvas.engine.getGraph().getConnections().empty());
    EXPECT_FALSE(scene.canvas.undo.canUndo()) << "the module and its cable were one step";
    ASSERT_TRUE(scene.canvas.undo.redo());
    EXPECT_NE(onlySequencer(scene.canvas), NodeID{});
}

TEST(DrumSequencerCardKit, AnAddedSequencerHasTheKitsRowsAndItsFinalHeightAtOnce) {
    KitScene scene;
    for (int pad = 1; pad < 6; ++pad)
        synth::ui::setPadShownUndoably(nullptr, nullptr, scene.module(), pad, false);
    scene.pressButton();
    auto* card = scene.canvas.card(onlySequencer(scene.canvas));
    ASSERT_NE(card, nullptr);
    auto& view = *synth::ui::drumSequencerViewOf(*card);
    ASSERT_NE(view.getGrid().kitRows(), nullptr);
    EXPECT_LT(view.getGrid().rowOfPitch(scene.module().pad(1).note), 0);
    const auto bounds = card->getBounds();
    EXPECT_EQ(view.getHeight(), view.currentLayoutHeight());
    for (int i = 0; i < 6; ++i)
        view.poll();
    EXPECT_EQ(card->getBounds(), bounds) << "nothing moves on a later tick";
    EXPECT_FALSE(bounds.intersects(scene.canvas.card(scene.kit)->getBounds()));
}

TEST(DrumSequencerCardKit, TheKitsButtonPutsTheKeyboardOnTheFirstStep) {
    KitScene scene;
    scene.pressButton();
    auto& grid = synth::ui::drumSequencerViewOf(*scene.canvas.card(onlySequencer(scene.canvas)))->getGrid();
    EXPECT_EQ(grid.getFocusCell().row, 0);
    EXPECT_EQ(grid.getFocusCell().step, 0);
}

TEST(DrumSequencerCardKit, WithATrackPlayingTheKitTheButtonOpensTheTimelinesGridAndAddsNothing) {
    KitScene scene;
    int opened = 0;
    scene.canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
    scene.canvas.editor.drumKit.openDrumMachine = [&opened](NodeID) { ++opened; };
    scene.refresh();
    scene.pressButton();
    EXPECT_EQ(opened, 1);
    EXPECT_EQ(onlySequencer(scene.canvas), NodeID{});
}

TEST(DrumSequencerCardKit, ALoadedProjectsCardsStayWhereTheyWereSaved) {
    DrumCard c;
    const auto kitId = c.addKit(900, 40);
    const auto below = c.canvas.add(std::make_unique<DrumKitModule>(), 40, 40 + c.card().getHeight() + 40);
    c.canvas.editor.updateComponents();
    c.connect(c.id, kitId);
    const auto place = c.card(below).getPosition();
    c.tick(12);
    EXPECT_EQ(c.card(below).getPosition(), place) << "a tick is not an edit: it never moves a neighbour";
}

TEST(DrumSequencerCardKit, AClickSoundsTheKitsPadOnlyWhenOneIsCabled) {
    DrumCard c;
    c.click(kKick, 0); // no kit: silent, and no crash
    const auto kitId = c.addKit(900, 40);
    c.connect(c.id, kitId);
    c.tick();
    auto& kit = *dynamic_cast<DrumKitModule*>(c.canvas.processor(kitId));
    kit.prepareToPlay(48000.0, 256);
    const int before = kit.lastPlayedPad();
    c.click(kSnare, 2);
    juce::AudioBuffer<float> buffer(kit.getTotalNumOutputChannels(), 256);
    juce::MidiBuffer midi;
    kit.processBlock(buffer, midi);
    EXPECT_NE(kit.lastPlayedPad(), before);
    EXPECT_EQ(kit.pad(kit.lastPlayedPad()).note, kSnare);
}
