// GraphEditorCableDropMenuTests.cpp: a new cable released on empty canvas opens a list of likely next modules; picking
// one adds it at the drop point and cables it as one undo step. docs/layout/cables.md#dropping-a-cable-on-empty-canvas.

#include "GraphEditorTestHelpers.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/GraphEditor/GraphEditorCableDropMenu.h"
#include "UI/Graph/PortPanel/PortConnectionList.h"
#include "UI/Graph/PortPanel/PortConnector.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

#include <set>

namespace {

using synth::ui::CableDropRow;
using synth::ui::CableDropSource;
using synth::ui::PortRef;
using NodeID = juce::AudioProcessorGraph::NodeID;

const juce::Point<int> kEmptyCanvas{620, 620}; // nothing is placed here

struct DropFixture {
    AudioEngine engine;
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;
    std::vector<juce::String> menu;
    std::vector<std::function<void()>> actions;
    int menus = 0;

    DropFixture() {
        engine.initialise();
        engine.getGraph().clear();
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        editor->setSize(1600, 1200);
        editor->setShowCanvasContextMenuHookForTest([this](juce::PopupMenu& m) {
            ++menus;
            menu.clear();
            actions.clear();
            for (juce::PopupMenu::MenuItemIterator it(m); it.next();) {
                auto& item = it.getItem();
                if (item.action != nullptr) {
                    menu.push_back(item.text);
                    actions.push_back(item.action);
                }
            }
        });
    }
    ~DropFixture() {
        editor.reset();
        engine.shutdown();
    }

    NodeID add(const juce::String& type, int x, int y) {
        auto node = engine.getGraph().addNode(synth::AIStateMapper::createModule(type));
        node->properties.set("x", x);
        node->properties.set("y", y);
        engine.updateModuleNames();
        editor->updateComponents();
        return node->nodeID;
    }
    ModuleComponent* card(NodeID id) {
        for (auto* c : editor->getModuleComponents())
            if (c->getNodeId() == id)
                return c;
        return nullptr;
    }
    juce::Point<int> screenOfCanvas(juce::Point<int> canvas) {
        return editor->getChildComponent(0)->localPointToGlobal(canvas);
    }
    juce::Point<int> jackScreen(NodeID id, int jack, bool isInput, bool isMidi = false) {
        auto* c = card(id);
        return c->localPointToGlobal(isMidi ? c->getMidiPortCenter(isInput) : c->getPortCenter(jack, isInput));
    }
    void drop(NodeID id, int jack, bool isInput, juce::Point<int> screen, bool isMidi = false) {
        editor->beginConnectionDrag(card(id), isMidi ? juce::AudioProcessorGraph::midiChannelIndex : jack, isInput,
                                    isMidi, jackScreen(id, jack, isInput, isMidi));
        editor->dragConnection(screen);
        editor->endConnectionDrag(screen);
    }
    void pick(const juce::String& label) {
        for (size_t i = 0; i < menu.size(); ++i)
            if (menu[i] == label) {
                actions[i]();
                return;
            }
        FAIL() << "no row " << label;
    }
    std::set<uint32_t> nodes() {
        std::set<uint32_t> out;
        for (auto* n : engine.getGraph().getNodes())
            out.insert(n->nodeID.uid);
        return out;
    }
};

// The one node in `after` that `before` lacks and that is not an attenuverter.
NodeID newModule(DropFixture& f, const std::set<uint32_t>& before) {
    for (auto* n : f.engine.getGraph().getNodes()) {
        auto* module = dynamic_cast<ModuleBase*>(n->getProcessor());
        if (before.count(n->nodeID.uid) == 0 && module != nullptr &&
            module->getModuleType() != ModuleType::Attenuverter)
            return n->nodeID;
    }
    return {};
}

// Releases the cable from `source` on empty canvas and picks every row in turn: each makes its module, cabled on the
// named jack, and one undo takes module and cable back.
void expectEveryRowWiresAndUndoes(DropFixture& f, NodeID source, int jack, bool isInput, bool isMidi) {
    f.drop(source, jack, isInput, f.screenOfCanvas(kEmptyCanvas), isMidi);
    ASSERT_FALSE(f.menu.empty());
    const auto rows = f.menu;
    const PortRef from{source, isMidi ? juce::AudioProcessorGraph::midiChannelIndex : jack, isInput, isMidi};
    for (const auto& row : rows) {
        SCOPED_TRACE(row.toStdString());
        f.drop(source, jack, isInput, f.screenOfCanvas(kEmptyCanvas), isMidi);
        const auto before = f.nodes();
        const auto connections = f.engine.getGraph().getConnections().size();
        f.pick(row);
        const auto made = newModule(f, before);
        ASSERT_NE(made.uid, 0u);
        const auto type = row.upToFirstOccurrenceOf(": ", false, false);
        const auto port = row.fromFirstOccurrenceOf(": ", false, false);
        auto* module = dynamic_cast<ModuleBase*>(f.engine.getGraph().getNodeForId(made)->getProcessor());
        const int expected = synth::ui::PortConnector::jackForPortName(*module, port, !isInput, isMidi);
        ASSERT_GE(expected, 0);
        const auto cables = synth::ui::listPortConnections(*f.editor, from);
        bool landed = false;
        for (const auto& cable : cables)
            landed = landed || (cable.far.node == made && cable.far.jack == expected);
        EXPECT_TRUE(landed) << type << " is not cabled on " << port;
        ASSERT_TRUE(f.undo.undo());
        EXPECT_EQ(f.nodes(), before) << "one undo takes the module back";
        EXPECT_EQ(f.engine.getGraph().getConnections().size(), connections);
    }
}

} // namespace

