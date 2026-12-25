// CablesAfterTheirCardTests.cpp
//
// Cables after their card (docs/layout/undo-glide.md): a structural edit that brings a card in with cables grows the
// card fully first and only then grows (or splits) its cables out of its jacks; the edit that takes the card away runs
// the other way round, the cables pulling back first and then the card shrinking and its neighbours closing up. Reduce
// Motion keeps the order with plain fades. One sweep over every structural edit that adds a card plus cables (the Poly
// pill, the track header's Poly switch, the mixer's add, a module dropped on a cable, and the undo of each, plus the
// Delete key), driving both animators on one clock the way their drivers do. A module taken out of a macro still slides
// from the first frame: only the port cards' shrink waits for the cables.

#include "InsertGap/InsertGapTestFixture.h"

#include "../../Macros/MacroContainer/MacroDragTestHelpers.h"
#include "Modules/FilterModule.h"
#include "Modules/OscillatorModule.h"
#include "UI/Graph/CableRetractAnimator/CableRetractAnimator.h"
#include "UI/Graph/InsertGap/InsertGapKeyboard.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include <functional>
#include <set>

using namespace insert_gap_test;

namespace {

struct Mode {
    const char* name;
    bool reduced;
};
const Mode kModes[] = {{"full motion", false}, {"Reduce Motion", true}};

/** Pins full motion or Reduce Motion for one case. */
struct Pin {
    explicit Pin(bool reduced) {
        synth::ui::setAnimationMode(reduced ? AnimationMode::reduced : AnimationMode::full);
        synth::ui::setReducedMotionForTest(reduced);
    }
    ~Pin() {
        synth::ui::setAnimationMode(AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
};

/** The macro border of a step (the macro of the first card the rig grouped, if any), as drawn before the edit. */
struct Border {
    juce::String id;
    juce::Rectangle<int> before;
};

Border borderOf(GraphEditor& editor) {
    const auto& all = editor.getMacros().getAll();
    if (all.empty() || editor.getMacros().isEffectivelyCollapsed(all.front().id))
        return {};
    return {all.front().id, editor.paintedMacroHullBounds(all.front().id)};
}

/** Groups `nodes` into one open macro: a track's cards sit in a border like this. */
void groupIntoOpenMacro(GraphEditor& editor, const std::vector<juce::AudioProcessorGraph::NodeID>& nodes) {
    editor.setSelectedNodes(nodes);
    const auto id = editor.getMacroController().groupSelectionIntoMacro(/*autoCreatePorts=*/true);
    ASSERT_FALSE(id.isEmpty());
    editor.getMacroController().setMacroCollapsed(id, false);
    editor.finishCardGlideForTest();
    editor.finishHullGlideForTest();
    editor.finishCableRetractForTest();
}

/** All three animators at `ms` after the edit, the way their VBlank drivers step them: cards, cables and border. */
void at(GraphEditor& editor, double ms) {
    editor.getCardGlideForTest().applyTimelineAtMs(ms);
    editor.getCableRetractForTest().applyAtMs(ms);
    editor.advanceHullGlideForTest(ms);
}

juce::Rectangle<int> painted(GraphEditor& editor, const Border& border) {
    return editor.paintedMacroHullBounds(border.id);
}
juce::Rectangle<int> landed(GraphEditor& editor, const Border& border) {
    return editor.getMacroController().macroHullBounds(border.id);
}

/** A border that closes or opens with its card (docs/layout/undo-glide.md): until `from` (when the card's own motion
 *  starts) it is drawn as before the edit, it is on its way halfway through `span`, and it is where it lands when the
 *  card's motion ends at `to`. `moves` says the edit changes the border at all. */
void expectBorderWithCard(GraphEditor& editor, const Border& border, double from, double to, bool moves) {
    if (border.id.isEmpty())
        return;
    const auto final = landed(editor, border);
    if (moves)
        ASSERT_NE(final, border.before) << "the edit changes the border";
    at(editor, 0.0);
    EXPECT_EQ(painted(editor, border), border.before) << "the border starts as it was";
    if (from > 1.0) {
        at(editor, from * 0.5);
        EXPECT_EQ(painted(editor, border), border.before) << "and holds while the card has not started";
        at(editor, from - 1.0);
        EXPECT_EQ(painted(editor, border), border.before) << "up to the card's first frame";
    }
    if (moves) {
        at(editor, from + (to - from) * 0.5);
        EXPECT_NE(painted(editor, border), border.before) << "it moves with the card";
        EXPECT_NE(painted(editor, border), final) << "and is still on its way halfway through";
    }
    at(editor, to);
    EXPECT_EQ(painted(editor, border), final) << "it lands together with the card";
}

/** 0 until the cable motion has started (its progress is 0 through the hold), then rising: grow opacity reads it. */
float cablesMoved(GraphEditor& editor) { return editor.getCableRetractForTest().growOpacity(); }

std::set<uint32_t> nodeIds(AudioEngine& engine) {
    std::set<uint32_t> ids;
    for (auto* node : engine.getGraph().getNodes())
        ids.insert(node->nodeID.uid);
    return ids;
}

/** A card came in with cables: the cables wait until it has grown, then move. */
void expectCardThenCables(GraphEditor& editor, uint32_t entering, const Border& border = {}, bool moves = false) {
    auto& cards = editor.getCardGlideForTest();
    auto& cables = editor.getCableRetractForTest();
    ASSERT_GE(cards.enterGhostCount(), 1) << "the card grows in";
    ASSERT_TRUE(cables.isLive()) << "its cables move";
    const double grown = cards.timeline().grownAtMs();
    ASSERT_GT(grown, 0.0);
    expectBorderWithCard(editor, border, cards.timeline().beforeGrowMs(), grown, moves);
    EXPECT_NEAR(cables.holdMs(), grown, 0.5) << "the cables are held for exactly the card's grow";

    at(editor, 0.0);
    EXPECT_EQ(cablesMoved(editor), 0.0f);
    at(editor, cards.timeline().beforeGrowMs() + cards.timeline().growMs() * 0.5);
    EXPECT_FALSE(cards.ghostRectFor(entering).isEmpty()) << "mid-grow the card is still a growing ghost";
    EXPECT_EQ(cablesMoved(editor), 0.0f) << "and no cable has started out of it";
    at(editor, grown - 1.0);
    EXPECT_EQ(cablesMoved(editor), 0.0f) << "not even on the grow's last frame";
    at(editor, grown + cables.durationMs() * 0.5);
    EXPECT_GT(cablesMoved(editor), 0.0f) << "once grown, the cables run";
    at(editor, grown + cables.durationMs());
    EXPECT_EQ(cablesMoved(editor), 1.0f) << "and land after their own length";
}

/** A card went with cables: the cables pull back first, then the card shrinks. */
void expectCablesThenCard(GraphEditor& editor, uint32_t leaving, const Border& border = {}, bool moves = false) {
    auto& cards = editor.getCardGlideForTest();
    auto& cables = editor.getCableRetractForTest();
    ASSERT_GE(cards.exitGhostCount(), 1) << "the card shrinks away";
    ASSERT_TRUE(cables.isLive()) << "its cables move";
    EXPECT_EQ(cables.holdMs(), 0.0) << "the cables start at once";
    const double lead = cards.timeline().leadMs;
    EXPECT_DOUBLE_EQ(lead, cables.durationMs()) << "the card waits exactly the cables' length";
    expectBorderWithCard(editor, border, lead, cards.timeline().exitEndMs(), moves);

    at(editor, 0.0);
    const auto whole = cards.ghostRectFor(leaving);
    ASSERT_FALSE(whole.isEmpty());
    at(editor, lead * 0.5);
    EXPECT_GT(cablesMoved(editor), 0.0f) << "the cables are pulling back";
    EXPECT_EQ(cards.ghostRectFor(leaving), whole) << "while the card is still whole";
    at(editor, lead + cards.timeline().exitMs() * 0.5);
    EXPECT_EQ(cablesMoved(editor), 1.0f) << "the cables are in before the card shrinks";
    if (!synth::ui::prefersReducedMotion())
        EXPECT_LT(cards.ghostRectFor(leaving).getWidth(), whole.getWidth()) << "then the card shrinks";
}

// ---- The Poly click and the track header's Poly switch ----

using NodeID = juce::AudioProcessorGraph::NodeID;

struct PolyRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    NodeID source, osc, adsr, vca;

    PolyRig() {
        engine.getGraph().setPlayConfigDetails(2, 2, 44100.0, 512);
        undo.setGraphEditor(&editor);
        editor.setSize(3000, 1600);
        editor.getCardGlideForTest().setForceAnimateForTest(true); // not on screen: the glide is what is under test
        editor.getCableRetractForTest().setForceMotionForTest(true);
        source = add("Midi Input", 320);
        osc = add("Oscillator", 640);
        adsr = add("ADSR", 960);
        vca = add("VCA", 1280);
        const int midi = juce::AudioProcessorGraph::midiChannelIndex;
        engine.getGraph().addConnection({{source, midi}, {osc, midi}});
        engine.getGraph().addConnection({{source, midi}, {adsr, midi}});
        engine.getGraph().addConnection({{osc, 0}, {vca, 0}});
        engine.getGraph().addConnection({{adsr, 0}, {vca, 1}});
        groupIntoOpenMacro(editor, {source, osc, adsr, vca}); // a track: its cards sit inside a macro border
    }
    ~PolyRig() { land(); }
    NodeID add(const juce::String& type, int x) {
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule(type));
        node->properties.set("uuid", juce::Uuid().toDashedString());
        node->properties.set("x", x);
        node->properties.set("y", 100);
        editor.updateComponents();
        return node->nodeID;
    }
    void land() {
        editor.finishCardGlideForTest();
        editor.finishCableRetractForTest();
        editor.finishHullGlideForTest();
    }
};

struct PolyEdit {
    const char* name;
    std::function<void(PolyRig&, bool)> click;
};
const PolyEdit kPolyEdits[] = {
    {"Poly pill", [](PolyRig& r, bool on) { r.editor.getPolyChain().polyPillClicked(r.osc, on); }},
    {"Track header Poly switch", [](PolyRig& r, bool on) { r.editor.getPolyChain().trackPolyClicked(r.source, on); }},
};

} // namespace

