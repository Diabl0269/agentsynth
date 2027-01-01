// Concern: the name an undo step gets for every macro gesture, driven through the real editor. A macro edit also adds
// and removes hidden helper nodes (port jacks, mod attenuverters), and the step must say what the user did, not what
// happened to the helpers; each gesture must also record exactly one step.
#include "../../Macros/MacroContainer/MacroDragTestHelpers.h"
#include "AppUndoManager.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include <gtest/gtest.h>
#include <memory>

namespace {

// Two expanded macros, A = {osc -> filter} and B = {b1, b2}, plus two modules outside: filter -> out (so A has an
// output port) and a free module. Cables are laid before grouping, so grouping mints the ports.
struct Rig {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    NodeID osc, filter, b1, b2, out, free;
    std::size_t stepsBeforeGesture = 0;
    juce::String macroA, macroB;

    Rig() {
        undo.setGraphEditor(&editor);
        editor.setSize(2400, 1600);
        osc = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 100, 100);
        filter = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 100, 600);
        b1 = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 900, 100);
        b2 = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 900, 600);
        out = addModuleAt(editor, engine, std::make_unique<VCAModule>(), 1600, 600);
        free = addModuleAt(editor, engine, std::make_unique<VCAModule>(), 1600, 100);
        cable(osc, filter);
        cable(filter, out);
        macroB = group({b1, b2});
        macroA = group({osc, filter});
    }

    void cable(NodeID from, NodeID to) { engine.getGraph().addConnection({{from, 0}, {to, 0}}); }

    juce::String group(const std::set<NodeID>& ids) {
        editor.setSelectedNodes({ids.begin(), ids.end()});
        const auto id = editor.getMacroController().groupSelectionIntoMacro(/*autoCreatePorts=*/true);
        editor.getMacroController().setMacroCollapsed(id, false);
        return id;
    }

    // A row whose setup records steps calls this right before the gesture under test.
    void startGesture() { stepsBeforeGesture = undo.getHistory().done.size(); }

    MacroGroupController& macros() { return editor.getMacroController(); }
    juce::String uuid(NodeID id) { return uuidOf(engine, id); }
    juce::String name(NodeID id) {
        auto* node = engine.getGraph().getNodeForId(id);
        const auto display = node->properties["displayName"].toString();
        return display.isNotEmpty() ? display : node->getProcessor()->getName();
    }
    juce::String macroName(const juce::String& id) { return editor.getMacros().find(id)->name; }
    ModuleComponent& card(NodeID id) { return *findComponent(editor, id); }
    juce::Point<int> intoHull(NodeID id, const juce::String& macroId) {
        return macros().macroHullBounds(macroId).getCentre() - card(id).getBounds().getCentre();
    }
    NodeID portOf(const juce::String& macroId) {
        return nodeIdForUuid(engine, editor.getMacros().find(macroId)->ports.front().nodeUuid);
    }
};

struct Row {
    const char* gesture;
    // Runs the gesture on the rig and returns the label and detail its one step must read.
    std::function<std::pair<juce::String, juce::String>(Rig&)> run;
};