TEST_F(GraphEditorTest, AnEnvelopeOutputOffersVcaAndFilterCutoff) {
    const CableDropSource envelope{"ADSR", {PortRole::ModCV}, false, false};
    juce::StringArray labels;
    for (const auto& row : synth::ui::cableDropSuggestions(envelope))
        labels.add(row.label());
    EXPECT_TRUE(labels.contains("VCA: CV"));
    EXPECT_TRUE(labels.contains("Filter: Cutoff"));
    EXPECT_GE(labels.size(), 3);
    EXPECT_LE(labels.size(), 6);
}

TEST_F(GraphEditorTest, EveryCableDropRowNamesARealJackOfItsModule) {
    const std::vector<juce::String> from{"", "Oscillator", "Filter", "VCA", "ADSR", "LFO", "Delay", "Poly MIDI"};
    const std::vector<std::vector<PortRole>> roles{{PortRole::Audio},
                                                   {PortRole::ModCV},
                                                   {PortRole::Pitch},
                                                   {PortRole::Gate},
                                                   {PortRole::Pitch, PortRole::Gate},
                                                   {PortRole::Other},
                                                   {PortRole::Sidechain},
                                                   {PortRole::Midi}};
    for (const auto& type : from)
        for (const auto& role : roles)
            for (bool isInput : {false, true}) {
                const bool isMidi = role.front() == PortRole::Midi;
                const auto rows = synth::ui::cableDropSuggestions({type, role, isInput, isMidi});
                SCOPED_TRACE(type.toStdString() + " role " + std::to_string((int)role.front()) +
                             (isInput ? " in" : " out"));
                EXPECT_GE(rows.size(), 2u);
                for (const auto& row : rows) {
                    EXPECT_NE(row.moduleType, type);
                    auto probe = synth::AIStateMapper::createModule(row.moduleType);
                    auto* module = dynamic_cast<ModuleBase*>(probe.get());
                    ASSERT_NE(module, nullptr) << row.label();
                    EXPECT_GE(synth::ui::PortConnector::jackForPortName(*module, row.port, !isInput, isMidi), 0)
                        << row.label();
                }
            }
}

TEST_F(GraphEditorTest, ReleasingAnEnvelopeCableOnEmptyCanvasAddsAVcaAtThePointAndConnectsItsCv) {
    DropFixture f;
    const auto adsr = f.add("ADSR", 100, 100);
    // The real gesture: press the card's output jack, drag, release on empty canvas.
    auto* card = f.card(adsr);
    const auto press = card->getPortCenter(0, false);
    const auto release = card->getLocalPoint(nullptr, f.screenOfCanvas(kEmptyCanvas));
    const auto event = [&](juce::Point<int> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(),
                                juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, card, card,
                                juce::Time::getCurrentTime(), press.toFloat(), juce::Time::getCurrentTime(), 1,
                                dragged);
    };
    card->mouseDown(event(press, false));
    card->mouseDrag(event(release, true));
    card->mouseUp(event(release, true));
    ASSERT_EQ(f.menus, 1);

    const auto before = f.nodes();
    f.pick("VCA: CV");
    const auto vca = newModule(f, before);
    ASSERT_NE(vca.uid, 0u);
    EXPECT_NEAR(f.card(vca)->getX(), kEmptyCanvas.x, 24) << "its left edge at the drop point";
    EXPECT_NEAR(f.card(vca)->getY(), kEmptyCanvas.y - 40, 24);
    const auto cables = synth::ui::listPortConnections(*f.editor, {adsr, 0, false, false});
    ASSERT_EQ(cables.size(), 1u);
    EXPECT_EQ(cables.front().far.node, vca);
    EXPECT_TRUE(cables.front().label.contains("CV")) << cables.front().label;

    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(f.nodes(), std::set<uint32_t>{adsr.uid});
    ASSERT_TRUE(f.undo.redo());
    EXPECT_EQ(synth::ui::listPortConnections(*f.editor, {adsr, 0, false, false}).size(), 1u);
}