TEST(CablesAfterTheirCard, APolyClickGrowsThePolyMidiCardFirstAndThenItsCables) {
    for (const auto& mode : kModes)
        for (const auto& edit : kPolyEdits) {
            SCOPED_TRACE(std::string(edit.name) + ", " + mode.name);
            Pin pin(mode.reduced);
            PolyRig rig;
            const auto before = nodeIds(rig.engine);
            const auto border = borderOf(rig.editor);
            ASSERT_FALSE(border.id.isEmpty());
            edit.click(rig, true);
            uint32_t added = 0;
            for (auto id : nodeIds(rig.engine))
                if (before.count(id) == 0)
                    added = id;
            ASSERT_NE(added, 0u) << "the click added the Poly MIDI node";
            expectCardThenCables(rig.editor, added, border,
                                 /*moves=*/false); // this rig's Poly MIDI sits inside the border
            rig.land();

            // Cmd+Z: the cables pull back into the card first, then it shrinks away and the border closes with it;
            // redo grows it again first.
            const auto withPolyUndo = borderOf(rig.editor);
            ASSERT_TRUE(rig.undo.undo());
            expectCablesThenCard(rig.editor, added, withPolyUndo, /*moves=*/true);
            rig.land();
            const auto monoRedo = borderOf(rig.editor);
            ASSERT_TRUE(rig.undo.redo());
            uint32_t back = 0;
            for (auto id : nodeIds(rig.engine))
                if (before.count(id) == 0)
                    back = id;
            expectCardThenCables(rig.editor, back, monoRedo, /*moves=*/true);
            rig.land();

            // Switching back to mono is the same departure as the undo.
            const auto withPoly = borderOf(rig.editor);
            edit.click(rig, false);
            expectCablesThenCard(rig.editor, back, withPoly, /*moves=*/false); // the click pulls no neighbour back
        }
}