std::vector<Row> rows() {
    using Expected = std::pair<juce::String, juce::String>;
    return {
        {"remove one",
         [](Rig& r) {
             const Expected want{"Remove from macro", r.name(r.filter)};
             r.macros().removeNodeFromMacro(r.filter);
             return want;
         }},
        {"remove one with no cables",
         [](Rig& r) {
             r.macros().addSelectionToMacro(r.macroA, {r.uuid(r.free)});
             r.startGesture();
             const Expected want{"Remove from macro", r.name(r.free)};
             r.macros().removeNodeFromMacro(r.free);
             return want;
         }},
        {"remove several",
         [](Rig& r) {
             r.macros().addSelectionToMacro(r.macroA, {r.uuid(r.free)});
             r.startGesture();
             const Expected want{"Remove 2 modules from macro", r.macroName(r.macroA)};
             r.macros().removeSelectionFromMacro(r.macroA, {r.uuid(r.filter), r.uuid(r.free)});
             return want;
         }},
        // The same documents as Ungroup: the macro is gone and its modules are not.
        {"remove every member",
         [](Rig& r) {
             const Expected want{"Ungroup macro", r.macroName(r.macroA)};
             r.macros().removeSelectionFromMacro(r.macroA, {r.uuid(r.osc), r.uuid(r.filter)});
             return want;
         }},
        {"drag out",
         [](Rig& r) {
             const Expected want{"Remove from macro", r.name(r.filter)};
             dragBodyBy(r.card(r.filter), {0, 700}, kCmdClick);
             return want;
         }},
        {"drag in",
         [](Rig& r) {
             const Expected want{"Add to macro", r.name(r.free)};
             dragBodyBy(r.card(r.free), r.intoHull(r.free, r.macroB), kCmdClick);
             return want;
         }},
        {"add to macro",
         [](Rig& r) {
             const Expected want{"Add to macro", r.name(r.out)};
             r.macros().addSelectionToMacro(r.macroA, {r.uuid(r.out)});
             return want;
         }},
        {"transfer between macros",
         [](Rig& r) {
             const Expected want{"Move to macro", r.name(r.filter)};
             dragBodyBy(r.card(r.filter), r.intoHull(r.filter, r.macroB), kCmdClick);
             EXPECT_EQ(r.editor.getMacros().findByMember(r.uuid(r.filter))->id, r.macroB);
             return want;
         }},
        {"add the only module of a macro elsewhere, which nests that macro",
         [](Rig& r) {
             r.macros().removeNodeFromMacro(r.osc);
             r.startGesture();
             const Expected want{"Add to macro", r.macroName(r.macroA)};
             r.macros().addSelectionToMacro(r.macroB, {r.uuid(r.filter)});
             return want;
         }},
        {"remove from a nested macro",
         [](Rig& r) {
             r.macros().addSelectionToMacro(r.macroA, {r.uuid(r.free)});
             const auto child = r.group({r.filter, r.free});
             EXPECT_EQ(r.editor.getMacros().parentOf(child), r.macroA);
             r.startGesture();
             const Expected want{"Remove from macro", r.name(r.free)};
             r.macros().removeNodeFromMacro(r.free);
             return want;
         }},
        {"group",
         [](Rig& r) {
             r.editor.setSelectedNodes({r.out, r.free});
             r.macros().groupSelectionIntoMacro(/*autoCreatePorts=*/true);
             return Expected{"Group into macro", r.editor.getMacros().getAll().back().name};
         }},
        {"ungroup",
         [](Rig& r) {
             const Expected want{"Ungroup macro", r.macroName(r.macroA)};
             r.editor.setSelectedNodes({r.osc, r.filter});
             r.macros().ungroupSelection();
             return want;
         }},
        {"delete inside a macro",
         [](Rig& r) {
             const Expected want{"Delete module", r.name(r.filter)};
             r.editor.setSelectedNodes({r.filter});
             r.editor.deleteSelection();
             return want;
         }},
        {"delete a whole macro",
         [](Rig& r) {
             r.macros().deleteMacroAndMembers(r.macroA);
             return Expected{"Delete 2 modules", {}};
         }},
        {"drop a library module into a macro",
         [](Rig& r) {
             const auto at = r.macros().macroHullBounds(r.macroB).getCentre();
             r.editor.addModuleAtCanvasPosition("Delay", at, {}, r.macroB);
             return Expected{"Add module", "Delay"};
         }},
        {"connect a cable across a macro border",
         [](Rig& r) {
             r.undo.recordGraphAndMacroChange(r.engine.getGraph(), r.editor.getMacros(), [&r] {
                 r.macros().applyProgrammaticConnectionChange(true, [&r] {
                     r.editor.connectPorts(r.b1, 0, r.free, 0, false, /*recordUndo=*/false);
                     return true;
                 });
                 r.editor.updateComponents();
             });
             return Expected{"Connect cable", {}};
         }},
        {"add a modulation from outside a macro",
         [](Rig& r) {
             r.undo.recordGraphAndMacroChange(r.engine.getGraph(), r.editor.getMacros(), [&r] {
                 auto* node = r.engine.getGraph().getNodeForId(r.b2);
                 const auto targets = dynamic_cast<ModuleBase*>(node->getProcessor())->getModulationTargets();
                 r.engine.addModRouting(r.free, 0, r.b2, targets.front().channelIndex);
                 r.editor.updateComponents();
             });
             return Expected{"Add modulation", {}};
         }},
        {"add a macro port",
         [](Rig& r) {
             const Expected want{"Edit macro ports", r.macroName(r.macroB)};
             r.macros().addMacroPort(r.macroB, /*isInput=*/true, synth::MacroPortKind::AudioCV, MacroPortShape::Mono, 1,
                                     "In");
             return want;
         }},
        {"delete a wired macro port, cable spliced back",
         [](Rig& r) {
             const Expected want{"Edit macro ports", r.macroName(r.macroA)};
             r.editor.setSpliceCableOnMacroPortDeleteEnabled(true);
             r.macros().deleteMacroPortManually(r.macroA, r.editor.getMacros().find(r.macroA)->ports.front().nodeUuid);
             return want;
         }},
        {"collapse a macro",
         [](Rig& r) {
             const Expected want{"Collapse macro", r.macroName(r.macroA)};
             r.macros().setMacroCollapsed(r.macroA, true);
             return want;
         }},
    };
}

} // namespace

TEST(UndoStepLabels, EveryMacroGestureIsOneStepNamedByWhatTheUserDid) {
    for (const auto& row : rows()) {
        SCOPED_TRACE(row.gesture);
        auto rig = std::make_unique<Rig>();
        ASSERT_FALSE(rig->macroA.isEmpty());
        ASSERT_EQ(rig->editor.getMacros().find(rig->macroA)->ports.size(), 1u) << "the rig needs a wired port";
        rig->startGesture();
        const auto expected = row.run(*rig);
        const auto done = rig->undo.getHistory().done;
        ASSERT_EQ(done.size(), rig->stepsBeforeGesture + 1) << "one step per gesture";
        EXPECT_EQ(done.back().label, expected.first);
        EXPECT_EQ(done.back().detail, expected.second);
    }
}

// A drag writes positions and membership at once: it must still be one step.
TEST(UndoStepLabels, ADragThatChangesMembershipRecordsOneStep) {
    for (const bool transfer : {false, true}) {
        SCOPED_TRACE(transfer ? "transfer" : "drag out");
        auto rig = std::make_unique<Rig>();
        const auto before = rig->undo.getHistory().done.size();
        const auto delta = transfer ? rig->intoHull(rig->filter, rig->macroB) : juce::Point<int>(0, 700);
        dragBodyBy(rig->card(rig->filter), delta, kCmdClick);
        EXPECT_EQ(rig->undo.getHistory().done.size(), before + 1);
    }
}