TEST_F(GraphEditorTest, EveryRowOfEveryKindOfDragWiresItsNamedJackAsOneUndoStep) {
    struct Case {
        const char* name;
        std::function<NodeID(DropFixture&)> add;
        int jack;
        bool isInput, isMidi;
    };
    const std::vector<Case> cases{
        {"envelope out", [](DropFixture& f) { return f.add("ADSR", 100, 100); }, 0, false, false},
        {"lfo out", [](DropFixture& f) { return f.add("LFO", 100, 100); }, 0, false, false},
        {"oscillator out", [](DropFixture& f) { return f.add("Oscillator", 100, 100); }, 0, false, false},
        {"filter out", [](DropFixture& f) { return f.add("Filter", 100, 100); }, 0, false, false},
        {"vca out", [](DropFixture& f) { return f.add("VCA", 100, 100); }, 0, false, false},
        {"poly midi out", [](DropFixture& f) { return f.add("Poly MIDI", 100, 100); }, 0, false, false},
        {"keyboard midi out", [](DropFixture& f) { return f.add("MIDI Keyboard", 100, 100); }, 0, false, true},
        {"filter audio in", [](DropFixture& f) { return f.add("Filter", 900, 100); }, 0, true, false},
        {"vca cv in", [](DropFixture& f) { return f.add("VCA", 900, 100); }, 1, true, false},
        {"oscillator pitch in", [](DropFixture& f) { return f.add("Oscillator", 900, 100); }, 0, true, false},
        {"envelope gate in", [](DropFixture& f) { return f.add("ADSR", 900, 100); }, 0, true, false},
        {"poly midi in", [](DropFixture& f) { return f.add("Poly MIDI", 900, 100); }, 0, true, true},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.name);
        DropFixture f;
        expectEveryRowWiresAndUndoes(f, c.add(f), c.jack, c.isInput, c.isMidi);
    }
}

TEST_F(GraphEditorTest, NoCableDropMenuUnlessTheCableWasNewAndLandedOnNothing) {
    DropFixture f;
    const auto adsr = f.add("ADSR", 100, 100);
    const auto vca = f.add("VCA", 900, 100);
    const auto lfo = f.add("LFO", 900, 700);
    const auto empty = f.screenOfCanvas(kEmptyCanvas);

    f.drop(adsr, 0, false, f.jackScreen(adsr, 0, false));                           // a plain jack click
    f.drop(adsr, 0, false, f.screenOfCanvas(f.card(vca)->getBounds().getCentre())); // on a card
    f.drop(adsr, 0, false, f.screenOfCanvas(f.card(lfo)->getBounds().getCentre()));
    f.drop(adsr, 0, false, {-100, -100});                // outside the canvas
    f.drop(adsr, 0, false, f.jackScreen(vca, 0, false)); // a refusal: output to output

    f.editor->beginConnectionDrag(f.card(adsr), 0, false, false, empty); // Esc
    f.editor->dragConnection(empty);
    f.editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    EXPECT_EQ(f.menus, 0);

    f.editor->connectPorts(adsr, 0, vca, 1, false, false); // picking up the VCA's cabled CV jack
    f.drop(vca, 1, true, empty);
    EXPECT_EQ(f.menus, 0);
}