namespace {

struct InsertRig {
    Canvas c;
    std::vector<NodeID> row;
    explicit InsertRig(bool reduced)
        : c(reduced ? AnimationMode::reduced : AnimationMode::full) {
        synth::ui::setReducedMotionForTest(reduced);
        row = c.filterRow(3, 400, 400, 120);
        for (size_t i = 0; i + 1 < row.size(); ++i) { // every jack, as a real chain is wired (an insert needs it)
            const int jacks = dynamic_cast<ModuleBase*>(c.card(row[i])->getModule())->getVisibleOutputPortCount();
            for (int j = 0; j < jacks; ++j)
                c.editor.connectPorts(row[i], j, row[i + 1], j, false, false);
        }
        land();
        groupIntoOpenMacro(c.editor, row); // the chain sits in a macro border, as a track does
        c.editor.getCableRetractForTest().setForceMotionForTest(true);
        c.editor.getCardGlideForTest().setForceAnimateForTest(true); // not on screen: a glide only arms when forced
    }
    void land() {
        c.editor.finishCardGlideForTest();
        c.editor.finishCableRetractForTest();
        c.editor.finishHullGlideForTest();
    }
};

} // namespace

TEST(CablesAfterTheirCard, TheMixerAddGrowsItsCardBeforeItsCablesDrawOut) {
    for (const auto& mode : kModes) {
        SCOPED_TRACE(mode.name);
        InsertRig w(mode.reduced);
        auto& graph = w.c.engine.getGraph();
        const auto border = borderOf(w.c.editor);
        const auto added =
            synth::insertModuleAfterNode(w.c.editor, w.c.undo, w.c.editor.getMacros(), "VCA", w.row[1],
                                         [&](NodeID node) { return graph.addConnection({{w.row[1], 0}, {node, 0}}); });
        ASSERT_NE(added.uid, 0u);
        expectCardThenCables(w.c.editor, added.uid, border);
        w.land();
    }
}

