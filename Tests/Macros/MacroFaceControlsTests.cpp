// MacroFaceControlsTests.cpp
//
// Every control on a folded macro's face behaves like the same control on its module: the right-click and menu-key
// menu, MIDI badges, the armed outline, automated markers, modulation rings and the face's one Poly switch. Runs on
// Tools/ui-verify/fixtures/faced-macro-controls.agsproj (Oscillator already poly, Filter not, an LFO on the cutoff).
// Clicks and keys go through the window peer. docs/layout/macro-cards.md#a-folded-macro-with-a-face.

#include "../TestWait.h"
#include "../UI/Layout/NativeWindowTestGuard.h"
#include "../UI/Layout/PressProbe.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/ChannelFlows/PolyVoiceGraph.h"
#include "Modules/FilterModule.h"
#include "Modules/MidiKeyboardModule.h"
#include "ProjectBundle.h"
#include "SnippetManager.h"
#include "TestMode/TestModeInput.h"
#include "TestPaths.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/KeyboardContextMenu.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/Macros/MacroCardComponent/MacroFaceMeasure.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::testmode::Button;

juce::StringArray itemTexts(const juce::PopupMenu& menu) {
    juce::StringArray texts;
    juce::PopupMenu::MenuItemIterator it(menu);
    while (it.next())
        if (it.getItem().text.isNotEmpty())
            texts.add(it.getItem().text);
    return texts;
}

struct FaceControls {
    synth::test::IgnoreWindowOrder ignoreWindowOrder; // the hidden test window is never the top one
    synth::theme::AppLookAndFeel lnf;
    AudioEngine engine;
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;
    synth::TimelineDoc timeline;
    synth::MidiRemoteProjectDoc midiRemote;
    juce::String macroId;
    juce::PopupMenu shown; // the last face menu
    std::map<juce::uint32, std::map<juce::String, juce::String>> mappings;
    std::map<juce::uint32, std::set<juce::String>> automated;
    std::vector<std::pair<NodeID, juce::String>> learned, automateAsked;

    explicit FaceControls(bool window = false) {
        engine.setAudioDeviceDisabled(true);
        engine.initialise();
        engine.getGraph().clear();
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        editor->setLookAndFeel(&lnf);
        editor->setSize(1200, 800);
        const auto bundle =
            juce::File(juce::String(UI_VERIFY_FIXTURES_DIR)).getChildFile("faced-macro-controls.agsproj");
        loaded = synth::ProjectBundle::load(bundle, engine.getGraph(), timeline, editor->getPatchDocument(),
                                            editor->getMacros(), midiRemote, nullptr, nullptr, nullptr, nullptr)
                     .ok;
        editor->onQueryMidiMappingsForNode = [this](NodeID id) { return mappings[id.uid]; };
        editor->onQueryAutomatedParamsForNode = [this](NodeID id) { return automated[id.uid]; };
        editor->onMidiLearnRequested = [this](NodeID id, const juce::String& p) { learned.push_back({id, p}); };
        editor->onMidiForgetRequested = [](NodeID, const juce::String&) {};
        editor->onAutomateParameterRequested = [this](NodeID id, const juce::String& p) {
            automateAsked.push_back({id, p});
        };
        editor->updateComponents();
        macroId = editor->getMacros().getAll().front().id;
        editor->timerCallback();
        card()->setShowContextMenuHookForTest([this](juce::PopupMenu& m) { shown = m; });
        if (window && !nativeWindowsAbortHere()) {
            editor->addToDesktop(juce::ComponentPeer::windowIsTemporary);
            editor->setVisible(true);
        }
    }
    ~FaceControls() {
        editor->setLookAndFeel(nullptr);
        editor.reset();
        engine.shutdown();
    }
    bool loaded = false;

    MacroCardComponent* card() { return editor->getMacroController().getMacroCard(macroId); }
    juce::Component* control(const char* id) { return card()->findChildWithID(id); }
    juce::ToggleButton* polyPill() { return dynamic_cast<juce::ToggleButton*>(control("Poly")); }
    juce::Component* combo() {
        for (auto* child : card()->getChildren())
            if (dynamic_cast<juce::ComboBox*>(child) != nullptr)
                return child;
        return nullptr;
    }
    NodeID nodeOf(const char* type) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->getProcessor() != nullptr && n->getProcessor()->getName() == type)
                return n->nodeID;
        return {};
    }
    bool isPoly(const char* type) {
        return synth::isProcessorPoly(engine.getGraph().getNodeForId(nodeOf(type))->getProcessor());
    }
    juce::String faceState(const char* property) {
        juce::DynamicObject state;
        dynamic_cast<synth::testmode::StateSource*>(control("faceState"))->addTestModeState(state);
        return state.getProperty(property).toString();
    }
    bool click(juce::Component& target, Button button) {
        juce::String error;
        return synth::testmode::click(target, synth::testmode::centreOf(target), button, 1, {}, error);
    }
    juce::Image paint() {
        auto* c = card();
        juce::Image image(juce::Image::ARGB, c->getWidth(), c->getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        c->paintEntireComponent(g, true);
        return image;
    }
};

