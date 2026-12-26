// Connecting a jack to a whole module: which jack it lands on (PortModuleMatch), picking a module, a jack or a knob on
// the canvas from the port panel, the small list when the module leaves a choice, and a cable let go on a card's body.
// docs/layout/cables.md#connecting-to-a-whole-module, #picking-on-the-canvas.

#include "PortPanelTestFixture.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Graph/CanvasPick/PickThroughVeil.h"
#include "UI/Graph/ModDot/KnobModSources.h"
#include "UI/Graph/PortPanel/CableCardDrop.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Graph/PortPanel/PortModuleMatch.h"
#include "UI/Layout/ReducedMotion.h"

namespace {

using synth::ui::ModuleMatch;
using synth::ui::PortRef;
using NodeID = juce::AudioProcessorGraph::NodeID;
using Kind = ModuleMatch::Kind;

const juce::KeyPress kEsc(juce::KeyPress::escapeKey);
const juce::KeyPress kDown(juce::KeyPress::downKey);
const juce::KeyPress kReturn(juce::KeyPress::returnKey);

struct ModuleFixture {
    AudioEngine engine;
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;
    std::unique_ptr<juce::Component> held;
    int menus = 0; // times the empty-canvas menu opened
    int nextX = 40;

    ModuleFixture() {
        synth::ui::setReducedMotionForTest(true);
        engine.initialise();
        engine.getGraph().clear();
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        editor->setSize(2600, 1400);
        editor->setVisible(true); // a cable lands only on what shows
        editor->getPortPanel().panelLauncher = [this](std::unique_ptr<juce::Component> content, juce::Component&,
                                                      juce::Rectangle<int>) { held = std::move(content); };
        editor->setShowCanvasContextMenuHookForTest([this](juce::PopupMenu&) { ++menus; });
    }
    ~ModuleFixture() {
        held.reset();
        editor.reset();
        engine.shutdown();
        synth::ui::setReducedMotionForTest(std::nullopt);
    }

    NodeID add(const juce::String& type) {
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule(type));
        node->properties.set("x", nextX);
        node->properties.set("y", 40);
        nextX += 600;
        engine.updateModuleNames();
        editor->updateComponents();
        editor->timerCallback();
        return node->nodeID;
    }
    ModuleComponent* card(NodeID id) {
        for (auto* c : editor->getModuleComponents())
            if (c != nullptr && c->getNodeId() == id)
                return c;
        return nullptr;
    }
    // A spot on the card's body that is no jack and no knob.
    juce::Point<int> body(NodeID id) {
        auto* c = card(id);
        for (int y = 6; y < c->getHeight(); y += 3)
            for (int x = c->getWidth() / 2; x < c->getWidth() - 30; x += 5)
                if (!c->getPortForPoint({x, y}) && !c->getModTargetPortForPoint({x, y}))
                    return c->localPointToGlobal(juce::Point<int>(x, y));
        ADD_FAILURE() << "no empty spot on the card";
        return {};
    }
    PortConnectionsPanel* open(NodeID id, int jack, bool isInput) {
        auto* c = card(id);
        const auto port = c->getPortForPoint(c->getPortCenter(jack, isInput));
        if (!port.has_value())
            return nullptr;
        editor->getPortPanel().open(*c, *port);
        return editor->getPortPanel().getPanel();
    }
    static void press(synth::ui::ModDotCanvasPicker& picker, juce::Point<int> screen) {
        picker.mouseDown(makeModuleClickWithMods(picker, picker.getLocalPoint(nullptr, screen), plainLeftClick()));
    }
    static void hover(synth::ui::ModDotCanvasPicker& picker, juce::Point<int> screen) {
        const auto at = picker.getLocalPoint(nullptr, screen);
        picker.mouseMove(portEvent(picker, at, at));
    }
    void drag(NodeID from, int jack, bool isInput, juce::Point<int> screen) {
        auto* c = card(from);
        editor->beginConnectionDrag(c, jack, isInput, false, c->localPointToGlobal(c->getPortCenter(jack, isInput)));
        editor->dragConnection(screen);
    }
    int cables() { return (int)editor->buildVisibleCables().size(); }
    ModuleMatch match(NodeID from, int jack, bool isInput, NodeID to) {
        return synth::ui::matchModule(*editor, PortRef{from, jack, isInput, false}, to);
    }
};

} // namespace

