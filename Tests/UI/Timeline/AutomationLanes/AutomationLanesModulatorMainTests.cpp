// AutomationLanesModulatorMainTests.cpp -- a lane's modulators against a real MainComponent: "Add LFO
// modulator" from the lane menu (a real LFO card beside the module, cabled through the normal CV path at half
// depth, one undo step, inside the module's macro), a parameter with no CV jack, a cable patched by hand
// showing up as a row, and "Remove modulator". The row's controls are in AutomationLanesModulatorEditTests.cpp.

#include "AudioEngine/ModulationName.h"
#include "AudioEngine/ModuleTitle.h"
#include "AutomationLanesModulatorFixture.h"
#include "Modules/AttenuverterModule.h"
#include "UI/Graph/ModDot/KnobModSources.h"
#include "UI/Graph/ModDot/ModSourceCatalog.h"
#include "UI/Graph/ModulationNameParts.h"
#include "UI/Layout/ModNameFit.h"
#include "UI/Layout/NameFade.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/Timeline/AutomationLanes/AddAutomation/AddAutomationPicker.h"
#include "UI/Timeline/AutomationLanes/Modulators/ModulatorRow.h"

using namespace modulator_test;
using namespace automation_lanes_test;

TEST_F(TimelinePanelIntegrationTest, AddLfoModulatorCreatesAnLfoBesideTheModuleCabledAtHalfDepthAsOneUndoStep) {
    Scene s;
    const int raw = s.channelFor("cutoff");
    ASSERT_GE(raw, 0) << "Filter cutoff has a CV jack";
    ASSERT_TRUE(s.nodesOf<LFOModule>().empty());

    s.addLfoFromLaneMenu();

    const auto lfos = s.nodesOf<LFOModule>();
    ASSERT_EQ(lfos.size(), 1u);
    const auto lfoUuid = lfos.front()->properties["uuid"].toString();
    EXPECT_TRUE(lfoUuid.isNotEmpty());
    const auto chains = s.chainsInto(lfoUuid, raw);
    ASSERT_EQ(chains.size(), 1u) << "LFO -> attenuverter -> cutoff CV";
    EXPECT_FLOAT_EQ(s.depthOf(chains.front()), 0.5f);
    EXPECT_TRUE(s.graph().getNodeForId(chains.front().attenuverterNodeID) != nullptr);
    EXPECT_TRUE(s.graph().getNodeForId(chains.front().attenuverterNodeID)->properties["uuid"].toString().isNotEmpty());

    // Defaults: Sine, synced at 1/4, bipolar, full level.
    EXPECT_FLOAT_EQ(s.parameter(lfoUuid, "shape"), 0.0f);
    EXPECT_FLOAT_EQ(s.parameter(lfoUuid, "mode"), 1.0f);
    EXPECT_FLOAT_EQ(s.parameter(lfoUuid, "rateSync"), 5.0f);
    EXPECT_FLOAT_EQ(s.parameter(lfoUuid, "bipolar"), 1.0f);
    EXPECT_FLOAT_EQ(s.parameter(lfoUuid, "level"), 1.0f);

    // Its card sits clear of every other card.
    auto* card = s.cardFor(lfos.front()->nodeID);
    ASSERT_NE(card, nullptr);
    for (auto* other : s.mc.getGraphEditor().getModuleComponents())
        if (other != nullptr && other != card && other->isVisible())
            EXPECT_FALSE(card->getBounds().intersects(other->getBounds())) << other->getName();

    // The lane shows it.
    auto* row = s.row();
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(row->getInfo().isLfo);
    EXPECT_EQ(row->getInfo().sourceUuid, lfoUuid);

    // One undo takes the LFO, the routing and the attenuverter; one redo brings all of it back.
    ASSERT_TRUE(s.undo().undo());
    EXPECT_TRUE(s.nodesOf<LFOModule>().empty());
    EXPECT_EQ(s.nodesOf<AttenuverterModule>().size(), s.baseAttenuverters);
    EXPECT_NE(s.byUuid(s.targetUuid), nullptr) << "the module itself stays";
    EXPECT_EQ(s.row(), nullptr) << "the row follows the graph";
    ASSERT_TRUE(s.undo().redo());
    ASSERT_EQ(s.nodesOf<LFOModule>().size(), 1u);
    const auto again = s.chainsInto(lfoUuid, raw);
    ASSERT_EQ(again.size(), 1u);
    EXPECT_FLOAT_EQ(s.depthOf(again.front()), 0.5f);
    EXPECT_NE(s.row(), nullptr);
}

TEST_F(TimelinePanelIntegrationTest, AddLfoModulatorOnAMacroMemberPutsTheLfoInThatMacro) {
    Scene s;
    synth::Macro macro;
    macro.name = "Tone";
    macro.collapsed = false;
    macro.bounds = {300, 300, 400, 300};
    macro.members.push_back(s.targetUuid);
    const auto macroId = s.mc.getGraphEditor().getMacros().add(macro);
    s.mc.getGraphEditor().updateComponents();

    s.addLfoFromLaneMenu();

    const auto lfos = s.nodesOf<LFOModule>();
    ASSERT_EQ(lfos.size(), 1u);
    const auto lfoUuid = lfos.front()->properties["uuid"].toString();
    auto& macros = s.mc.getGraphEditor().getMacros();
    const auto* owner = macros.findByMember(lfoUuid);
    ASSERT_NE(owner, nullptr) << "the LFO joined a macro";
    EXPECT_EQ(owner->id, macroId);
    EXPECT_TRUE(owner->ports.empty()) << "the cable is inside the macro: no port for it";
    EXPECT_EQ(s.chainsInto(lfoUuid, s.channelFor("cutoff")).size(), 1u);

    ASSERT_TRUE(s.undo().undo());
    EXPECT_TRUE(s.nodesOf<LFOModule>().empty());
    const auto* restored = macros.find(macroId);
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->members, std::vector<juce::String>{s.targetUuid}) << "membership undone in the same step";
}