int differingPixels(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    int n = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            n += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return n;
}

#define REQUIRE_WINDOW(p)                                                                                              \
    if (!(p).editor->isOnDesktop())                                                                                    \
    GTEST_SKIP() << "no native window in this environment"

// What the module card's own menu shows for the same parameter, less the two kinds of item that act on the module
// card itself (Modulate, and its card layout).
juce::StringArray moduleCardItems(FaceControls& p, NodeID node, juce::Component& faceControl) {
    ModuleComponent* module = nullptr;
    for (auto* m : p.editor->getModuleComponents())
        if (m != nullptr && m->getNodeId() == node)
            module = m;
    if (module == nullptr)
        return {};
    juce::Component* twin = nullptr;
    for (auto* child : module->getChildren()) {
        if (faceControl.getComponentID().isNotEmpty() && child->getComponentID() == faceControl.getComponentID())
            twin = child;
        if (faceControl.getComponentID().isEmpty() && dynamic_cast<juce::ComboBox*>(child) != nullptr &&
            twin == nullptr)
            twin = child;
    }
    if (twin == nullptr)
        return {};
    juce::PopupMenu captured;
    module->setShowContextMenuHookForTest([&captured](juce::PopupMenu& m) { captured = m; });
    const auto pos = twin->getLocalBounds().getCentre().toFloat();
    module->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                                       juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 0.0f, 0.0f, 0.0f,
                                       0.0f, 0.0f, twin, twin, juce::Time::getCurrentTime(), pos,
                                       juce::Time::getCurrentTime(), 1, false));
    module->setShowContextMenuHookForTest(nullptr);
    auto texts = itemTexts(captured);
    for (int i = texts.size(); --i >= 0;)
        if (texts[i].startsWith("Modulate") || texts[i].startsWith("Show as") || texts[i].startsWith("Edit Layout") ||
            texts[i] == "Hide from card")
            texts.remove(i);
    return texts;
}

} // namespace

TEST(MacroFaceControls, RightClickGivesTheModuleCardsItemsForThatMember) {
    FaceControls p(true);
    ASSERT_TRUE(p.loaded);
    REQUIRE_WINDOW(p);
    struct Case {
        juce::Component* control;
        const char* node;
        const char* name;
    };
    for (const auto& c : {Case{p.control("Cutoff"), "Filter", "Cutoff"}, Case{p.combo(), "Oscillator", "Waveform"},
                          Case{p.control("Rate"), "LFO", "Rate"}}) {
        ASSERT_NE(c.control, nullptr) << c.name;
        p.shown.clear();
        ASSERT_TRUE(p.click(*c.control, Button::right));
        const auto face = itemTexts(p.shown);
        EXPECT_TRUE(face.joinIntoString("|").contains("MIDI Learn '")) << c.name;
        EXPECT_EQ(face.joinIntoString("|"), moduleCardItems(p, p.nodeOf(c.node), *c.control).joinIntoString("|"))
            << c.name;
    }
    p.shown.clear();
    ASSERT_TRUE(p.click(*p.control("Cutoff"), Button::right));
    EXPECT_TRUE(itemTexts(p.shown).joinIntoString("|").startsWith("Automate 'Cutoff'"));
    juce::PopupMenu::MenuItemIterator it(p.shown);
    while (it.next())
        if (it.getItem().action != nullptr && !it.getItem().text.startsWith("Snap"))
            it.getItem().action();
    ASSERT_EQ(p.automateAsked.size(), 1u);
    EXPECT_EQ(p.automateAsked[0], std::make_pair(p.nodeOf("Filter"), juce::String("cutoff")));
    ASSERT_FALSE(p.learned.empty());
    EXPECT_EQ(p.learned[0], std::make_pair(p.nodeOf("Filter"), juce::String("cutoff")));
}