TEST_F(GraphEditorTest, AnOutputLandsOnTheOneFreeJackOfItsKindAndNeverOnASidechain) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor"), lfo = f.add("LFO"), adsr = f.add("ADSR"),
               vca = f.add("VCA");

    const auto audio = f.match(noise, 0, false, comp);
    ASSERT_EQ(audio.kind, Kind::Connect);
    EXPECT_EQ(audio.target.portName, "Audio");
    EXPECT_EQ(f.match(adsr, 0, false, vca).kind, Kind::Connect) << "one CV input";

    const auto choice = f.match(lfo, 0, false, comp);
    ASSERT_EQ(choice.kind, Kind::Choose) << "no CV jack: the person says which";
    EXPECT_EQ(choice.choices.size(), 2u);
    EXPECT_EQ(f.match(adsr, 0, false, noise).kind, Kind::Nothing) << "a module with no jack for it";

    synth::ui::PortConnector::connectToJack(*f.editor, PortRef{noise, 0, false, false}, audio.target.jack);
    const auto taken = f.match(noise, 0, false, comp);
    ASSERT_EQ(taken.kind, Kind::Choose) << "the natural input is fed: it never falls through to Key by itself";
    EXPECT_TRUE(taken.choices.front().connected);
}

TEST_F(GraphEditorTest, AnInputChoosesAmongAModulesOutputsByTheSameRule) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor");
    const auto match = f.match(comp, 0, true, noise);
    ASSERT_EQ(match.kind, Kind::Connect);
    EXPECT_FALSE(match.target.jack.isInput);
    EXPECT_EQ(match.target.jack.node, noise);
}

TEST_F(GraphEditorTest, APressOnAModulesBodyConnectsAndThePanelStaysWithTheNewRowSelected) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor");
    auto* panel = f.open(noise, 0, false);
    ASSERT_NE(panel, nullptr);
    panel->startPick();
    auto* picker = panel->canvasPicker();
    ASSERT_NE(picker, nullptr);

    f.hover(*picker, f.body(comp));
    EXPECT_EQ(picker->labelText(), "Connect Noise to Audio");
    f.press(*picker, f.body(comp));

    EXPECT_FALSE(panel->isPicking()) << "one pick ends picking";
    EXPECT_EQ(f.editor->getPortPanel().getPanel(), panel) << "and the panel stays";
    ASSERT_EQ(panel->rowCount(), 1);
    EXPECT_TRUE(panel->rowAt(0)->isSelected());
    EXPECT_GE(f.cables(), 1);
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.cables(), 0) << "one undo step";
    EXPECT_FALSE(f.undo.canUndo());
}

TEST_F(GraphEditorTest, AnAudioOutputPicksAKnobAsModulationAndAJackAsAFullCable) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), filter = f.add("Filter"), comp = f.add("Compressor");
    auto* panel = f.open(noise, 0, false);
    ASSERT_NE(panel, nullptr);
    panel->startPick();
    auto* picker = panel->canvasPicker();
    auto* card = f.card(filter);
    const auto knobs = card->modTargetPorts();
    ASSERT_FALSE(knobs.empty());
    const auto knob = card->localPointToGlobal(knobs.front().area.getCentre());
    f.hover(*picker, knob);
    EXPECT_TRUE(picker->labelText().startsWith("Modulate ") && picker->labelText().endsWith(", +25%"))
        << picker->labelText().toStdString();

    f.press(*picker, knob);

    auto routings = f.engine.getModulationRoutings();
    ASSERT_EQ(routings.size(), 1u);
    EXPECT_EQ(routings[0].sourceNodeID, noise);
    EXPECT_NEAR(synth::ui::attenuverterAmount(f.engine.getGraph(), routings[0].attenuverterNodeID), 0.25f, 0.01f);
    ASSERT_EQ(panel->rowCount(), 1);
    EXPECT_TRUE(panel->rowAt(0)->isSelected());

    const auto jacks = f.card(comp)->drawnInputJackIndices();
    // A jack pressed directly is the target, whatever the module's own match would have been.
    panel->startPick();
    picker = panel->canvasPicker();
    const auto keyJack = std::find_if(jacks.begin(), jacks.end(), [&](int jack) {
        return synth::ui::jackName(*f.editor, PortRef{comp, jack, true, false}) == "Key";
    });
    ASSERT_NE(keyJack, jacks.end());
    const auto key = f.card(comp)->localPointToGlobal(f.card(comp)->getPortCenter(*keyJack, true));
    f.hover(*picker, key);
    EXPECT_EQ(picker->labelText(), "Connect to Key, full level");
    f.press(*picker, key);
    EXPECT_EQ(panel->rowCount(), 2);
    EXPECT_EQ(f.engine.getModulationRoutings().size(), 1u) << "a plain cable";
}