TEST_F(TimelinePanelIntegrationTest, AParameterWithNoCvJackCannotBeModulated) {
    Scene s("ADSR", "attackCurve");
    EXPECT_LT(s.channelFor("attackCurve"), 0);
    auto* header = s.panel().laneHeaderForTest(s.lane);
    ASSERT_NE(header, nullptr);
    const auto menu = header->buildMenu();
    juce::PopupMenu::MenuItemIterator it(menu, true);
    const juce::PopupMenu::Item* add = nullptr;
    while (it.next())
        if (it.getItem().itemID == synth::ui::AutomationLaneHeaderComponent::kAddModulatorMenuId)
            add = &it.getItem();
    ASSERT_NE(add, nullptr);
    EXPECT_FALSE(add->isEnabled);

    s.addLfoFromLaneMenu(); // even if a stale menu sent it
    EXPECT_TRUE(s.nodesOf<LFOModule>().empty());
}

TEST_F(TimelinePanelIntegrationTest, AnLfoCablePatchedByHandShowsUpAsAModulatorRow) {
    Scene s;
    auto lfo = addNodeWithUuid(s.mc, "LFO");
    ASSERT_NE(lfo, nullptr);
    s.mc.getGraphEditor().updateComponents();
    ASSERT_EQ(s.row(), nullptr);

    // The cable a drag onto the cutoff jack makes, recorded like one.
    const int raw = s.channelFor("cutoff");
    auto* filter = dynamic_cast<ModuleBase*>(s.target->getProcessor());
    s.mc.getGraphEditor().connectPorts(lfo->nodeID, 0, s.target->nodeID, filter->mapInputChannel(raw).visibleJackIndex,
                                       false, true);
    // The undo broadcast is async and the row lands some 60-80 ms later on a loaded machine: wait for it, up to 1 s.
    for (int i = 0; i < 50 && s.row() == nullptr; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);

    auto* row = s.row();
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(row->getInfo().isLfo);
    EXPECT_EQ(row->getInfo().sourceUuid, lfo->properties["uuid"].toString());
    EXPECT_TRUE(row->getInfo().attenuverterUuid.isNotEmpty()) << "a hand-drawn CV cable has its depth too";
}

TEST_F(TimelinePanelIntegrationTest, RemoveModulatorTakesTheRoutingAndTheLoneLfoInOneUndoStep) {
    Scene s;
    s.addLfoFromLaneMenu();
    const auto lfoUuid = s.nodesOf<LFOModule>().front()->properties["uuid"].toString();
    auto* row = s.row();
    ASSERT_NE(row, nullptr);

    row->applyMenuChoice(synth::ui::ModulatorRow::kRemoveMenuId); // destroys the row

    EXPECT_TRUE(s.nodesOf<LFOModule>().empty());
    EXPECT_EQ(s.nodesOf<AttenuverterModule>().size(), s.baseAttenuverters);
    EXPECT_EQ(s.row(), nullptr);
    ASSERT_TRUE(s.undo().undo());
    ASSERT_EQ(s.nodesOf<LFOModule>().size(), 1u);
    EXPECT_EQ(s.chainsInto(lfoUuid, s.channelFor("cutoff")).size(), 1u);
    EXPECT_NE(s.row(), nullptr);
}

TEST_F(TimelinePanelIntegrationTest, RemoveModulatorKeepsAnLfoThatStillDrivesSomethingElse) {
    Scene s;
    s.addLfoFromLaneMenu();
    auto* lfo = s.nodesOf<LFOModule>().front();
    const auto lfoUuid = lfo->properties["uuid"].toString();
    auto other = addNodeWithUuid(s.mc, "Filter");
    auto* otherFilter = dynamic_cast<ModuleBase*>(other->getProcessor());
    const int otherRaw = s.mc.getGraphEditor().modulationChannelFor(other->nodeID, "resonance");
    ASSERT_GE(otherRaw, 0);
    s.mc.getGraphEditor().connectPorts(lfo->nodeID, 0, other->nodeID,
                                       otherFilter->mapInputChannel(otherRaw).visibleJackIndex, false, false);
    s.mc.getGraphEditor().updateComponents();

    s.row()->applyMenuChoice(synth::ui::ModulatorRow::kRemoveMenuId);

    ASSERT_EQ(s.nodesOf<LFOModule>().size(), 1u) << "the LFO still drives the other filter";
    EXPECT_TRUE(s.chainsInto(lfoUuid, s.channelFor("cutoff")).empty());
    EXPECT_EQ(s.nodesOf<AttenuverterModule>().size(), s.baseAttenuverters + 1) << "only the other routing is left";
    EXPECT_EQ(s.row(), nullptr);
}

namespace {
juce::String headerModule(Scene& s) {
    s.undo().getUndoManager().dispatchPendingMessages();
    auto* header = s.panel().laneHeaderForTest(s.lane);
    return header != nullptr ? header->getModuleNameText() : juce::String("<no header>");
}
} // namespace