TEST(MacroFaceControls, ARightPressLeavesTheValueAndTheUndoStackAlone) {
    FaceControls p(true);
    ASSERT_TRUE(p.loaded);
    REQUIRE_WINDOW(p);
    auto* knob = dynamic_cast<juce::Slider*>(p.control("Cutoff"));
    ASSERT_NE(knob, nullptr);
    const double before = knob->getValue();
    ASSERT_TRUE(p.click(*knob, Button::right));
    EXPECT_EQ(knob->getValue(), before);
    EXPECT_FALSE(p.undo.canUndo());
}

TEST(MacroFaceControls, TheMenuKeyOpensTheFocusedControlsMenu) {
    FaceControls p;
    ASSERT_TRUE(p.loaded);
    auto* knob = p.control("Cutoff");
    ASSERT_NE(knob, nullptr);
    p.card()->setFaceFocusForTest(knob);
    EXPECT_TRUE(synth::ui::openContextMenuForFocusedComponent(knob)); // the menu key's own route
    EXPECT_TRUE(itemTexts(p.shown).contains("Automate 'Cutoff'"));
}

TEST(MacroFaceControls, ArrowsReachTheFoldedCardAndReturnAndTabWalkItsFace) {
    FaceControls p(true);
    ASSERT_TRUE(p.loaded);
    REQUIRE_WINDOW(p);
    p.editor->grabKeyboardFocus();
    juce::String error;
    bool handled = false;
    ASSERT_TRUE(synth::testmode::pressKey(*p.editor, juce::KeyPress(juce::KeyPress::rightKey), handled, error));
    if (juce::Component::getCurrentlyFocusedComponent() == nullptr)
        GTEST_SKIP() << "this window cannot take the keyboard";
    EXPECT_TRUE(p.editor->getMacroController().isMacroSelected(p.macroId));
    ASSERT_TRUE(synth::testmode::pressKey(*p.editor, juce::KeyPress(juce::KeyPress::returnKey), handled, error));
    const auto stops = p.card()->getFaceKeyboardControls();
    ASSERT_EQ(stops.size(), 5u) << "four controls and the Poly switch";
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), stops.front());
    for (size_t i = 1; i < stops.size(); ++i) {
        ASSERT_TRUE(synth::testmode::pressKey(*p.editor, juce::KeyPress(juce::KeyPress::tabKey), handled, error));
        EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), stops[i]) << "stop " << i;
    }
    EXPECT_EQ(stops.back(), p.polyPill());
    ASSERT_TRUE(synth::testmode::pressKey(*p.editor, juce::KeyPress(juce::KeyPress::escapeKey), handled, error));
    EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), p.editor.get());
}

TEST(MacroFaceControls, BadgesTheArmedOutlineAndAutomatedMarksShowOnTheFace) {
    FaceControls p;
    ASSERT_TRUE(p.loaded);
    const auto filter = p.nodeOf("Filter");
    auto* knob = p.control("Cutoff");
    ASSERT_NE(knob, nullptr);
    const auto area = knob->getBounds().expanded(6);
    const auto plain = p.paint();

    p.editor->setMidiLearnArmed(filter, "cutoff");
    EXPECT_GT(differingPixels(plain, p.paint(), area), 0) << "the armed outline is drawn on the face";
    p.editor->clearMidiLearnArmed();
    EXPECT_EQ(differingPixels(plain, p.paint(), area), 0);

    p.mappings[filter.uid]["cutoff"] = "CC 21";
    p.automated[filter.uid].insert("cutoff");
    p.card()->tickFace();
    p.card()->tickFace();
    EXPECT_EQ(p.faceState("badges"), "Cutoff");
    EXPECT_EQ(p.faceState("automated"), "Cutoff");
    auto* client = dynamic_cast<juce::SettableTooltipClient*>(knob);
    EXPECT_TRUE(client->getTooltip().contains("CC 21")) << client->getTooltip();
    EXPECT_TRUE(client->getTooltip().contains("Automated")) << client->getTooltip();
    EXPECT_GT(differingPixels(plain, p.paint(), area), 0);
    p.shown.clear();
    p.card()->setFaceFocusForTest(knob);
    synth::ui::openContextMenuForFocusedComponent(knob);
    EXPECT_TRUE(itemTexts(p.shown).joinIntoString("|").contains("CC 21")) << "the mapped menu, as on the module card";
}