TEST_F(GraphEditorTest, AModuleWithAChoiceOpensTheListAndEscapeStepsBackListThenPickThenPanel) {
    ModuleFixture f;
    const auto lfo = f.add("LFO"), comp = f.add("Compressor");
    auto* panel = f.open(lfo, 0, false);
    ASSERT_NE(panel, nullptr);
    int closed = 0;
    panel->onDismiss = [&] { ++closed; };
    panel->startPick();
    auto* picker = panel->canvasPicker();
    f.hover(*picker, f.body(comp));
    EXPECT_EQ(picker->labelText(), "Connect to " + f.card(comp)->cardTitle());

    f.press(*picker, f.body(comp));
    auto* list = picker->choiceList();
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(list->headerText(), "Connect LFO to");
    EXPECT_EQ(list->rowCount(), 2);
    EXPECT_EQ(f.cables(), 0) << "nothing until a row is chosen";
    EXPECT_TRUE(picker->labelText().isEmpty()) << "the list replaces the label";

    EXPECT_TRUE(panel->keyPressed(kEsc));
    EXPECT_EQ(picker->choiceList(), nullptr);
    EXPECT_TRUE(panel->isPicking()) << "Esc takes the list first";
    EXPECT_TRUE(panel->keyPressed(kEsc));
    EXPECT_FALSE(panel->isPicking());
    EXPECT_EQ(closed, 0);
    EXPECT_TRUE(panel->keyPressed(kEsc));
    EXPECT_EQ(closed, 1);
}

TEST_F(GraphEditorTest, TheListIsWorkedFromTheKeyboardAndConnectsTheChosenJack) {
    ModuleFixture f;
    const auto lfo = f.add("LFO"), comp = f.add("Compressor");
    auto* panel = f.open(lfo, 0, false);
    ASSERT_NE(panel, nullptr);
    panel->startPick();
    auto* picker = panel->canvasPicker();
    f.press(*picker, f.body(comp));
    auto* list = picker->choiceList();
    ASSERT_NE(list, nullptr);
    list->handleKey(juce::KeyPress(juce::KeyPress::homeKey));
    const auto cardAt = f.card(comp)->getPosition();
    EXPECT_TRUE(picker->keyPressed(kDown));
    EXPECT_EQ(list->highlighted(), 1);
    EXPECT_EQ(f.card(comp)->getPosition(), cardAt) << "the arrows stay in the list";

    EXPECT_TRUE(picker->keyPressed(kReturn));

    EXPECT_FALSE(panel->isPicking());
    ASSERT_EQ(panel->rowCount(), 1);
    EXPECT_TRUE(f.match(lfo, 0, false, comp).choices[1].connected) << "Key took it";
}

TEST_F(GraphEditorTest, WhatCannotBePickedSaysSoAndAPressThereKeepsPicking) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), lfo = f.add("LFO");
    auto* panel = f.open(noise, 0, true); // no input: nothing opens
    EXPECT_EQ(panel, nullptr);
    const auto comp = f.add("Compressor");
    panel = f.open(comp, 0, true);
    ASSERT_NE(panel, nullptr);
    panel->startPick();
    auto* picker = panel->canvasPicker();
    f.hover(*picker, f.body(comp));
    EXPECT_EQ(picker->labelText(), "Nothing to connect to here") << "its own card";
    f.press(*picker, f.body(comp));
    EXPECT_TRUE(panel->isPicking());
    f.press(*picker, f.body(noise));
    EXPECT_FALSE(panel->isPicking());

    panel->startPick();
    picker = panel->canvasPicker();
    f.hover(*picker, f.card(noise)->localPointToGlobal(f.card(noise)->getPortCenter(0, false)));
    EXPECT_EQ(picker->labelText(), "Connected");
    juce::ignoreUnused(lfo);
}