// Regression test for FRO2731: the header kept the unnumbered name after a second module of the kind arrived.
TEST_F(TimelinePanelIntegrationTest, ALaneHeaderFollowsASecondModuleOfItsKindAndItsUndo) {
    Scene s("Sequencer", "gate");
    const auto alone = headerModule(s);
    ASSERT_EQ(alone, synth::moduleTitle(*s.target));

    s.undo().recordStructuralChange(s.graph(), [&s] {
        addNodeWithUuid(s.mc, "Sequencer");
        s.mc.getAudioEngine().updateModuleNames();
    });
    EXPECT_EQ(headerModule(s), synth::moduleTitle(*s.target));
    EXPECT_NE(headerModule(s), alone) << "the first one is numbered now";

    ASSERT_TRUE(s.undo().undo());
    s.mc.getAudioEngine().updateModuleNames();
    EXPECT_EQ(headerModule(s), synth::moduleTitle(*s.target));
}

TEST_F(TimelinePanelIntegrationTest, ALaneHeaderFollowsALiveRenameAndItsUndo) {
    Scene s("Sequencer", "gate");
    const auto before = headerModule(s);
    s.mc.getGraphEditor().setModuleDisplayName(s.target->nodeID, "Acid line");
    EXPECT_EQ(headerModule(s), "Acid line");
    ASSERT_TRUE(s.undo().undo());
    EXPECT_EQ(headerModule(s), before);
}

namespace {
void settle(Scene& s) { s.undo().getUndoManager().dispatchPendingMessages(); }

// Cables `source`'s output called `output` to the scene's cutoff, as a drag onto the jack does.
void cableToCutoff(Scene& s, const NodePtr& source, const juce::String& output) {
    s.mc.getGraphEditor().updateComponents();
    auto* module = dynamic_cast<ModuleBase*>(source->getProcessor());
    int channel = -1;
    for (const auto& o : synth::moduleModOutputs(*module))
        if (o.label == output)
            channel = o.channel;
    ASSERT_GE(channel, 0);
    const int raw = s.channelFor("cutoff");
    s.undo().recordStructuralChange(
        s.graph(), [&] { s.mc.getAudioEngine().addModRouting(source->nodeID, channel, s.target->nodeID, raw); });
    for (int i = 0; i < 50 && s.row() == nullptr; ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
}

// No surface may fall back to the hidden helper's or a raw slot's name.
void expectNoRawNames(const juce::String& text) {
    EXPECT_FALSE(text.contains("Attenuverter")) << text;
    EXPECT_FALSE(text.contains("Mod Slot")) << text;
}
} // namespace

// The label sweep: every place a sequencer's modulation is named says which source moves which control.
TEST_F(TimelinePanelIntegrationTest, EveryModulationNameOnALaneSaysWhichSourceMovesWhichControl) {
    Scene s;
    auto sequencer = addNodeWithUuid(s.mc, "Sequencer");
    s.mc.getAudioEngine().updateModuleNames();
    cableToCutoff(s, sequencer, "Mod");
    auto* row = s.row();
    ASSERT_NE(row, nullptr);

    const auto name = synth::moduleTitle(*sequencer);
    const auto filter = synth::moduleTitle(*s.target);
    const auto source = synth::modJoin(name, "Mod");
    const auto target = synth::modJoin(filter, "Cutoff");
    const auto spoken = name + " Mod to " + filter + " Cutoff";
    EXPECT_EQ(row->getName().arrow(), source + synth::modArrow() + target);
    EXPECT_EQ(row->getTitle(), spoken);
    EXPECT_EQ(row->getSentenceText(), "Mod" + synth::modArrow() + target)
        << "a change fades out the line that was on screen, not the whole sentence";
    EXPECT_TRUE(row->getTooltip().startsWith(source + " moves " + target + ". Amount "));
    EXPECT_EQ(row->getNameButton().getTitle(), "Change source of " + source + " on " + target);
    auto* band = s.panel().modulatorBandForTest(s.lane, 0);
    ASSERT_NE(band, nullptr);
    EXPECT_EQ(band->getTitle(), spoken + " amount");
    EXPECT_TRUE(band->getTooltip().contains(source + " moves " + target));
    for (const auto& text : {row->getTitle(), row->getTooltip(), band->getTitle(), band->getTooltip()})
        expectNoRawNames(text);
    const auto sources = synth::ui::enumerateModSources(s.graph());
    EXPECT_TRUE(std::any_of(sources.begin(), sources.end(), [&](const auto& item) { return item.label() == source; }));

    // A rename of the target and a second sequencer reach the row at once.
    s.mc.getGraphEditor().setModuleDisplayName(s.target->nodeID, "Acid filter");
    settle(s);
    ASSERT_NE(s.row(), nullptr);
    EXPECT_EQ(s.row()->getName().target(), synth::modJoin("Acid filter", "Cutoff"));
    s.undo().recordStructuralChange(s.graph(), [&s] {
        addNodeWithUuid(s.mc, "Sequencer");
        s.mc.getAudioEngine().updateModuleNames();
    });
    settle(s);
    ASSERT_NE(s.row(), nullptr);
    EXPECT_EQ(s.row()->getName().source(), synth::modJoin(synth::moduleTitle(*sequencer), "Mod"));
    EXPECT_TRUE(synth::moduleTitle(*sequencer).containsAnyOf("0123456789")) << "two of a kind are numbered";

    // Narrowest, default and wide columns: the control's name is whole at each.
    for (const int width : {168, 240, 420}) {
        s.row()->setSize(width, s.row()->getHeight());
        EXPECT_TRUE(s.row()->shownSentenceForTest().contains("Cutoff")) << width << " px";
    }
}

TEST_F(TimelinePanelIntegrationTest, AnAmountLaneWithNoParameterLaneReadsAsItsModulation) {
    Scene s;
    auto sequencer = addNodeWithUuid(s.mc, "Sequencer");
    cableToCutoff(s, sequencer, "Mod");
    ASSERT_NE(s.row(), nullptr);
    const auto attenuverter = s.row()->getInfo().attenuverterUuid;
    const auto amount = s.doc().addLane(s.track, attenuverter, "amount", {-1.0f, 1.0f, 0.0f});
    s.doc().removeLane(s.lane);
    settle(s);

    auto* header = s.panel().laneHeaderForTest(amount);
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getNameButton().getTitle().contains("Attenuverter"), false);
    const auto filter = synth::moduleTitle(*s.target);
    EXPECT_EQ(header->getModuleNameText(), "Mod" + synth::modArrow() + synth::modJoin(filter, "Cutoff"));
    EXPECT_EQ(header->getTitle(), synth::moduleTitle(*sequencer) + " Mod to " + filter + " Cutoff amount lane");
    expectNoRawNames(header->getTooltip() + header->getTitle() + header->getModuleNameText());
}