TEST(MacroFaceControls, TheCutoffRingIsDrawnAndFollowsTheLfo) {
    FaceControls p;
    ASSERT_TRUE(p.loaded);
    auto& graph = p.engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    graph.prepareToPlay(44100.0, 512);
    auto run = [&](int blocks) {
        juce::AudioBuffer<float> buffer(2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < blocks; ++i) {
            buffer.clear();
            graph.processBlock(buffer, midi);
        }
        p.editor->timerCallback();
    };
    run(20);
    const auto first = p.faceState("rings");
    ASSERT_TRUE(first.startsWith("Cutoff:")) << first;
    const auto area = p.control("Cutoff")->getBounds().expanded(6);
    const auto before = p.paint();
    run(40);
    EXPECT_NE(p.faceState("rings"), first) << "the LFO moved the ring";
    EXPECT_GT(differingPixels(before, p.paint(), area), 0);
}

TEST(MacroFaceControls, PolyReadsMixedSwitchesEveryMemberAndUndoesInOneStep) {
    FaceControls p(true);
    ASSERT_TRUE(p.loaded);
    REQUIRE_WINDOW(p);
    auto* pill = p.polyPill();
    ASSERT_NE(pill, nullptr);
    EXPECT_EQ(pill->getTitle(), "Poly, mixed, 1 of 2 modules");
    EXPECT_TRUE((bool)pill->getProperties()[synth::ui::ButtonStateEase::kMixedProperty]);
    EXPECT_FALSE(pill->getToggleState());
    EXPECT_TRUE(pill->getWantsKeyboardFocus());

    ASSERT_TRUE(p.click(*pill, Button::left));
    EXPECT_TRUE(p.isPoly("Oscillator") && p.isPoly("Filter"));
    pill = p.polyPill();
    ASSERT_NE(pill, nullptr);
    EXPECT_EQ(pill->getTitle(), "Poly, on, 2 of 2 modules");
    EXPECT_TRUE(pill->getToggleState());

    ASSERT_TRUE(p.undo.undo());
    EXPECT_TRUE(p.isPoly("Oscillator"));
    EXPECT_FALSE(p.isPoly("Filter"));
    EXPECT_FALSE(p.undo.canUndo()) << "one click, one step";
    p.editor->timerCallback();
    ASSERT_NE(p.polyPill(), nullptr);
    EXPECT_EQ(p.polyPill()->getTitle(), "Poly, mixed, 1 of 2 modules");

    ASSERT_TRUE(p.click(*p.polyPill(), Button::left)); // mixed -> all poly, then all poly -> all mono
    ASSERT_TRUE(p.click(*p.polyPill(), Button::left));
    EXPECT_FALSE(p.isPoly("Oscillator") || p.isPoly("Filter"));
    EXPECT_EQ(p.polyPill()->getTitle(), "Poly, off, 0 of 2 modules");
}

TEST(MacroFaceControls, DeletingMembersOrUngroupingLeavesNothingBound) {
    FaceControls p;
    ASSERT_TRUE(p.loaded);
    p.editor->setMidiLearnArmed(p.nodeOf("Filter"), "cutoff");
    p.editor->setSelectedNodes({p.nodeOf("Filter"), p.nodeOf("Oscillator")});
    p.editor->deleteSelection();
    p.editor->timerCallback();
    ASSERT_NE(p.card(), nullptr);
    EXPECT_EQ(p.polyPill(), nullptr) << "no poly-capable member is left";
    EXPECT_EQ(p.faceState("rings"), "");
    p.paint();
    EXPECT_EQ(p.card()->getHeight(), p.card()->getFaceSize().y);

    p.editor->getMacroController().selectMacro(p.macroId, false);
    p.editor->getMacroController().ungroupSelection();
    p.editor->timerCallback();
    EXPECT_EQ(p.card(), nullptr);
}

TEST(MacroFaceControls, TheDropOutlineCountsThePolyRow) {
    FaceControls p;
    ASSERT_TRUE(p.loaded);
    ASSERT_NE(p.polyPill(), nullptr);
    EXPECT_LE(p.polyPill()->getBottom(), p.card()->getHeight());
    p.editor->getMacroController().selectMacro(p.macroId, false);
    const auto snippet = p.editor->extractSelectionSnippet("Wobble");
    ASSERT_TRUE(synth::SnippetManager::isCustomModuleSnippet(snippet));
    EXPECT_EQ(macro_face::estimateSnippetCardSize(snippet).y, p.card()->getHeight());
}

