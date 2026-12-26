// DrumKitPadModDotTests.cpp
// The mod dot on a Drum Kit pad knob is a real control: a press-drag on it changes the amount of the picked pad's own
// cable, as one undo step. A cable whose pad is not picked parks at the card's left edge by the pad panel, apart from
// any other, and picking a pad glides the ends between the knob and that place under Full, Reduce Motion and Off.
//
// Kinds: dead-control (the dot painted but no press reached a gesture), motion-over-time (the pick glides the ends).

#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../CardBody/CardCanvas.h"
#include "../GraphEditor/GraphEditorTestHelpers.h"
#include "../ModDot/SlotKnobPanel.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/GraphEditor/CableEndGlide.h"
#include "UI/Graph/GraphEditor/GraphEditorPaintMemo.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModuleComponent/DrumKitPads/DrumPadGrid.h"
#include "UI/Graph/ModuleComponent/ParkedDotMetrics.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitChrome.h"
#include <map>

using namespace cardbody_test;
using synth::ui::AnimationMode;
using synth::ui::DrumKitChrome;
using synth::ui::DrumKitPadsSection;
using PadParam = DrumKitModule::PadParam;

namespace {

juce::AudioParameterFloat* amountParam(juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    return node != nullptr ? dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(node->getProcessor(), "amount"))
                           : nullptr;
}

// An LFO on the Kick's Level and one on the Snare's Level, each through its own attenuverter at 0.5.
struct PadDotScene {
    CardCanvas canvas;
    NodeID kitId;
    std::map<int, NodeID> atten; // pad index -> its cable's attenuverter
    std::map<int, int> channel;  // pad index -> its Level's slot channel

    PadDotScene() {
        kitId = canvas.add(std::make_unique<DrumKitModule>(), 700, 0);
        for (int pad : {0, 1}) {
            const auto lfo = canvas.add(synth::AIStateMapper::createModule("LFO"), 0, pad * 300);
            channel[pad] = kit().bindModSlot("pad" + juce::String(pad + 1) + "Level");
            atten[pad] = canvas.engine.addModRouting(lfo, 0, kitId, channel[pad]);
            auto* amount = amountParam(canvas.engine.getGraph(), atten[pad]);
            amount->setValueNotifyingHost(amount->convertTo0to1(0.5f));
        }
        refresh();
    }
    void refresh() {
        canvas.editor.updateComponents();
        canvas.editor.timerCallback();
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(kitId)); }
    ModuleComponent& card() { return *canvas.card(kitId); }
    DrumKitPadsSection& pads() { return dynamic_cast<DrumKitChrome*>(card().getInstrumentChrome())->getPads(); }
    juce::Slider& levelKnob() { return pads().controls().knob(PadParam::Level); }
    CableEndGlide& glide() { return graph_editor_paint::CanvasMemo::of(canvas.editor)->cableEndGlide(); }
    float amount(int pad) { return amountParam(canvas.engine.getGraph(), atten[pad])->get(); }

    void pick(int pad) {
        auto& grid = pads().grid();
        grid.mouseDown(makeModuleClickWithMods(grid, grid.padBounds(pad).getCentre(),
                                               juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier)));
        refresh();
    }
    std::map<int, GraphEditor::VisibleCable> cables() {
        std::map<int, GraphEditor::VisibleCable> out;
        for (const auto& c : canvas.editor.buildVisibleCables())
            if (c.destNodeId == kitId.uid)
                out[c.destChannel] = c;
        return out;
    }
    juce::Point<float> end(int pad) { return cables().at(channel[pad]).p2; }
    // Pad `pad`'s tile in the grid, in canvas space.
    juce::Rectangle<float> tile(int pad) {
        auto& grid = pads().grid();
        return card().getLocalArea(&grid, grid.padBounds(pad)).toFloat() + card().getPosition().toFloat();
    }
    juce::Point<float> knobEnd(int pad) {
        return card().getPosition().toFloat() + *card().getModTargetKnobAnchor(channel[pad]);
    }
};