TEST_F(TimelinePanelIntegrationTest, AnAmountLaneWhoseModuleIsDeletedSaysSoAndUndoNamesItAgain) {
    Scene s;
    auto sequencer = addNodeWithUuid(s.mc, "Sequencer");
    cableToCutoff(s, sequencer, "Mod");
    ASSERT_NE(s.row(), nullptr);
    const auto amount = s.doc().addLane(s.track, s.row()->getInfo().attenuverterUuid, "amount", {-1.0f, 1.0f, 0.0f});
    s.doc().removeLane(s.lane);
    settle(s);
    const auto filter = synth::moduleTitle(*s.target);
    const auto targetId = s.target->nodeID;
    s.undo().recordStructuralChange(s.graph(), [&] { s.mc.getGraphEditor().removeNodesNow({targetId}, false, false); });
    settle(s);

    auto* header = s.panel().laneHeaderForTest(amount);
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getModuleNameText(), "Mod" + synth::modArrow() + "Missing module");
    EXPECT_NE(header->getChooseControlButton(), nullptr) << "the source is still there: its modulation can move";
    EXPECT_NE(header->getDeleteLaneButton(), nullptr);
    expectNoRawNames(header->getTooltip() + header->getTitle() + header->getModuleNameText());

    s.undo().undo();
    settle(s);
    header = s.panel().laneHeaderForTest(amount);
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getModuleNameText(), "Mod" + synth::modArrow() + synth::modJoin(filter, "Cutoff"));
    EXPECT_EQ(header->getDeleteLaneButton(), nullptr);
}

// The mirror case: the source goes, the control it moved stays.
TEST_F(TimelinePanelIntegrationTest, AnAmountLaneWhoseSourceIsDeletedKeepsNoAttenuverterName) {
    Scene s;
    auto sequencer = addNodeWithUuid(s.mc, "Sequencer");
    cableToCutoff(s, sequencer, "Mod");
    ASSERT_NE(s.row(), nullptr);
    const auto amount = s.doc().addLane(s.track, s.row()->getInfo().attenuverterUuid, "amount", {-1.0f, 1.0f, 0.0f});
    s.doc().removeLane(s.lane);
    settle(s);
    const auto sourceId = sequencer->nodeID;
    s.undo().recordStructuralChange(s.graph(), [&] { s.mc.getGraphEditor().removeNodesNow({sourceId}, false, false); });
    settle(s);

    auto* header = s.panel().laneHeaderForTest(amount);
    ASSERT_NE(header, nullptr);
    EXPECT_TRUE(header->getTooltip().startsWith("Missing module")) << header->getTooltip();
    EXPECT_NE(header->getDeleteLaneButton(), nullptr);
    EXPECT_EQ(header->getChooseControlButton(), nullptr) << "no source left: nothing to move";
    expectNoRawNames(header->getModuleNameText() + header->getTooltip() + header->getTitle());

    s.undo().undo();
    settle(s);
    header = s.panel().laneHeaderForTest(amount);
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getDeleteLaneButton(), nullptr);
}

// The same names off the lane: the knob's popover rows and label, the curve box title, and all of it after a load.
TEST_F(TimelinePanelIntegrationTest, TheKnobAndCurveNamesSaySourceOutputAndTargetAlsoAfterALoad) {
    Scene s;
    auto sequencer = addNodeWithUuid(s.mc, "Sequencer");
    s.mc.getAudioEngine().updateModuleNames();
    cableToCutoff(s, sequencer, "Mod");
    s.mc.getGraphEditor().setModuleDisplayName(sequencer->nodeID, "Acid bass sequencer 12");
    settle(s);
    const auto source = synth::modJoin("Acid bass sequencer 12", "Mod");
    const auto target = synth::modJoin(synth::moduleTitle(*s.target), "Cutoff");

    const auto expectNames = [&](const char* when) {
        ASSERT_NE(s.row(), nullptr) << when;
        NodePtr filter;
        for (auto* node : s.graph().getNodes())
            if (node->properties["uuid"].toString() == s.targetUuid)
                filter = node;
        ASSERT_NE(filter, nullptr) << when;
        const auto knob = synth::ui::knobModSources(s.mc.getGraphEditor(), filter->nodeID, s.channelFor("cutoff"));
        ASSERT_EQ(knob.size(), 1u) << when;
        EXPECT_EQ(knob.front().sourceName, source) << when;
        const auto attenuverter = knob.front().attenuverterId;
        const synth::ui::ModCurveEditTarget curve(s.mc.getGraphEditor(), attenuverter);
        EXPECT_EQ(curve.title(), "Curve: " + source + synth::modArrow() + target) << when;
        // Narrowest, default and wide columns: the number, the output and the control survive.
        const auto measure = [](const juce::String& t) { return (float)t.length(); };
        for (const int width : {168, 240, 420}) {
            s.row()->setSize(width, s.row()->getHeight());
            EXPECT_TRUE(s.row()->shownSentenceForTest().contains("Mod")) << when << " " << width;
            EXPECT_TRUE(s.row()->shownSentenceForTest().contains("Cutoff")) << when << " " << width;
        }
        EXPECT_TRUE(synth::ui::fitModuleName("Acid bass sequencer 12", 10.0f, measure).endsWith(" 12"));
    };
    expectNames("live");

    const auto bundle = juce::File::createTempFile("names.agsproj");
    ASSERT_TRUE(s.mc.saveProjectForTest(bundle));
    ASSERT_TRUE(s.mc.openProjectForTest(bundle));
    settle(s);
    s.panel().setTrackAutomationExpanded(s.track, true);
    settle(s);
    expectNames("after a load");
    bundle.deleteRecursively();
}