TEST(CablesAfterTheirCard, AModuleDroppedOnACableGrowsInBeforeTheCableSplitsToIt) {
    for (const auto& mode : kModes) {
        SCOPED_TRACE(mode.name);
        InsertRig w(mode.reduced);
        const auto spot = between(w.c.rect(w.row[0]), w.c.rect(w.row[1]));
        const auto border = borderOf(w.c.editor);
        w.c.libraryEnter("Delay", spot); // the gap opens (and its border with it) before the drop
        w.land();
        const auto added = w.c.libraryDrop("Delay", spot);
        ASSERT_NE(added.uid, 0u);
        if (!mode.reduced)
            EXPECT_GT(w.c.editor.getCableRetractForTest().numSplitHalves(), 0u) << "the cable splits to the new card";
        expectCardThenCables(w.c.editor, added.uid, border);
        w.land();

        // Cmd+Z: the halves run back together first, then the module shrinks away and the row closes up.
        const auto withCard = borderOf(w.c.editor);
        ASSERT_TRUE(w.c.undo.undo());
        expectCablesThenCard(w.c.editor, added.uid, withCard);
        w.land();
    }
}

TEST(CablesAfterTheirCard, TheDeleteKeyRunsTheCablesTogetherBeforeTheCardShrinks) {
    for (const auto& mode : kModes) {
        SCOPED_TRACE(mode.name);
        InsertRig w(mode.reduced);
        const auto border = borderOf(w.c.editor);
        w.c.editor.setSelectedNodes({w.row[1]});
        ASSERT_TRUE(w.c.editor.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        expectCablesThenCard(w.c.editor, w.row[1].uid, border);
        w.land();
    }
}

// The origin rule (docs/layout/animation.md "Origin"): a card grows from the point its reverse shrinks to.
TEST(CablesAfterTheirCard, ADeletedCardShrinksToThePointItsUndoGrowsItFrom) {
    InsertRig w(false);
    auto& cards = w.c.editor.getCardGlideForTest();
    w.c.editor.setSelectedNodes({w.row[1]});
    ASSERT_TRUE(w.c.editor.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    at(w.c.editor, cards.timeline().leadMs + cards.timeline().exitMs() * 0.5);
    const auto leaving = cards.ghostRectFor(w.row[1].uid);
    w.land();
    ASSERT_TRUE(w.c.undo.undo());
    at(w.c.editor, cards.timeline().beforeGrowMs() + cards.timeline().growMs() * 0.5);
    ASSERT_EQ(cards.enterGhostCount(), 1);
    juce::Rectangle<float> coming;
    for (auto* card : w.c.editor.getModuleComponents())
        if (card != nullptr && !cards.ghostRectFor(card->getNodeId().uid).isEmpty())
            coming = cards.ghostRectFor(card->getNodeId().uid);
    ASSERT_FALSE(leaving.isEmpty());
    ASSERT_FALSE(coming.isEmpty());
    EXPECT_NEAR(coming.getCentreX(), leaving.getCentreX(), 1);
    EXPECT_NEAR(coming.getCentreY(), leaving.getCentreY(), 1);
    w.land();
    synth::ui::setReducedMotionForTest(std::nullopt);
}

// Held on purpose: a module taken out of a macro slides from the first frame on undo and redo
// (CardGlideMacroTakeOutUndo). Cables that leave still go first, but only the port cards' shrink waits for them; the
// module's slide never does, and no arriving cable waits for a port card.
TEST(CablesAfterTheirCard, AMacroTakeOutStillSlidesItsModuleFromTheFirstFrame) {
    synth::ui::setAnimationMode(AnimationMode::full);
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    undo.setGraphEditor(&editor);
    editor.setSize(3200, 1200);
    editor.getCardGlideForTest().setForceAnimateForTest(true);
    auto a = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 100, 100);
    auto b = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 100, 300);
    auto outside = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 900, 100);
    const auto uuidB = uuidOf(engine, b);
    editor.connectPorts(outside, 0, b, 0, /*isMidi=*/false);
    editor.connectPorts(a, 0, b, 1, /*isMidi=*/false);
    editor.setSelectedNodes({a, b});
    const auto macroId = editor.getMacroController().groupSelectionIntoMacro(/*autoCreatePorts=*/true);
    ASSERT_FALSE(macroId.isEmpty());
    editor.getMacroController().setMacroCollapsed(macroId, false);
    dragBodyBy(*findComponent(editor, b), {2400, 0}, kCmdClick);
    editor.finishCardGlideForTest();
    editor.finishHullGlideForTest();
    for (const bool redo : {false, true}) {
        SCOPED_TRACE(redo ? "redo" : "undo");
        ASSERT_TRUE(redo ? undo.redo() : undo.undo());
        EXPECT_EQ(editor.getCableRetractForTest().holdMs(), 0.0) << "no cable waits for a port card";
        EXPECT_GT(editor.getCardGlideForTest().timeline().at(16.0).gap, 0.0f)
            << "the module slides from the first frame";
        EXPECT_NE(findComponent(editor, nodeIdForUuid(engine, uuidB)), nullptr);
        editor.finishCardGlideForTest();
        editor.finishCableRetractForTest();
        editor.finishHullGlideForTest();
    }
    synth::ui::setAnimationMode(AnimationMode::followSystem);
}

