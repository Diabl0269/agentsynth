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
    EXPECT_EQ(header->getChooseControlButton(), nullptr) << "an amount has no other control to move to";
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