// Pad `shown` is picked: its cable ends on the Level knob with a dot, the other pad's parks by the pad panel.
void expectPicked(PadDotScene& scene, int shown) {
    const int other = 1 - shown;
    const auto cables = scene.cables();
    ASSERT_EQ(cables.count(scene.channel[shown]), 1u);
    ASSERT_EQ(cables.count(scene.channel[other]), 1u);
    ASSERT_TRUE(scene.card().getModTargetKnobAnchor(scene.channel[shown]).has_value());
    EXPECT_TRUE(cables.at(scene.channel[shown]).landsOnKnob);
    EXPECT_LT(scene.end(shown).getDistanceFrom(scene.knobEnd(shown)), 0.5f);
    auto* dot = scene.card().getModDotButton(scene.channel[shown]);
    ASSERT_NE(dot, nullptr);
    EXPECT_TRUE(dot->isVisible());
    EXPECT_TRUE(dot->getTitle().startsWith(scene.levelKnob().getTitle() + " modulation")) << "named for the pad";
    EXPECT_TRUE(dot->getTooltip().isNotEmpty());

    EXPECT_FALSE(scene.card().getModTargetKnobAnchor(scene.channel[other]).has_value());
    EXPECT_FALSE(cables.at(scene.channel[other]).landsOnKnob);
    EXPECT_TRUE(cables.at(scene.channel[other]).parkedEnd);
    const auto tile = scene.tile(other);
    const float radius = ModuleComponent::kKnobLandingDotDiameter * 0.5f;
    EXPECT_NEAR(scene.end(other).x, tile.getRight() - synth::ui::kParkedEdgeMargin - radius, 0.5f)
        << "the dot stands 10 px in from the pad tile's right edge";
    EXPECT_NEAR(scene.end(other).y, tile.getCentreY(), 0.5f) << "level with the tile's middle";
    // Regression test for FRO2221: the 7 px dot crossed the tile's border.
    EXPECT_LE(scene.end(other).x + radius, tile.getRight() - synth::ui::kParkedEdgeMargin + 0.01f)
        << "the dot clears the tile's border on the right";
    const auto parked =
        juce::Rectangle<float>(scene.end(other).x - radius, scene.end(other).y - radius, radius * 2.0f, radius * 2.0f);
    const auto tileLocal = tile.toNearestInt().withZeroOrigin();
    const auto origin = tile.getPosition();
    EXPECT_FALSE(parked.intersects(synth::ui::DrumPadGrid::nameBounds(tileLocal).toFloat() + origin))
        << "the dot never touches the pad's name";
    EXPECT_FALSE(parked.intersects(synth::ui::DrumPadGrid::colourDotBounds(tileLocal) + origin))
        << "or the tile's own colour dot";
    EXPECT_LE(scene.end(other).y + radius, tile.getBottom() - 1.0f) << "and the one below";
    EXPECT_GE(scene.end(other).y, tile.getY());
    EXPECT_LE(scene.end(other).y, tile.getBottom()) << "level with the tile";
    EXPECT_GT(scene.end(other).getDistanceFrom(scene.end(shown)), 3.0f);
}

} // namespace

TEST(DrumKitPadModDot, ThePickedPadsCableEndsOnItsKnobAndTheOtherParksByThePanel) {
    PadDotScene scene;
    scene.pick(1);
    ASSERT_EQ(scene.pads().controls().boundPad(), 1);
    expectPicked(scene, 1);
    scene.pick(0);
    expectPicked(scene, 0);
}

// Regression test for FRO1677: a press-drag on a pad knob's mod dot did nothing.
TEST(DrumKitPadModDot, DraggingThePadDotChangesOnlyThatPadsCableInOneUndoStep) {
    PadDotScene scene;
    for (int pad : {1, 0}) {
        SCOPED_TRACE(pad);
        scene.pick(pad);
        while (scene.canvas.undo.canUndo())
            scene.canvas.undo.undo();
        scene.refresh();
        auto& knob = scene.levelKnob();
        const auto dot =
            knob.getLocalPoint(&scene.card(), scene.card().getModTargetKnobAnchor(scene.channel[pad])->roundToInt());
        const float before = scene.amount(pad), otherBefore = scene.amount(1 - pad);
        const auto plain = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
        knob.mouseDown(makeModuleClickWithMods(knob, dot, plain));
        knob.mouseDrag(makeModuleClickWithMods(knob, dot + juce::Point<int>(0, 20), plain));
        knob.mouseUp(makeModuleClickWithMods(knob, dot + juce::Point<int>(0, 20), plain));
        EXPECT_NEAR(scene.amount(pad), before - 0.20f, 0.01f) << "the picked pad's own amount moved";
        EXPECT_FLOAT_EQ(scene.amount(1 - pad), otherBefore) << "the other pad's cable did not";
        ASSERT_TRUE(scene.canvas.undo.undo());
        EXPECT_NEAR(scene.amount(pad), before, 1e-4f);
        EXPECT_FALSE(scene.canvas.undo.canUndo()) << "the drag is one undo step";
    }
}