TEST_F(TimelinePanelIntegrationTest, ALaneThatLostItsModuleOffersANewControlAndDelete) {
    Scene s;
    s.mc.getGraphEditor().removeNodesNow({s.target->nodeID}, false, false);
    for (int i = 0; i < 50; ++i) {
        auto* header = s.panel().laneHeaderForTest(s.lane);
        if (header != nullptr && header->getChooseControlButton() != nullptr)
            break;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    auto* header = s.panel().laneHeaderForTest(s.lane);
    ASSERT_NE(header, nullptr);
    EXPECT_EQ(header->getModuleNameText(), "Missing module");
    ASSERT_NE(header->getChooseControlButton(), nullptr);
    EXPECT_EQ(header->getChooseControlButton()->getTitle(), "Choose a new control");
    ASSERT_NE(header->getDeleteLaneButton(), nullptr);
    header->getDeleteLaneButton()->onClick();
    EXPECT_EQ(s.doc().getLane(s.lane), nullptr);
}

// Regression test for FRO2731: a long name lost the number that told two sequencers apart.
TEST(ModulationNameTest, AShortenedNameKeepsItsNumberAndItsOutput) {
    const auto measure = [](const juce::String& t) { return (float)t.length(); };
    const auto ellipsis = juce::String::fromUTF8("\xe2\x80\xa6");
    EXPECT_EQ(synth::ui::fitModuleName("Sequencer 1", 8.0f, measure), "Seque" + ellipsis + " 1");
    EXPECT_EQ(synth::ui::fitSourceName("Sequencer 1", "Mod", 14.0f, measure),
              synth::modJoin("Seque" + ellipsis + " 1", "Mod"));
    const synth::ModulationName name{"Sequencer", "Mod", "Filter", "Cutoff"};
    EXPECT_EQ(synth::ui::fitTargetLine(name, 100.0f, measure), "Mod" + synth::modArrow() + name.target());
    EXPECT_EQ(synth::ui::fitTargetLine(name, 15.0f, measure), "Mod" + synth::modArrow() + "Cutoff");
    const synth::ModulationName lfo{"LFO", {}, "Filter", "Cutoff"};
    EXPECT_EQ(synth::ui::fitTargetLine(lfo, 100.0f, measure), synth::modArrow().trimStart() + lfo.target());
}

TEST(ModulationNameTest, AChangedNameFadesOutBeforeTheNewOneFadesIn) {
    EXPECT_TRUE(synth::ui::nameFadeFrame(0.0).old);
    EXPECT_FLOAT_EQ(synth::ui::nameFadeFrame(0.0).alpha, 1.0f);
    EXPECT_TRUE(synth::ui::nameFadeFrame(59.0).old);
    EXPECT_FALSE(synth::ui::nameFadeFrame(60.0).old);
    EXPECT_FLOAT_EQ(synth::ui::nameFadeFrame(60.0).alpha, 0.0f);
    EXPECT_FLOAT_EQ(synth::ui::nameFadeFrame(160.0).alpha, 1.0f);
}

// An amount lane (a modulation) moved to another control: from a "Missing module" row and through Change
// parameter / Duplicate, keeping its points, depth and source; and every label such a lane can show.
namespace {

// A Sequencer's Mod into a Filter's cutoff at depth 0.3, its amount lane (two points) with no parameter lane, and a
// second Filter to move it to.
struct MoveScene {
    Scene s;
    NodePtr source;
    NodePtr other;
    synth::LaneId amount;

    explicit MoveScene(const juce::String& sourceType = "Sequencer") {
        source = addNodeWithUuid(s.mc, sourceType);
        other = addNodeWithUuid(s.mc, "Filter");
        s.mc.getAudioEngine().updateModuleNames();
        s.mc.getGraphEditor().updateComponents();
        auto* filter = dynamic_cast<ModuleBase*>(s.target->getProcessor());
        s.mc.getGraphEditor().connectPorts(source->nodeID, portCalled(*source, "Mod"), s.target->nodeID,
                                           filter->mapInputChannel(s.channelFor("cutoff")).visibleJackIndex, false,
                                           true);
        settle();
        auto* row = s.row();
        if (row == nullptr)
            return;
        const auto attenuverter = row->getInfo().attenuverterUuid;
        if (auto* depth = findParameterByID(s.byUuid(attenuverter)->getProcessor(), "amount"))
            depth->setValueNotifyingHost(depth->convertTo0to1(0.3f));
        amount = s.doc().addLane(s.track, attenuverter, "amount", {-1.0f, 1.0f, 0.0f});
        s.doc().editBreakpoints(amount, {}, {{0.0, 0.1}, {4.0, 0.6}});
        s.doc().removeLane(s.lane);
        settle();
    }

    static int portCalled(juce::AudioProcessorGraph::Node& node, const juce::String& name) {
        auto* module = dynamic_cast<ModuleBase*>(node.getProcessor());
        for (int i = 0; i < 32; ++i)
            if (module->getOutputPortLabel(i) == name)
                return i;
        return 0;
    }

    void settle() {
        for (int i = 0; i < 10; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }

    void remove(juce::AudioProcessorGraph::NodeID id) {
        s.undo().recordStructuralChange(s.graph(), [&] { s.mc.getGraphEditor().removeNodesNow({id}, true, false); });
        settle();
    }

    synth::ui::AutomationLaneHeaderComponent* header(synth::LaneId lane) { return s.panel().laneHeaderForTest(lane); }

    // The picker the lane opens for Change parameter (menu id) with `text` typed into its search; Return takes the
    // first match.
    std::vector<juce::String> pick(synth::LaneId lane, const juce::String& text,
                                   int menuId = synth::ui::AutomationLaneHeaderComponent::kChangeParameterMenuId) {
        std::unique_ptr<synth::ui::ModMatrixPicker> picker;
        synth::ui::test_hooks::laneParameterPickerHookForTest() = [&picker](auto p) { picker = std::move(p); };
        if (auto* h = header(lane))
            h->applyMenuChoice(menuId);
        synth::ui::test_hooks::laneParameterPickerHookForTest() = nullptr;
        std::vector<juce::String> offered;
        if (picker == nullptr)
            return offered;
        offered = picker->getVisibleItemTextsForTest();
        picker->setSearchTextForTest(text);
        picker->sendKeyForTest(juce::KeyPress(juce::KeyPress::returnKey));
        settle();
        return offered;
    }

    // The title of the module the routing of this Attenuverter moves; empty when it moves none.
    juce::String targetOf(const juce::String& attenuverterUuid) {
        for (const auto& r : s.mc.getAudioEngine().getModulationRoutings())
            if (auto* atten = s.graph().getNodeForId(r.attenuverterNodeID))
                if (atten->properties["uuid"].toString() == attenuverterUuid)
                    if (auto* dest = s.graph().getNodeForId(r.destNodeID))
                        return synth::moduleTitle(*dest);
        return {};
    }

    // The amount lanes of the document, as (lane, the module its routing now moves).
    std::vector<std::pair<const synth::AutomationLane*, juce::String>> amountLanes() {
        std::vector<std::pair<const synth::AutomationLane*, juce::String>> found;
        for (const auto& track : s.doc().getTracks())
            for (const auto& lane : track.lanes)
                if (lane.paramId == "amount")
                    found.emplace_back(&lane, targetOf(lane.nodeUuid));
        return found;
    }

    float depthOf(const synth::AutomationLane& lane) { return s.parameter(lane.nodeUuid, "amount"); }
};

} // namespace

TEST_F(TimelinePanelIntegrationTest, AMissingModuleModulationMovesToANewControlWithItsPointsInOneUndoStep) {
    MoveScene m;
    ASSERT_TRUE(m.amount.isValid());
    m.remove(m.s.target->nodeID);
    ASSERT_NE(m.header(m.amount), nullptr);
    ASSERT_NE(m.header(m.amount)->getChooseControlButton(), nullptr);

    m.pick(m.amount, synth::moduleTitle(*m.other) + " cutoff");

    const auto* lane = m.s.doc().getLane(m.amount);
    ASSERT_NE(lane, nullptr) << "the same lane, moved";
    EXPECT_EQ(lane->paramId, "amount") << "still a modulation";
    ASSERT_EQ(lane->points.size(), 2u);
    EXPECT_DOUBLE_EQ(lane->points[1].value, 0.6);
    EXPECT_FLOAT_EQ(lane->range.minValue, -1.0f);
    EXPECT_NEAR(m.depthOf(*lane), 0.3f, 0.001f);
    EXPECT_EQ(m.targetOf(lane->nodeUuid), synth::moduleTitle(*m.other));
    EXPECT_EQ(m.header(m.amount)->getDeleteLaneButton(), nullptr);

    ASSERT_TRUE(m.s.undo().undo());
    m.settle();
    ASSERT_NE(m.header(m.amount), nullptr);
    EXPECT_EQ(m.header(m.amount)->getModuleNameText(), "Mod" + synth::modArrow() + "Missing module");
}

TEST_F(TimelinePanelIntegrationTest, ChangeParameterOnAModulationKeepsItOneAlsoOntoAControlWithALane) {
    MoveScene m;
    ASSERT_TRUE(m.amount.isValid());
    const auto otherLane =
        m.s.doc().addLane(m.s.track, m.other->properties["uuid"].toString(), "cutoff", {20.0f, 20000.0f, 1000.0f});
    m.settle();

    const auto offered = m.pick(m.amount, synth::moduleTitle(*m.other) + " cutoff");

    EXPECT_FALSE(offered.empty());
    const auto lanes = m.amountLanes();
    ASSERT_EQ(lanes.size(), 1u);
    EXPECT_EQ(lanes[0].second, synth::moduleTitle(*m.other));
    EXPECT_EQ(lanes[0].first->points.size(), 2u);
    EXPECT_NE(m.s.doc().getLane(otherLane), nullptr) << "the control's own lane is untouched";
}

TEST_F(TimelinePanelIntegrationTest, DuplicateOnAModulationCopiesItAndKeepsTheOriginal) {
    MoveScene m;
    ASSERT_TRUE(m.amount.isValid());

    m.pick(m.amount, "cutoff", synth::ui::AutomationLaneHeaderComponent::kDuplicateMenuId);

    const auto lanes = m.amountLanes();
    ASSERT_EQ(lanes.size(), 2u);
    for (const auto& [lane, target] : lanes) {
        EXPECT_EQ(lane->points.size(), 2u) << target;
        EXPECT_NEAR(m.depthOf(*lane), 0.3f, 0.001f) << target;
    }
    EXPECT_NE(lanes[0].second, lanes[1].second);
}

// Every state an amount lane can be in names what is left of it: never a raw id or an Attenuverter, and a way to a new
// control only while there is a source to move.
TEST_F(TimelinePanelIntegrationTest, EveryAmountLaneStateNamesSourceAndTarget) {
    enum class Gone { nothing, target, source, both, attenuverter };
    for (const auto gone : {Gone::nothing, Gone::target, Gone::source, Gone::both, Gone::attenuverter}) {
        SCOPED_TRACE((int)gone);
        MoveScene m;
        ASSERT_TRUE(m.amount.isValid());
        const auto target = synth::moduleTitle(*m.s.target);
        const auto source = synth::moduleTitle(*m.source);
        const auto targetUuid = m.s.targetUuid;
        const auto attenuverterUuid = m.s.doc().getLane(m.amount)->nodeUuid;
        if (gone == Gone::target || gone == Gone::both)
            m.remove(m.s.target->nodeID);
        if (gone == Gone::source || gone == Gone::both)
            m.remove(m.source->nodeID);
        if (gone == Gone::attenuverter)
            m.remove(m.s.byUuid(attenuverterUuid)->nodeID);
        auto* header = m.header(m.amount);
        ASSERT_NE(header, nullptr);
        const auto all = header->getModuleNameText() + " | " + header->getTooltip() + " | " + header->getTitle();
        EXPECT_FALSE(all.contains("Attenuverter") || all.contains(attenuverterUuid.substring(0, 8)) ||
                     all.contains(targetUuid.substring(0, 8)))
            << all;
        EXPECT_TRUE(header->getModuleNameText().isNotEmpty()) << all;
        if (gone == Gone::nothing)
            EXPECT_TRUE(all.contains(source) && all.contains(target) && all.contains("Cutoff")) << all;
        else
            EXPECT_TRUE(all.contains("Missing module")) << all;
        if (gone == Gone::target)
            EXPECT_TRUE(all.contains("Mod")) << "the source's output is still named: " << all;
        if (gone == Gone::source)
            EXPECT_TRUE(all.contains("Cutoff")) << "the control it moved is still named: " << all;
        EXPECT_EQ(header->getChooseControlButton() != nullptr, gone == Gone::target) << all;
        EXPECT_EQ(header->getDeleteLaneButton() != nullptr, gone != Gone::nothing) << all;
    }
}

namespace {

// Spins the message loop until `ready` or about a second has passed.
template <typename Ready>
void waitFor(Ready ready) {
    for (int i = 0; i < 50 && !ready(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
}

} // namespace

// Every output the mod-source list offers, moving one control: its row says which output moves what.
TEST_F(TimelinePanelIntegrationTest, EveryModSourceOutputIsNamedOnItsRow) {
    Scene s;
    int swept = 0;
    for (const auto& type : synth::ui::newModuleSources()) {
        auto node = addNodeWithUuid(s.mc, type.typeName);
        s.mc.getAudioEngine().updateModuleNames();
        for (const auto& item : synth::ui::enumerateModSources(s.graph())) {
            if (item.node != node->nodeID)
                continue;
            SCOPED_TRACE(item.label().toStdString());
            s.undo().recordStructuralChange(s.graph(), [&] {
                s.mc.getAudioEngine().addModRouting(node->nodeID, item.channel, s.target->nodeID,
                                                    s.channelFor("cutoff"));
            });
            const auto uuid = node->properties["uuid"].toString();
            waitFor([&] { return s.row() != nullptr && s.row()->getInfo().sourceUuid == uuid; });
            auto* row = s.row();
            ASSERT_NE(row, nullptr);
            const auto target = synth::modJoin(synth::moduleTitle(*s.target), "Cutoff");
            EXPECT_EQ(row->getName().arrow(), item.label() + synth::modArrow() + target);
            expectNoRawNames(row->getTitle() + row->getTooltip());
            ++swept;
            ASSERT_TRUE(s.undo().undo());
            waitFor([&] { return s.row() == nullptr; });
        }
        // Removed as the canvas removes it, with its pending change messages delivered while it is still alive.
        s.mc.getGraphEditor().removeNodesNow({node->nodeID}, false, false);
        s.mc.getAudioEngine().updateModuleNames();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    }
    EXPECT_GT(swept, (int)synth::ui::newModuleSources().size() - 1);
}

// Every control with a CV jack, as a parameter lane, as a modulation's amount lane and after its module is deleted.
TEST_F(TimelinePanelIntegrationTest, EveryModulationTargetIsNamedOnItsLanes) {
    Scene s;
    s.doc().removeLane(s.lane);
    auto source = addNodeWithUuid(s.mc, "Sequencer");
    int swept = 0;
    for (const auto& type : synth::AIStateMapper::authorableModuleTypes()) {
        if (GraphEditor::isSingletonIOModule(type) || type == "Attenuverter")
            continue;
        auto probe = synth::AIStateMapper::createModule(type);
        auto* module = dynamic_cast<ModuleBase*>(probe.get());
        if (module == nullptr)
            continue;
        for (const auto& t : module->getModulationTargets()) {
            SCOPED_TRACE((type + " " + t.name).toStdString());
            auto node = addNodeWithUuid(s.mc, type);
            s.mc.getAudioEngine().updateModuleNames();
            s.mc.getGraphEditor().updateComponents();
            const int raw = s.mc.getGraphEditor().modulationChannelFor(node->nodeID, t.paramId);
            auto* param = findParameterByID(node->getProcessor(), t.paramId);
            if (raw < 0 || param == nullptr) {
                s.mc.getGraphEditor().removeNodesNow({node->nodeID}, false, false);
                juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
                continue;
            }
            const auto uuid = node->properties["uuid"].toString();
            const auto title = synth::moduleTitle(*node);
            const auto name = param->getName(64);
            juce::AudioProcessorGraph::NodeID attenuverter;
            s.undo().recordStructuralChange(s.graph(), [&] {
                s.mc.getAudioEngine().addModRouting(source->nodeID, MoveScene::portCalled(*source, "Mod"), node->nodeID,
                                                    raw);
            });
            for (const auto& r : s.mc.getAudioEngine().getModulationRoutings())
                if (r.destNodeID == node->nodeID && r.destChannelIndex == raw)
                    attenuverter = r.attenuverterNodeID;
            ASSERT_NE(s.graph().getNodeForId(attenuverter), nullptr);
            const auto attenuverterUuid = s.graph().getNodeForId(attenuverter)->properties["uuid"].toString();
            const auto lane = s.doc().addLane(s.track, uuid, t.paramId, {0.0f, 1.0f, 0.5f});
            const auto amount = s.doc().addLane(s.track, attenuverterUuid, "amount", {-1.0f, 1.0f, 0.0f});
            auto header = [&](synth::LaneId id) { return s.panel().laneHeaderForTest(id); };
            waitFor([&] { return header(lane) != nullptr; });
            ASSERT_NE(header(lane), nullptr);
            EXPECT_TRUE(header(lane)->getTitle().contains(name)) << header(lane)->getTitle();
            EXPECT_EQ(header(lane)->getModuleNameText(), title);
            s.doc().removeLane(lane);
            waitFor([&] { return header(amount) != nullptr; });
            ASSERT_NE(header(amount), nullptr);
            EXPECT_TRUE(header(amount)->getTitle().contains(title) && header(amount)->getTitle().contains(name))
                << header(amount)->getTitle();
            EXPECT_TRUE(header(amount)->getTitle().contains("Mod to ")) << header(amount)->getTitle();
            expectNoRawNames(header(amount)->getTitle() + header(amount)->getModuleNameText());

            s.undo().recordStructuralChange(s.graph(),
                                            [&] { s.mc.getGraphEditor().removeNodesNow({node->nodeID}, true, false); });
            waitFor([&] { return header(amount)->getModuleNameText().contains("Missing module"); });
            EXPECT_EQ(header(amount)->getModuleNameText(), "Mod" + synth::modArrow() + "Missing module");
            expectNoRawNames(header(amount)->getTitle() + header(amount)->getTooltip());
            s.doc().removeLane(amount);
            ++swept;
        }
    }
    EXPECT_GT(swept, 10);
}

// A drawn curve and bypass belong to the modulation: every way of re-pointing or copying it keeps them.
TEST_F(TimelinePanelIntegrationTest, AModulationsCurveAndBypassSurviveEveryMoveAndCopy) {
    enum class How { moveAmountLane, copyAmountLane, moveParameterLane, copyParameterLane, changeSource };
    for (const auto how : {How::moveAmountLane, How::copyAmountLane, How::moveParameterLane, How::copyParameterLane,
                           How::changeSource}) {
        SCOPED_TRACE((int)how);
        // Change source is offered only for an LFO's or an envelope's modulation.
        MoveScene m(how == How::changeSource ? "LFO" : "Sequencer");
        ASSERT_TRUE(m.amount.isValid());
        const auto oldUuid = m.s.doc().getLane(m.amount)->nodeUuid;
        auto* old = dynamic_cast<AttenuverterModule*>(m.s.byUuid(oldUuid)->getProcessor());
        const auto curve = synth::ModCurve::preset(synth::ModCurve::Preset::Exp);
        old->setCurve(curve);
        old->setBypassed(true);
        synth::LaneId parameterLane;
        if (how != How::moveAmountLane && how != How::copyAmountLane) {
            // On an Automation track, whose picker offers every control no track owns.
            const auto automation = m.s.doc().addTrack(synth::TrackKind::Automation, "Automation");
            parameterLane = m.s.doc().addLane(automation, m.s.targetUuid, "cutoff", {20.0f, 20000.0f, 1000.0f});
            m.settle();
        }
        const auto other = synth::moduleTitle(*m.other) + " cutoff";
        using Header = synth::ui::AutomationLaneHeaderComponent;
        if (how == How::moveAmountLane)
            m.pick(m.amount, other);
        else if (how == How::copyAmountLane)
            m.pick(m.amount, other, Header::kDuplicateMenuId);
        else if (how == How::moveParameterLane)
            m.pick(parameterLane, other);
        else if (how == How::copyParameterLane)
            m.pick(parameterLane, other, Header::kDuplicateMenuId);
        else {
            std::unique_ptr<synth::ui::ModMatrixPicker> picker;
            synth::ui::test_hooks::changeSourcePickerHookForTest() = [&picker](auto p) { picker = std::move(p); };
            auto* row = m.s.panel().modulatorRowForTest(parameterLane, 0);
            ASSERT_NE(row, nullptr);
            row->applyMenuChoice(synth::ui::ModulatorRow::kChangeSourceMenuId);
            synth::ui::test_hooks::changeSourcePickerHookForTest() = nullptr;
            ASSERT_NE(picker, nullptr);
            picker->setSearchTextForTest("new lfo");
            picker->sendKeyForTest(juce::KeyPress(juce::KeyPress::returnKey));
            m.settle();
        }
        int carried = 0;
        for (auto* node : m.s.nodesOf<AttenuverterModule>())
            if (node->properties["uuid"].toString() != oldUuid) {
                auto* module = dynamic_cast<AttenuverterModule*>(node->getProcessor());
                carried += !module->curveIsLinear() && module->isBypassed() ? 1 : 0;
            }
        EXPECT_EQ(carried, 1);
    }
}