// Regression test for FRO2790: a choice box's text is a child label, and a right-click on it opened no menu.
TEST(MacroFaceControls, RightClickOnAModuleCardsChoiceTextOpensItsMenu) {
    synth::test::IgnoreWindowOrder ignoreWindowOrder;
    AudioEngine engine;
    GraphEditor editor(engine);
    editor.setSize(1200, 800);
    editor.onMidiLearnRequested = [](NodeID, const juce::String&) {};
    auto node = engine.getGraph().addNode(std::make_unique<FilterModule>());
    node->properties.set("x", 100);
    node->properties.set("y", 100);
    editor.updateComponents();
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "no native window in this environment";
    editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    editor.setVisible(true);
    ModuleComponent* card = editor.getModuleComponents().getFirst();
    ASSERT_NE(card, nullptr);
    juce::ComboBox* combo = nullptr;
    for (auto* child : card->getChildren())
        if (combo == nullptr)
            combo = dynamic_cast<juce::ComboBox*>(child);
    ASSERT_NE(combo, nullptr) << "the Filter card's Type menu";
    juce::PopupMenu captured;
    card->setShowContextMenuHookForTest([&captured](juce::PopupMenu& m) { captured = m; });
    juce::String error;
    ASSERT_TRUE(synth::testmode::click(*combo, synth::testmode::centreOf(*combo), Button::right, 1, {}, error))
        << error;
    EXPECT_TRUE(itemTexts(captured).joinIntoString("|").contains("MIDI Learn '"));
    card->setShowContextMenuHookForTest(nullptr);
}

// Mixed to on (and back): the half already lit stays lit for the whole fade.
TEST(MacroFaceControls, TheMixedPillsLitHalfStaysLitWhileItEasesToOn) {
    FaceControls p(true);
    ASSERT_TRUE(p.loaded);
    REQUIRE_WINDOW(p);
    auto* pill = p.polyPill();
    ASSERT_NE(pill, nullptr);
    // Inside the lit half, left of the letters, and inside the fill even while a focus ring steps it in.
    auto litPixel = [&] {
        return pill->createComponentSnapshot(pill->getLocalBounds(), true, 1.0f).getPixelAt(8, pill->getHeight() / 2);
    };
    const auto lit = litPixel();
    pill->triggerClick();
    ASSERT_TRUE(synth::test::waitUntil([&] { return pill->getToggleState(); })) << "the posted click";
    litPixel(); // the first draw after the change starts the ease
    if (!synth::ui::ButtonStateEase::isEasing(*pill))
        GTEST_SKIP() << "this window does not animate";
    for (const float t : {0.25f, 0.5f, 0.75f, 1.0f}) {
        synth::ui::ButtonStateEase::stepAllForTest(t);
        EXPECT_EQ(litPixel().toString(), lit.toString()) << "at " << t;
    }
}

// A MIDI source feeding a module inside: the click inserts the Poly MIDI node the module card's pill would, and the
// same one undo step takes it out again.
TEST(MacroFaceControls, PolyWithMidiFeedingAMemberInsertsAndUndoesThePolyMidiNodeInOneStep) {
    FaceControls p(true);
    ASSERT_TRUE(p.loaded);
    REQUIRE_WINDOW(p);
    auto& graph = p.engine.getGraph();
    auto keys = graph.addNode(std::make_unique<MidiKeyboardModule>());
    keys->properties.set("x", 700);
    keys->properties.set("y", 500);
    ASSERT_TRUE(graph.addConnection({{keys->nodeID, juce::AudioProcessorGraph::midiChannelIndex},
                                     {p.nodeOf("Oscillator"), juce::AudioProcessorGraph::midiChannelIndex}}));
    // Both members mono, so the click flips the Oscillator too: the module that needs a voice allocator.
    synth::setProcessorPoly(graph.getNodeForId(p.nodeOf("Oscillator"))->getProcessor(), false);
    p.editor->updateComponents();
    const int before = graph.getNumNodes();
    ASSERT_NE(p.polyPill(), nullptr);
    ASSERT_TRUE(p.click(*p.polyPill(), Button::left));
    EXPECT_TRUE(p.isPoly("Oscillator") && p.isPoly("Filter"));
    EXPECT_GT(graph.getNumNodes(), before) << "the Poly MIDI node";
    ASSERT_TRUE(p.undo.undo());
    EXPECT_EQ(graph.getNumNodes(), before);
    EXPECT_FALSE(p.isPoly("Oscillator"));
    EXPECT_FALSE(p.isPoly("Filter"));
    EXPECT_FALSE(p.undo.canUndo());
}