TEST_F(GraphEditorTest, WhatThePanelCoversCanBePickedThroughItAndItsPickButtonStaysAButton) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor");
    auto* panel = f.open(noise, 0, false);
    ASSERT_NE(panel, nullptr);
    panel->startPick();
    auto* picker = panel->canvasPicker();

    juce::Component window; // stands in for the panel's window, lying over the compressor
    window.setBounds(f.card(comp)->getScreenBounds());
    juce::TextButton button;
    window.addAndMakeVisible(button);
    button.setBounds(0, 0, 40, 20);
    synth::ui::PickThroughVeil veil(*picker, button);
    window.addAndMakeVisible(veil);
    veil.setBounds(window.getLocalBounds());
    EXPECT_FALSE(veil.hitTest(10, 10));
    const auto at = veil.getLocalPoint(nullptr, f.body(comp));
    ASSERT_TRUE(veil.hitTest(at.x, at.y));

    veil.mouseMove(portEvent(veil, at, at));
    EXPECT_EQ(picker->labelText(), "Connect Noise to Audio");
    veil.mouseDown(portEvent(veil, at, at, plainLeftClick()));
    EXPECT_FALSE(panel->isPicking());
    EXPECT_EQ(panel->rowCount(), 1);
}

TEST_F(GraphEditorTest, ACableLetGoOnACardsBodyConnectsTheClearJackInOneUndoStep) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor");
    auto& drop = f.editor->getPortPanel().cardDrop();

    f.drag(noise, 0, false, f.body(comp));
    EXPECT_EQ(drop.labelText(), "Connect Noise to Audio") << "said while the cable hovers";
    EXPECT_EQ(f.cables(), 0);
    f.editor->endConnectionDrag(f.body(comp));

    EXPECT_TRUE(drop.labelText().isEmpty());
    EXPECT_GE(f.cables(), 1);
    EXPECT_EQ(f.menus, 0) << "not the empty-canvas menu";
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.cables(), 0);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST_F(GraphEditorTest, ACableLetGoOnACardWithAChoiceOpensTheListThere) {
    ModuleFixture f;
    const auto lfo = f.add("LFO"), comp = f.add("Compressor");
    auto& drop = f.editor->getPortPanel().cardDrop();
    f.drag(lfo, 0, false, f.body(comp));
    f.editor->endConnectionDrag(f.body(comp));
    ASSERT_NE(drop.choiceList(), nullptr);
    EXPECT_EQ(f.cables(), 0);
    EXPECT_FALSE(f.undo.canUndo());

    drop.choiceList()->handleKey(kEsc);
    EXPECT_EQ(drop.choiceList(), nullptr);
    EXPECT_EQ(f.cables(), 0);

    f.drag(lfo, 0, false, f.body(comp));
    f.editor->endConnectionDrag(f.body(comp));
    ASSERT_NE(drop.choiceList(), nullptr);
    drop.choiceList()->handleKey(juce::KeyPress(juce::KeyPress::homeKey));
    drop.choiceList()->handleKey(kReturn);
    EXPECT_GE(f.cables(), 1);
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.cables(), 0);

    f.drag(lfo, 0, false, f.body(comp));
    f.editor->endConnectionDrag(f.body(comp));
    ASSERT_NE(drop.choiceList(), nullptr);
    f.engine.getGraph().removeNode(comp);
    f.editor->updateComponents();
    drop.tick();
    EXPECT_EQ(drop.choiceList(), nullptr) << "its module went";
}

TEST_F(GraphEditorTest, EscapeDuringACableDragHidesTheLabelAndConnectsNothing) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor");
    f.drag(noise, 0, false, f.body(comp));
    ASSERT_FALSE(f.editor->getPortPanel().cardDrop().labelText().isEmpty());
    f.editor->keyPressed(kEsc);
    EXPECT_TRUE(f.editor->getPortPanel().cardDrop().labelText().isEmpty());
    EXPECT_EQ(f.cables(), 0);
    EXPECT_EQ(f.editor->getPortPanel().cardDrop().choiceList(), nullptr);
}

TEST_F(GraphEditorTest, ACableDraggedOffAFedInputAndLetGoOnACardIsStillAPickedUpCable) {
    ModuleFixture f;
    const auto noise = f.add("Noise"), comp = f.add("Compressor"), osc = f.add("Oscillator");
    synth::ui::PortConnector::connectToJack(*f.editor, PortRef{noise, 0, false, false}, PortRef{comp, 0, true, false});
    f.editor->timerCallback();
    f.drag(comp, 0, true, f.body(osc));
    EXPECT_TRUE(f.editor->getPortPanel().cardDrop().labelText().isEmpty());
    f.editor->endConnectionDrag(f.body(osc));
    EXPECT_EQ(f.editor->getPortPanel().cardDrop().choiceList(), nullptr);
}