// Cables that leave are seen going: they keep full opacity until their end is at the source jack and fade only over the
// last stretch, and the retract runs long enough to follow. Sampled frame by frame on a Poly undo.
TEST(CablesAfterTheirCard, ARetractingCableIsFullyDrawnUntilItsEndIsAtTheSourceJack) {
    Pin pin(false);
    PolyRig rig;
    rig.editor.getPolyChain().polyPillClicked(rig.osc, true);
    rig.land();
    ASSERT_TRUE(rig.undo.undo());
    auto& cables = rig.editor.getCableRetractForTest();
    ASSERT_TRUE(cables.hasDepartures());
    EXPECT_GE(cables.durationMs(), 300.0) << "long enough to see where the cables go";
    EXPECT_LE(cables.durationMs(), 350.0);
    const auto start = cables.ghosts();
    ASSERT_FALSE(start.empty());
    const auto distance = [&](const CableRetractAnimator::VisibleCable& c) { return c.p2.getDistanceFrom(c.p1); };
    for (int frame = 0; frame <= 40; ++frame) {
        const float t = static_cast<float>(frame) / 40.0f;
        cables.applyTweenAt(t);
        if (t <= 0.85f) {
            EXPECT_EQ(cables.opacity(), 1.0f) << "still fully drawn at " << t;
        }
        if (cables.opacity() < 1.0f) {
            const auto now = cables.ghosts();
            for (size_t i = 0; i < now.size(); ++i)
                EXPECT_LT(distance(now[i]), 0.03f * distance(start[i])) << "fading only once the end is at the jack";
        }
    }
    EXPECT_EQ(cables.opacity(), 0.0f) << "and gone at the end";
}