TEST(DrumKitPadModDot, PickingAPadGlidesTheCableEndsUnderFullMotion) {
    PadDotScene scene;
    scene.pick(1);
    const auto snareFrom = scene.end(1), kickFrom = scene.end(0);
    FadeAnimateGuard guard;
    scene.pick(0);
    ASSERT_TRUE(scene.glide().isLive()) << "the knobs are on the kick at once, so the ends start gliding at once";
    EXPECT_LT(scene.end(1).getDistanceFrom(snareFrom), 0.5f) << "the first frame has not moved";
    scene.glide().advanceForTest(0.5f);
    const auto snareMid = scene.end(1), kickMid = scene.end(0);
    scene.glide().completeForTest();
    EXPECT_FALSE(scene.glide().isLive());
    EXPECT_LT(snareMid.getDistanceFrom(snareFrom + (scene.end(1) - snareFrom) * 0.5f), 0.5f);
    EXPECT_LT(kickMid.getDistanceFrom(kickFrom + (scene.end(0) - kickFrom) * 0.5f), 0.5f);
    expectPicked(scene, 0);
}

TEST(DrumKitPadModDot, UnderReduceMotionThePickIsAPlainMove) {
    PadDotScene scene;
    scene.pick(1);
    const auto kickFrom = scene.end(0);
    FadeAnimateGuard guard(AnimationMode::reduced);
    scene.pick(0);
    ASSERT_TRUE(scene.glide().isLive());
    EXPECT_LT(scene.end(0).getDistanceFrom(kickFrom), 0.5f);
    scene.glide().completeForTest();
    EXPECT_FALSE(scene.glide().isLive());
    expectPicked(scene, 0);
}

TEST(DrumKitPadModDot, WithAnimationsOffTheEndsLandAtOnce) {
    PadDotScene scene;
    scene.pick(1);
    FadeAnimateGuard guard(AnimationMode::off);
    scene.pick(0);
    EXPECT_FALSE(scene.glide().isLive());
    EXPECT_FALSE(scene.glide().isDriverRunningForTest());
    expectPicked(scene, 0);
}

// Regression test for FRO1797: a cable to a pad not picked parked at the top of the pad panel, naming no pad.
TEST(DrumKitPadModDot, AnLFOOnKicksLevelWithSnarePickedEndsOnTheKickTilesRightEdge) {
    PadDotScene scene;
    scene.pick(1);
    const auto tile = scene.tile(0);
    EXPECT_NEAR(scene.end(0).x, tile.getRight() - 13.5f, 0.5f);
    EXPECT_GE(scene.end(0).y, tile.getY());
    EXPECT_LE(scene.end(0).y, tile.getBottom());
    EXPECT_NE(scene.tile(1), tile);
}

TEST(DrumKitPadModDot, AHiddenKickPadFallsBackToTheTopOfThePadPanel) {
    PadDotScene scene;
    scene.pick(1);
    ASSERT_TRUE(scene.kit().setPadShown(0, false));
    scene.pads().grid().refresh();
    scene.refresh();
    ASSERT_FALSE(scene.pads().grid().isPadVisible(0));
    const auto cardPos = scene.card().getPosition().toFloat();
    const auto panelTop = scene.card().getLocalPoint(&scene.pads().controls(), juce::Point<int>()).y;
    EXPECT_NEAR(scene.end(0).x, cardPos.x + 10.0f, 0.5f);
    EXPECT_GE(scene.end(0).y, cardPos.y + (float)panelTop - 0.5f);
}