TEST_F(GraphEditorTest, ACableDroppedInsideAMacroBorderPutsTheModuleInThatMacro) {
    DropFixture f;
    const auto adsr = f.add("ADSR", 100, 100);
    const auto lfo = f.add("LFO", 100, 800);
    f.editor->setSelectedNodes({adsr, lfo});
    const auto macroId = f.editor->getMacroController().groupSelectionIntoMacro();
    ASSERT_FALSE(macroId.isEmpty());
    f.editor->getMacroController().setMacroCollapsed(macroId, false);
    const auto inside = juce::Point<int>(f.card(adsr)->getRight() + 8, f.card(adsr)->getBottom() + 40);
    f.drop(adsr, 0, false, f.screenOfCanvas(inside));
    ASSERT_EQ(f.menus, 1);
    const auto before = f.nodes();
    f.pick("VCA: CV");
    const auto vca = newModule(f, before);
    ASSERT_NE(vca.uid, 0u);
    ASSERT_NE(f.editor->getMacros().find(macroId), nullptr);
    EXPECT_EQ(f.editor->getMacros().find(macroId)->ports.size(), 0u) << "both ends inside: no port";
    EXPECT_NE(
        f.editor->getMacros().findByMember(synth::AIStateMapper::ensureNodeUuid(f.engine.getGraph().getNodeForId(vca))),
        nullptr);
}

TEST_F(GraphEditorTest, PickingARowAfterTheSourceWasDeletedDoesNothing) {
    DropFixture f;
    const auto adsr = f.add("ADSR", 100, 100);
    f.drop(adsr, 0, false, f.screenOfCanvas(kEmptyCanvas));
    ASSERT_EQ(f.menus, 1);
    f.engine.getGraph().removeNode(adsr);
    f.editor->updateComponents();
    f.pick("VCA: CV");
    EXPECT_TRUE(f.nodes().empty());
}

TEST_F(GraphEditorTest, NoCableDropMenuOverAFoldedMacroCard) {
    DropFixture f;
    const auto adsr = f.add("ADSR", 100, 100);
    const auto lfo = f.add("LFO", 900, 100);
    const auto vca = f.add("VCA", 900, 600);
    f.editor->setSelectedNodes({lfo, vca});
    const auto macroId = f.editor->getMacroController().groupSelectionIntoMacro();
    ASSERT_FALSE(macroId.isEmpty());
    f.editor->getMacroController().setMacroCollapsed(macroId, true);
    MacroCardComponent* folded = nullptr;
    for (auto* child : f.editor->getChildComponent(0)->getChildren())
        if (auto* card = dynamic_cast<MacroCardComponent*>(child); card != nullptr && card->isVisible())
            folded = card;
    ASSERT_NE(folded, nullptr);
    f.drop(adsr, 0, false, folded->localPointToGlobal(folded->getLocalBounds().getCentre()));
    EXPECT_EQ(f.menus, 0);
}

// The knob's dot picks its cable up with a real press: dragging that end to empty canvas is not a new cable.
TEST_F(GraphEditorTest, PickingACableUpFromAKnobsDotAndDroppingItOpensNoMenu) {
    DropFixture f;
    const auto adsr = f.add("ADSR", 100, 100);
    f.drop(adsr, 0, false, f.screenOfCanvas(kEmptyCanvas));
    const auto before = f.nodes();
    f.pick("Filter: Cutoff");
    const auto filterId = newModule(f, before);
    ASSERT_NE(filterId.uid, 0u);

    // The cable ends on the channel the module declares for Cutoff, read from the graph itself.
    auto* module = dynamic_cast<ModuleBase*>(f.engine.getGraph().getNodeForId(filterId)->getProcessor());
    int cutoff = -1;
    for (const auto& t : module->getModulationTargets())
        if (t.name == "Cutoff")
            cutoff = t.channelIndex;
    bool wired = false;
    for (const auto& c : f.engine.getGraph().getConnections())
        wired = wired || (c.destination.nodeID == filterId && c.destination.channelIndex == cutoff);
    ASSERT_TRUE(wired);

    auto* filter = f.card(filterId);
    f.editor->timerCallback(); // creates the knob dots
    const auto anchor = filter->getModTargetKnobAnchor(cutoff);
    ASSERT_TRUE(anchor.has_value());
    const auto onCard = juce::Point<int>((int)std::floor(anchor->x), (int)std::floor(anchor->y));
    auto* knob = filter->getComponentAt(onCard);
    ASSERT_NE(knob, nullptr);
    const auto press = knob->getLocalPoint(filter, onCard);
    const auto release = knob->getLocalPoint(nullptr, f.screenOfCanvas({1300, 900}));
    const auto event = [&](juce::Point<int> at, bool dragged) {
        const auto mods = juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier;
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), mods, 0.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, knob, knob, juce::Time::getCurrentTime(), press.toFloat(),
                                juce::Time::getCurrentTime(), 1, dragged);
    };
    f.menus = 0;
    knob->mouseDown(event(press, false));
    knob->mouseDrag(event(release, true));
    knob->mouseUp(event(release, true));
    EXPECT_EQ(f.menus, 0);
}