// The border of a track closes with the card that leaves, frame by frame as the VBlank steps both (16 ms): it holds
// around the card while the card is big, never cuts through it, and lands on its final shape on the frame the card is
// removed, with no step of its own there. Sampled at the frames a VBlank presents, not at three instants: matching the
// border to a timeline at a few instants let it run ahead of the card and jump on the last frame.
namespace {
constexpr double kFrameMs = 16.0;

/** Runs a card-leaving step from the first frame to the one that removes the card, checking the border on each. */
void expectBorderClosesInStepWithTheLeavingCard(GraphEditor& editor, const Border& border, uint32_t leaving) {
    auto& cards = editor.getCardGlideForTest();
    ASSERT_GE(cards.exitGhostCount(), 1);
    const auto exitEnd = cards.timeline().exitEndMs();
    const auto final = landed(editor, border);
    ASSERT_NE(final, border.before) << "the step changes the border";
    juce::Rectangle<int> last = border.before;
    int ghostFrames = 0;
    at(editor, 0.0);
    const auto whole = cards.ghostRectFor(leaving);
    ASSERT_FALSE(whole.isEmpty());
    for (double ms = 0.0; ms <= exitEnd + kFrameMs; ms += kFrameMs) {
        at(editor, std::min(ms, exitEnd));
        const auto now = painted(editor, border);
        const auto ghost = cards.ghostRectFor(leaving);
        if (!ghost.isEmpty() &&
            ghost.getWidth() >= MacroHullGlide::kLetGoBelowScale * whole.getWidth()) { // until the border lets go of it
            ++ghostFrames;
            EXPECT_TRUE(now.toFloat().contains(ghost)) << "the border encloses the card at " << ms << " ms: border "
                                                       << now.toString() << " card " << ghost.toString();
        }
        const auto step =
            std::max({std::abs(now.getX() - last.getX()), std::abs(now.getY() - last.getY()),
                      std::abs(now.getRight() - last.getRight()), std::abs(now.getBottom() - last.getBottom())});
        EXPECT_LE(step, 60) << "no jump: the border moved " << step << " px at " << ms << " ms: " << last.toString()
                            << " -> " << now.toString();
        last = now;
    }
    EXPECT_GT(ghostFrames, 3) << "the card is on screen for several frames";
    EXPECT_EQ(last, final) << "the border is on its final shape when the card is gone";
}
} // namespace

TEST(CablesAfterTheirCard, TheTrackBorderClosesInStepWithTheLeavingPolyCardWithNoJumpAtTheEnd) {
    Pin pin(false);
    PolyRig rig;
    const auto before = nodeIds(rig.engine);
    rig.editor.getPolyChain().polyPillClicked(rig.osc, true);
    rig.land();
    uint32_t added = 0;
    for (auto id : nodeIds(rig.engine))
        if (before.count(id) == 0)
            added = id;
    ASSERT_NE(added, 0u);
    // As in the project the card was seen in: the Poly MIDI card sits under the track's other cards, so the border's
    // bottom is its bottom and closing it takes the border a long way.
    for (auto* card : rig.editor.getModuleComponents())
        if (card != nullptr && card->getNodeId().uid == added) {
            auto* node = rig.engine.getGraph().getNodeForId(card->getNodeId());
            node->properties.set("x", 700);
            node->properties.set("y", 560);
            card->setTopLeftPosition(700, 560);
        }
    rig.editor.updateComponents();
    rig.land();
    const auto border = borderOf(rig.editor);
    ASSERT_TRUE(rig.undo.undo());
    expectBorderClosesInStepWithTheLeavingCard(rig.editor, border, added);
}