TEST(DrumKitPadModDot, AParkedEndDrawsTheLandingDotAndAPressOnItPicksTheCableUp) {
    PadDotScene scene;
    scene.pick(1);
    const auto cable = scene.cables().at(scene.channel[0]);
    ASSERT_TRUE(cable.parkedEnd);
    auto* content = scene.card().getParentComponent();
    juce::Image image(juce::Image::ARGB, 40, 40, true, juce::SoftwareImageType());
    juce::Graphics g(image);
    g.setOrigin(-(int)cable.p2.x + 20, -(int)cable.p2.y + 20);
    content->paintEntireComponent(g, false);
    const auto wanted = scene.canvas.editor.colourForCable(cable);
    EXPECT_EQ(image.getPixelAt(20, 20).getRed(), wanted.getRed());
    EXPECT_EQ(image.getPixelAt(20, 20).getBlue(), wanted.getBlue());

    auto& grid = scene.pads().grid();
    const auto dot = (cable.p2 - scene.card().getPosition().toFloat()).roundToInt();
    EXPECT_FALSE(grid.hitTest(grid.getLocalPoint(&scene.card(), dot).x, grid.getLocalPoint(&scene.card(), dot).y))
        << "the grid lets the press through at the dot";
    scene.card().mouseDown(makeModuleClickWithMods(scene.card(), dot, plainLeftClick()));
    EXPECT_FALSE(scene.canvas.editor.isCableDragFrom(scene.card())) << "a press alone is not yet a drag";
    scene.card().mouseDrag(makeModuleClickWithMods(scene.card(), dot + juce::Point<int>(0, 12), plainLeftClick()));
    EXPECT_TRUE(scene.canvas.editor.isCableDragFrom(scene.card()));
    EXPECT_EQ(grid.picked(), 1) << "no pad was picked by the press";
    scene.canvas.editor.cancelLiveDragGestures();
}

namespace {

// A kit with no pad cable and one LFO beside it.
struct BareKit {
    CardCanvas canvas;
    NodeID kitId = canvas.add(std::make_unique<DrumKitModule>(), 700, 0);
    NodeID lfoId = canvas.add(synth::AIStateMapper::createModule("LFO"), 0, 0);
    BareKit() {
        canvas.editor.updateComponents();
        canvas.editor.timerCallback();
    }
    DrumKitModule& kit() { return *dynamic_cast<DrumKitModule*>(canvas.processor(kitId)); }
    ModuleComponent& card() { return *canvas.card(kitId); }
    juce::Slider& levelKnob() {
        return dynamic_cast<DrumKitChrome*>(card().getInstrumentChrome())->getPads().controls().knob(PadParam::Level);
    }
};

} // namespace

TEST(DrumKitPadModDot, ReturnOnAnUnmodulatedPadKnobOpensItsMenuAndEscLeavesNoSlotAndNoUndoStep) {
    BareKit f;
    slot_knob_test::Panel panel(f.canvas);
    ASSERT_TRUE(slot_knob_test::focusByTab(f.card(), f.levelKnob()));

    EXPECT_TRUE(f.card().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_NE(panel.get(), nullptr);
    EXPECT_EQ(f.kit().modChannelForParam("pad1Level"), -1) << "opening claims nothing";
    EXPECT_TRUE(panel.get()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    panel.held.reset();

    EXPECT_EQ(f.kit().modChannelForParam("pad1Level"), -1);
    EXPECT_FALSE(f.canvas.undo.canUndo());
}

TEST(DrumKitPadModDot, ShiftF10AndRightClickOnAnUnmodulatedPadKnobListModulate) {
    BareKit f;
    ASSERT_TRUE(slot_knob_test::focusByTab(f.card(), f.levelKnob()));
    EXPECT_TRUE(slot_knob_test::shiftF10FirstItem(f.canvas, f.card()).startsWith("Modulate '"));
    const auto menu = rightClickOnCard(f.card(), f.levelKnob());
    juce::PopupMenu::MenuItemIterator it(menu);
    ASSERT_TRUE(it.next());
    EXPECT_TRUE(it.getItem().text.startsWith("Modulate '"));
}

TEST(DrumKitPadModDot, AFirstSourceFromTheMenuClaimsTheSlotAndUndoFreesIt) {
    BareKit f;
    slot_knob_test::Panel panel(f.canvas);
    ASSERT_TRUE(slot_knob_test::focusByTab(f.card(), f.levelKnob()));
    ASSERT_TRUE(f.card().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));

    panel.addSource(f.lfoId);

    const int channel = f.kit().modChannelForParam("pad1Level");
    ASSERT_GE(channel, 0);
    EXPECT_TRUE(slot_knob_test::routedTo(f.canvas, f.kitId, channel));
    EXPECT_EQ(panel.get()->destChannel(), channel);

    f.canvas.undo.undo();
    panel.get()->syncFromGraph();
    EXPECT_EQ(f.kit().modChannelForParam("pad1Level"), -1);
    EXPECT_TRUE(f.canvas.engine.getModulationRoutings().empty());
    EXPECT_EQ(panel.get()->destChannel(), -1) << "the open panel forgets the freed channel";

    f.canvas.undo.redo();
    EXPECT_TRUE(slot_knob_test::routedTo(f.canvas, f.kitId, f.kit().modChannelForParam("pad1Level")));
}

TEST(DrumKitPadModDot, ANewModuleAsTheFirstSourceKeepsTheClaimedSlot) {
    BareKit f;
    slot_knob_test::Panel panel(f.canvas);
    ASSERT_TRUE(slot_knob_test::focusByTab(f.card(), f.levelKnob()));
    ASSERT_TRUE(f.card().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));

    panel.get()->pickNewModule("LFO", 0);

    const int channel = f.kit().modChannelForParam("pad1Level");
    ASSERT_GE(channel, 0);
    EXPECT_TRUE(slot_knob_test::routedTo(f.canvas, f.kitId, channel));
}

TEST(DrumKitPadModDot, AnLfoModulatorAddedToABarePadKnobKeepsItsSlot) {
    BareKit f;
    ASSERT_NE(f.canvas.editor.addLfoModulator(f.kitId, "pad1Level").uid, 0u);
    const int channel = f.kit().modChannelForParam("pad1Level");
    ASSERT_GE(channel, 0);
    EXPECT_TRUE(slot_knob_test::routedTo(f.canvas, f.kitId, channel));
}

TEST(DrumKitPadModDot, ADotsPanelClaimsAgainAfterItsLastSourceIsRemoved) {
    PadDotScene scene;
    slot_knob_test::Panel panel(scene.canvas);
    const auto spare = scene.canvas.add(synth::AIStateMapper::createModule("LFO"), 0, 900);
    scene.refresh();
    auto* dot = scene.card().getModDotButton(scene.channel[0]);
    ASSERT_NE(dot, nullptr);
    scene.canvas.editor.getModDot().openPopover(scene.kitId, scene.channel[0], *dot);
    ASSERT_NE(panel.get(), nullptr);

    scene.canvas.editor.getModDot().removeSource(scene.kitId, scene.channel[0], scene.atten[0]);
    panel.get()->syncFromGraph();
    EXPECT_EQ(scene.kit().modChannelForParam("pad1Level"), -1);
    EXPECT_EQ(panel.get()->destChannel(), -1);

    panel.addSource(spare);
    const int channel = scene.kit().modChannelForParam("pad1Level");
    ASSERT_GE(channel, 0);
    EXPECT_TRUE(slot_knob_test::routedTo(scene.canvas, scene.kitId, channel));
}

// Regression test for FRO2571: the ring on a slot knob vanished at once when its last source went and freed the slot.
TEST(DrumKitPadModDot, ThePadKnobsRingFadesOutOnUndoAndBackInOnRedo) {
    BareKit f;
    slot_knob_test::expectRingFadesOut(
        f.canvas, f.kitId, f.lfoId, f.levelKnob(), [&f] { f.canvas.undo.undo(); }, /*redo*/ true);
}

TEST(DrumKitPadModDot, ThePadKnobsRingFadesOutWhenItsLastSourceIsRemoved) {
    BareKit f;
    slot_knob_test::expectRingFadesOut(
        f.canvas, f.kitId, f.lfoId, f.levelKnob(),
        [&f] {
            const int channel = f.kit().modChannelForParam("pad1Level");
            const auto sources = synth::ui::knobModSources(f.canvas.editor, f.kitId, channel);
            ASSERT_EQ(sources.size(), 1u);
            f.canvas.editor.getModDot().removeSource(f.kitId, channel, sources[0].attenuverterId);
        },
        /*redo*/ false);
}
