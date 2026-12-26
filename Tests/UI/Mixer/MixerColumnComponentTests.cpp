// MixerColumnComponentTests.cpp -- the column-level half of the EQ curve thumbnail
// -- finding "the" EQ among a column's inserts (first in signal order) and forwarding a click
// through the column's existing onEditOnCanvas seam with the EQ's own uuid, never the strip's.
//
// Builds a minimal strip + insert(s) graph directly (the MixerFaderTests style: AudioEngine +
// AppUndoManager + a real GraphEditor, no MainComponent) rather than driving a full app/timeline
// rig -- MixerColumnComponent::setColumn() only ever reads column.inserts off the graph, so the
// nodes need not be wired into an actual signal chain for this.
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerDirectColumn.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Theme/Theme.h"
#include <gtest/gtest.h>
#include <string_view>

// buildLinearChannelRigMMT/connectStereoMMT -- a real, signal-connected TrackAudio->EQ->Strip
// chain for the removeRow() regression test below: MixerModel::spliceOutInsert (what removeRow
// calls before freeing the node) requires an actual predecessor/successor signal edge, which the
// rest of this file's hand-built MixerColumn models never wire.
#include "../../Mixer/MixerModel/MixerModelTestFixture.h"
#include "../../TestWait.h"

namespace {

/** The fill the component paints at `at` (its own paint() only, no children), read off a software image. */
juce::Colour paintedPixelMMT(juce::Component& component, juce::Point<int> at) {
    juce::Image image(juce::Image::ARGB, component.getWidth(), component.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    component.paint(g);
    return image.getPixelAt(at.x, at.y);
}

juce::AudioProcessorGraph::Node::Ptr addUuidNode(juce::AudioProcessorGraph& graph,
                                                 std::unique_ptr<juce::AudioProcessor> processor,
                                                 const juce::String& uuid) {
    auto node = graph.addNode(std::move(processor));
    node->properties.set("uuid", uuid);
    if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
        module->setNodeUuid(uuid);
    return node;
}

/** Fires `component`'s mouseUp handler with a synthesized event centred on it -- same recipe
 *  MixerPanelComponentTests.cpp's own click test uses. */
void synthesizeMouseUp(juce::Component& component) {
    const juce::Point<int> centre(component.getWidth() / 2, component.getHeight() / 2);
    component.mouseUp(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), centre.toFloat(),
                                       juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f,
                                       0.0f, 0.0f, &component, &component, juce::Time::getCurrentTime(),
                                       centre.toFloat(), juce::Time::getCurrentTime(), 1, false));
}

// Fires `component`'s REAL mouseDoubleClick() handler -- for an editable-on-double-click
// juce::Label (setEditable(false, true, false), same as this file's synthesizeMouseUp() above does
// for a plain click) that's Label::showEditor()'s own trigger, exactly what a live double-click
// produces, not a shortcut that skips the gesture and calls showEditor() directly.
void synthesizeMouseDoubleClick(juce::Component& component) {
    const juce::Point<int> centre(component.getWidth() / 2, component.getHeight() / 2);
    const juce::MouseEvent event(juce::Desktop::getInstance().getMainMouseSource(), centre.toFloat(),
                                 juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                 0.0f, &component, &component, juce::Time::getCurrentTime(), centre.toFloat(),
                                 juce::Time::getCurrentTime(), 2, false);
    component.mouseDoubleClick(event);
}

// At the dock's real Mixer-tab column height (~181px) a freshly created
// bus's insert list and EQ thumbnail must actually be visible -- not hidden behind the model bug
// (buildInsertsForColumn never looking at a bus's own chain; MixerModelBusColumnTests.cpp covers
// that half) or a resized() overlap. Checked at both the height the user actually saw (181) and a
// taller one (420) that was never in question, per the finding's own request.
void expectBusColumnShowsItsInserts(int height) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);
    synth::TimelineDoc doc;

    const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
    const auto channel = synth::buildBusChannel(graph, layout);
    ASSERT_NE(channel.strip, nullptr);

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, editor.getMacros());
    const synth::MixerColumn* busColumn = nullptr;
    for (const auto& column : snapshot.columns)
        if (column.nodeId == channel.strip->nodeID)
            busColumn = &column;
    ASSERT_NE(busColumn, nullptr);
    ASSERT_EQ(busColumn->inserts.size(), 3u) << "the model half of this fix must already hold";

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, height);
    column.setColumn(*busColumn, "");

    EXPECT_EQ(column.getInsertListForTest().getEntryCountForTest(), 3)
        << "at height " << height << ", the Gate, EQ and Compressor rows must show";
    EXPECT_TRUE(column.getInsertListForTest().isLinearForTest());
    EXPECT_TRUE(column.getEqThumbnailForTest().isVisible())
        << "at height " << height << ", the bus's own EQ must get the curve thumbnail";
}

} // namespace

TEST(MixerColumnComponentTests, BusColumnShowsInsertsAndEqThumbnailAtTheDockMixerTabHeight) {
    expectBusColumnShowsItsInserts(181);
}

TEST(MixerColumnComponentTests, BusColumnShowsInsertsAndEqThumbnailAtATallerHeight) {
    expectBusColumnShowsItsInserts(420);
}

namespace {

/** Builds a bus column with 3 inserts (buildBusChannel's Gate/EQ/Compressor chain) plus one send
 *  slot -- everything that competes with the fader for space in a real column. */
synth::MixerColumn buildStarvedColumnModel(juce::AudioProcessorGraph& graph, synth::TimelineDoc& doc,
                                           synth::MacroSet& macros, const synth::DefaultChannel& channel) {
    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    synth::MixerColumn column;
    for (const auto& candidate : snapshot.columns)
        if (candidate.nodeId == channel.strip->nodeID)
            column = candidate;
    synth::MixerSendEntry send;
    send.slot = 0;
    send.targetName = "Bus";
    column.sends.push_back(send);
    return column;
}

} // namespace

// At the bottom dock's OWN default column height (Theme's default timelinePanelHeight minus the
// dock's own tab strip, BottomDockComponent::kTabStripHeight -- never a magic 220), an insert list,
// send list, EQ thumbnail and pan knob that each reserved their own space FIRST would leave the
// fader ~0px. With 2+ inserts, a send and pan all competing for the same short column, the fader
// must still keep at least kMinFaderHeight, with a real, draggable slider (see
// docs/mixer/panel.md).
TEST(MixerColumnComponentTests, FaderKeepsItsMinimumHeightAtTheDockDefaultColumnHeight) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);
    synth::TimelineDoc doc;

    const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
    const auto channel = synth::buildBusChannel(graph, layout);
    ASSERT_NE(channel.strip, nullptr);

    auto columnModel = buildStarvedColumnModel(graph, doc, editor.getMacros(), channel);
    ASSERT_GE(columnModel.inserts.size(), 2u) << "the model half of this fix must already hold";
    ASSERT_EQ(columnModel.sends.size(), 1u);

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    const int dockColumnHeight =
        synth::theme::Metrics{}.timelinePanelHeight - synth::ui::BottomDockComponent::kTabStripHeight;
    column.setSize(140, dockColumnHeight);
    column.setColumn(columnModel, "");

    EXPECT_GE(column.getFaderForTest().getSlider().getHeight(), synth::ui::MixerColumnComponent::kMinFaderHeight)
        << "at the dock's default column height (" << dockColumnHeight
        << "px), the fader must never drop under its own minimum draggable height";
    EXPECT_FALSE(column.getFaderForTest().getSlider().getBounds().isEmpty())
        << "the fader's own slider (not just its dB readout) must stay usable, not squeezed to nothing";
}

// The flip side of the guarantee above -- with plenty of room, every section gets its full SHARED
// height (never a height sized to this column's own content, so every column's fader lines up), and
// each list inside its section is at least that tall, scrolling only when it holds more rows.
TEST(MixerColumnComponentTests, SectionsGetTheirSharedHeightWhenColumnIsTall) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);
    synth::TimelineDoc doc;

    const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
    const auto channel = synth::buildBusChannel(graph, layout);
    ASSERT_NE(channel.strip, nullptr);

    auto columnModel = buildStarvedColumnModel(graph, doc, editor.getMacros(), channel);
    ASSERT_GE(columnModel.inserts.size(), 2u);

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 600);
    column.setColumn(columnModel, "");

    using synth::ui::MixerSection;
    using Layout = synth::ui::MixerSectionLayout;
    auto& inserts = column.getSectionViewportForTest(MixerSection::Inserts);
    auto& sends = column.getSectionViewportForTest(MixerSection::Sends);
    EXPECT_EQ(inserts.getHeight(), Layout::defaultHeightOf(MixerSection::Inserts))
        << "plenty of room: the Inserts section gets its full shared height";
    EXPECT_EQ(sends.getHeight(), Layout::defaultHeightOf(MixerSection::Sends));
    EXPECT_EQ(column.getInsertListForTest().getHeight(),
              juce::jmax(inserts.getHeight(), column.getInsertListForTest().getPreferredHeight()))
        << "the list is never shorter than its section";
    EXPECT_FALSE(inserts.isScrollable()) << "3 inserts fit in 5 rows";
    EXPECT_EQ(column.getEqThumbnailForTest().getHeight(), Layout::kEqHeight - 2 * Layout::kPartGap)
        << "a part gap above and below keeps the curve off the dividers";
}

TEST(MixerColumnComponentTests, ClickForwardsEqUuidThroughOnClicked) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);

    auto stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
    dynamic_cast<ChannelStripModule*>(stripNode->getProcessor())->setShape(ChannelStripModule::Shape::Stereo);
    auto eqNode = addUuidNode(graph, std::make_unique<ParametricEQModule>(), "eq-uuid");

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 300);

    synth::MixerColumn model;
    model.nodeId = stripNode->nodeID;
    model.uuid = "strip-uuid";
    model.name = "Strip";
    model.insertChainIsLinear = true;
    model.inserts.push_back({eqNode->nodeID, "eq-uuid", "Parametric EQ", false});
    column.setColumn(model, "");

    juce::String capturedTarget;
    column.onEditOnCanvas = [&](const juce::String& target) { capturedTarget = target; };

    auto& thumbnail = column.getEqThumbnailForTest();
    ASSERT_TRUE(thumbnail.isVisible()) << "a column with a Parametric EQ insert must show the thumbnail";
    synthesizeMouseUp(thumbnail);

    EXPECT_EQ(capturedTarget, "eq-uuid") << "the click must target the EQ, not the strip";
}

TEST(MixerColumnComponentTests, TwoEqsShowsOnlyFirstInSignalOrder) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);

    auto stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
    dynamic_cast<ChannelStripModule*>(stripNode->getProcessor())->setShape(ChannelStripModule::Shape::Stereo);
    auto firstEqNode = addUuidNode(graph, std::make_unique<ParametricEQModule>(), "eq-first-uuid");
    auto secondEqNode = addUuidNode(graph, std::make_unique<ParametricEQModule>(), "eq-second-uuid");

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 300);

    synth::MixerColumn model;
    model.nodeId = stripNode->nodeID;
    model.uuid = "strip-uuid";
    model.name = "Strip";
    model.insertChainIsLinear = true;
    // Signal order: firstEqNode, then secondEqNode -- only the first should get the thumbnail.
    model.inserts.push_back({firstEqNode->nodeID, "eq-first-uuid", "Parametric EQ", false});
    model.inserts.push_back({secondEqNode->nodeID, "eq-second-uuid", "Parametric EQ", false});
    column.setColumn(model, "");

    juce::String capturedTarget;
    column.onEditOnCanvas = [&](const juce::String& target) { capturedTarget = target; };

    auto& thumbnail = column.getEqThumbnailForTest();
    ASSERT_TRUE(thumbnail.isVisible());
    synthesizeMouseUp(thumbnail);

    EXPECT_EQ(capturedTarget, "eq-first-uuid") << "only the first EQ in signal order gets the thumbnail";
}

TEST(MixerColumnComponentTests, NoEqInsertHidesTheThumbnail) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);

    auto stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
    dynamic_cast<ChannelStripModule*>(stripNode->getProcessor())->setShape(ChannelStripModule::Shape::Stereo);

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 300);

    synth::MixerColumn model;
    model.nodeId = stripNode->nodeID;
    model.uuid = "strip-uuid";
    model.name = "Strip";
    model.insertChainIsLinear = true; // no inserts at all
    column.setColumn(model, "");

    EXPECT_FALSE(column.getEqThumbnailForTest().isVisible());
}

// Removing the currently-thumbnailed EQ insert via the mixer's own row menu
// (MixerInsertList::removeRow) used to free the EQ's processor (graph.removeNode(), synchronous)
// with nothing unbinding eqThumbnail_ first -- the eventual MixerPanelComponent::rebuild() this
// mutation triggers (through onMutated) would then destroy this column, and ~MixerEqThumbnail's
// detachListeners() would dereference the already-freed module. No crash/UAF here is the primary
// assertion (this repro is exactly why the fix exists); the live-unbind counter proves the
// pre-removal hook actually ran, not that the test got lucky.
TEST(MixerColumnComponentTests, RemovingTheBoundEqRowUnbindsTheThumbnailBeforeTheNodeIsFreed) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);
    synth::TimelineDoc doc;

    // TrackAudio -> EQ -> Compressor -> Strip, all really wired -- spliceOutInsert (what
    // removeRow() calls before freeing the node) needs a real predecessor/successor signal edge.
    const auto track = doc.addTrack(synth::TrackKind::Audio, "Drums");
    const auto rig = buildLinearChannelRigMMT(graph, doc, track);
    ASSERT_NE(rig.eq, nullptr);
    ASSERT_NE(rig.strip, nullptr);

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, editor.getMacros());
    ASSERT_EQ(snapshot.columns.size(), 1u);
    const auto& columnModel = snapshot.columns[0];
    ASSERT_EQ(columnModel.inserts.size(), 2u);
    ASSERT_EQ(columnModel.inserts[0].name, "Parametric EQ") << "EQ must be first in signal order";

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 300);
    column.setColumn(columnModel, "");

    auto& thumbnail = column.getEqThumbnailForTest();
    ASSERT_TRUE(thumbnail.isVisible()) << "the EQ insert must be bound before removal";

    const int liveUnbindsBefore = synth::ui::MixerEqThumbnail::getLiveUnbindCallCountForTest();

    // Row 0 is the EQ (asserted above) -- the exact repro named in the review finding.
    column.getInsertListForTest().removeRow(0);

    EXPECT_GT(synth::ui::MixerEqThumbnail::getLiveUnbindCallCountForTest(), liveUnbindsBefore)
        << "removing the bound EQ row must unbind the thumbnail from its (now freed) module";
    EXPECT_FALSE(thumbnail.isVisible()) << "the thumbnail must hide once its EQ insert is gone";
}

// ============================================================================
// The mixer header's inline rename. Named strips gets its own persisted name; a strip boxed in a
// macro reuses the macro's rename instead (never two competing names for one column) -- see
// MixerColumnComponent::commitHeaderRename's own comment (see docs/mixer/panel.md).
// ============================================================================

TEST(MixerColumnComponentTests, DoubleClickingTheHeaderNameRenamesAnUnboxedStrip) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);

    auto stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
    auto* strip = dynamic_cast<ChannelStripModule*>(stripNode->getProcessor());
    ASSERT_NE(strip, nullptr);
    strip->setShape(ChannelStripModule::Shape::Stereo);
    ASSERT_TRUE(strip->getStripName().isEmpty()) << "unset, so the column shows today's fallback name";

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 300);

    synth::MixerColumn model;
    model.nodeId = stripNode->nodeID;
    model.uuid = "strip-uuid";
    model.name = "Channel 1";
    column.setColumn(model, "");

    auto& nameLabel = column.getHeaderForTest().getNameLabelForTest();
    ASSERT_EQ(nameLabel.getCurrentTextEditor(), nullptr) << "not editing yet";

    // The real gesture, not a shortcut: double-click opens Label's own editor (Label::showEditor(),
    // armed by setEditable(false, true, false) in MixerColumnHeader's constructor).
    synthesizeMouseDoubleClick(nameLabel);
    auto* textEditor = nameLabel.getCurrentTextEditor();
    ASSERT_NE(textEditor, nullptr) << "double-click must open the inline editor";

    textEditor->setText("Lead Vox");
    nameLabel.hideEditor(false); // false = commit (Label::hideEditor's own discard/commit contract)

    EXPECT_EQ(strip->getStripName(), "Lead Vox")
        << "an unboxed strip's rename writes ChannelStripModule's own persisted name";
    EXPECT_EQ(nameLabel.getText(), "Lead Vox");
}

TEST(MixerColumnComponentTests, RenamingABoxedStripGoesToItsMacroNotASecondStripName) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);

    auto stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
    auto* strip = dynamic_cast<ChannelStripModule*>(stripNode->getProcessor());
    ASSERT_NE(strip, nullptr);
    strip->setShape(ChannelStripModule::Shape::Stereo);

    synth::Macro macro;
    macro.name = "Drum Bus";
    macro.members.push_back("strip-uuid");
    const auto macroId = editor.getMacros().add(macro);

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 300);

    synth::MixerColumn model;
    model.nodeId = stripNode->nodeID;
    model.uuid = "strip-uuid";
    model.name = "Drum Bus"; // stripColumnName's macro-name priority, same as buildMixerSnapshot would give it
    column.setColumn(model, "");

    auto& nameLabel = column.getHeaderForTest().getNameLabelForTest();
    synthesizeMouseDoubleClick(nameLabel);
    auto* textEditor = nameLabel.getCurrentTextEditor();
    ASSERT_NE(textEditor, nullptr);
    textEditor->setText("Drums Bus 2");
    nameLabel.hideEditor(false);

    EXPECT_EQ(editor.getMacros().find(macroId)->name, "Drums Bus 2")
        << "a boxed strip's rename goes to its macro, the same one the column's own name already came from";
    EXPECT_TRUE(strip->getStripName().isEmpty())
        << "never ALSO written to the strip's own name -- that would be a second, competing name for one column";
}

namespace {

// A strip column on its own (no panel), with `inserts` listed after the strip's node.
struct EditOnCanvasRig {
    AudioEngine engine;
    AppUndoManager undoManager;
    std::unique_ptr<GraphEditor> editor;
    synth::ui::MixerColumnComponent column;
    juce::AudioProcessorGraph::Node::Ptr stripNode;
    synth::MixerColumn model;
    juce::String clicked;

    EditOnCanvasRig() {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        editor = std::make_unique<GraphEditor>(engine, &undoManager);
        editor->setSize(900, 600);
        stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
        dynamic_cast<ChannelStripModule*>(stripNode->getProcessor())->setShape(ChannelStripModule::Shape::Stereo);
        column.configure(graph, undoManager, editor->getMacros(), *editor, engine);
        column.setSize(140, 300);
        column.onEditOnCanvas = [this](const juce::String& target) { clicked = target; };
        model.nodeId = stripNode->nodeID;
        model.uuid = "strip-uuid";
        model.name = "Strip";
        model.insertChainIsLinear = true;
        model.sourceNodeId = stripNode->nodeID; // anything but empty: the chain has a start to add after
    }

    synth::ui::TrackShowModuleButton& button() { return column.getHeaderForTest().getEditOnCanvasButtonForTest(); }
};

} // namespace

// Regression test for FRO894: the column always carries an "Edit on canvas" button, named and tooltipped like the
// timeline header's target button, and the "+ Insert" row is not what it turns into.
TEST(MixerColumnComponentTests, EveryColumnShowsAnEditOnCanvasButtonBesideItsInsertRow) {
    EditOnCanvasRig rig;
    rig.column.setColumn(rig.model, "");

    auto& button = rig.button();
    EXPECT_TRUE(button.isShowing() || button.isVisible());
    EXPECT_TRUE(button.getWantsKeyboardFocus()) << "a Tab stop, like the track header's button";
    EXPECT_EQ(button.getTitle(), "Edit Strip on canvas");
    EXPECT_TRUE(button.getTooltip().containsIgnoreCase("canvas"));
    EXPECT_TRUE(rig.column.getInsertListForTest().hasAddRow()) << "an editable chain still ends in \"+ Insert\"";

    button.triggerClick();
    synth::test::waitUntil([&] { return (rig.clicked) == ("strip-uuid"); });
    EXPECT_EQ(rig.clicked, "strip-uuid") << "an unboxed straight chain edits the channel itself";
}

TEST(MixerColumnComponentTests, TheEditOnCanvasButtonStaysWhenTheChainBranchesAndTargetsItsMacro) {
    EditOnCanvasRig rig;
    rig.model.insertChainIsLinear = false;
    rig.model.editOnCanvasTargetUuid = "macro-1";
    rig.column.setColumn(rig.model, "");

    EXPECT_FALSE(rig.column.getInsertListForTest().hasAddRow()) << "a read-only chain has no \"+ Insert\"";
    EXPECT_EQ(rig.column.getInsertListForTest().getRowCount(), 0) << "and no link row stands in for it";
    EXPECT_TRUE(rig.button().isVisible()) << "the button does not come and go with the chain's shape";
    EXPECT_EQ(rig.button().getTitle(), "Edit Strip on canvas");

    rig.button().triggerClick();
    synth::test::waitUntil([&] { return (rig.clicked) == ("macro-1"); });
    EXPECT_EQ(rig.clicked, "macro-1");
}

TEST(MixerColumnComponentTests, TheEditOnCanvasButtonPressesFromTheKeyboardAndFollowsTheChannelName) {
    EditOnCanvasRig rig;
    rig.column.setColumn(rig.model, "");
    rig.model.name = "Lead";
    rig.column.setColumn(rig.model, "");

    EXPECT_EQ(rig.button().getTitle(), "Edit Lead on canvas");
    EXPECT_TRUE(rig.button().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(rig.clicked, "strip-uuid");
    rig.clicked.clear();
    EXPECT_TRUE(rig.button().keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_EQ(rig.clicked, "strip-uuid");
}

// Regression test for FRO1970: the strip's grey labels (peak readout, meter ticks, list captions) fell under the
// readable contrast on the selected strip's accent wash in three of the four themes.
TEST(MixerColumnComponentTests, TheStripsGreyTextReadsOnItsSelectionWashInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel laf;
        laf.applyTheme(theme);
        synth::ui::MixerColumnComponent column;
        column.setLookAndFeel(&laf);
        const auto fills = column.backdropFills();
        ASSERT_EQ(fills.size(), 2u);
        const auto text = synth::ui::readableOnStrip(column.getMeterReadoutForTest(), theme.colors.textMuted);
        for (const auto fill : fills)
            EXPECT_GE(synth::theme::contrastBetween(text, fill), synth::theme::kReadableTextContrast)
                << theme.id << ": the muted text on the " << (fill == fills[0] ? "plain" : "washed") << " strip";
        column.setLookAndFeel(nullptr);
    }
}

// Regression test for FRO2787: Master painted its body in the header's own shade, so its header blended into the
// column. On every column kind the header band differs from the body below it, in every theme.
TEST(MixerColumnComponentTests, EveryColumnsHeaderBandIsASeparateShadeFromItsBodyInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel laf;
        laf.applyTheme(theme);
        synth::ui::MixerColumnComponent strip;
        synth::ui::MixerMasterColumn master;
        synth::ui::MixerDirectColumn direct;
        const std::pair<const char*, juce::Component*> columns[] = {
            {"strip", &strip}, {"master", &master}, {"direct", &direct}};
        for (const auto& [name, column] : columns) {
            column->setLookAndFeel(&laf);
            column->setBounds(0, 0, 150, 400);
            auto& header = std::string_view(name) == "strip"    ? strip.getHeaderForTest()
                           : std::string_view(name) == "master" ? master.getHeaderForTest()
                                                                : direct.getHeaderForTest();
            header.setBounds(0, 0, 150, 24);
            // x near the right edge, y mid-band: past the dot, the name and the 2px stripe, so only the fill is read
            const auto headerFill = paintedPixelMMT(header, {147, 12});
            const auto bodyFill = paintedPixelMMT(*column, {75, 200});
            EXPECT_NE(headerFill.getARGB(), bodyFill.getARGB()) << theme.id << ": " << name << " header vs body";
            column->setLookAndFeel(nullptr);
        }
    }
}

// The wording is capitalised for every section, and a track with no active EQ (no EQ insert, or one with every band
// off) says so in its EQ row instead of leaving an empty block.
TEST(MixerColumnComponentTests, NoEqRowShowsAMutedNoEqNoteAndTheStripsReadNoSendsNoInsertsNoEq) {
    EXPECT_EQ(synth::ui::mixerSectionCountSummary(0, "send", "sends"), "No sends");
    EXPECT_EQ(synth::ui::mixerSectionCountSummary(0, "insert", "inserts"), "No inserts");
    EXPECT_EQ(synth::ui::mixerSectionCountSummary(1, "send", "sends"), "1 send");

    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    AppUndoManager undoManager;
    GraphEditor editor(engine, &undoManager);
    editor.setSize(900, 600);
    auto stripNode = addUuidNode(graph, std::make_unique<ChannelStripModule>(), "strip-uuid");
    dynamic_cast<ChannelStripModule*>(stripNode->getProcessor())->setShape(ChannelStripModule::Shape::Stereo);
    auto eqNode = addUuidNode(graph, std::make_unique<ParametricEQModule>(), "eq-uuid");

    synth::ui::MixerColumnComponent column;
    column.configure(graph, undoManager, editor.getMacros(), editor, engine);
    column.setSize(140, 600);

    synth::MixerColumn model;
    model.nodeId = stripNode->nodeID;
    model.uuid = "strip-uuid";
    model.name = "Strip";
    model.insertChainIsLinear = true;
    column.setColumn(model, "");

    using synth::ui::MixerSection;
    const auto& note = column.getEqEmptyNoteForTest();
    EXPECT_TRUE(note.isVisible()) << "no EQ insert: the row says so";
    EXPECT_GT(note.getWidth(), 0);
    EXPECT_GT(note.getHeight(), 0);
    EXPECT_TRUE(column.getLocalBounds().contains(note.getBounds())) << "the note stays inside its column";
    EXPECT_EQ(note.getTitle(), "No EQ") << "the screen-reader name";
    EXPECT_EQ(column.getCollapsedSectionForTest(MixerSection::Inserts).getSummary(), "No inserts");
    EXPECT_EQ(column.getCollapsedSectionForTest(MixerSection::Sends).getSummary(), "No sends");
    EXPECT_EQ(column.getCollapsedSectionForTest(MixerSection::Eq).getSummary(), "No EQ");

    auto* eq = dynamic_cast<ParametricEQModule*>(eqNode->getProcessor());
    ASSERT_NE(eq, nullptr);
    for (int band = 0; band < 24; ++band)
        eq->setBandGain(band, 0.0f);
    model.inserts.push_back({eqNode->nodeID, "eq-uuid", "Parametric EQ", false});
    column.setColumn(model, "");
    ASSERT_TRUE(column.getEqThumbnailForTest().isCurveFlat());
    EXPECT_TRUE(note.isVisible()) << "an EQ whose curve is flat draws nothing, so the note stays";

    const int before = column.getEqThumbnailForTest().getRecomputeCountForTest();
    eq->setBandGain(2, 9.0f);
    eq->setBandEnabled(2, true);
    synth::test::waitUntil([&] { return column.getEqThumbnailForTest().getRecomputeCountForTest() > before; });
    ASSERT_FALSE(column.getEqThumbnailForTest().isCurveFlat());
    EXPECT_FALSE(note.isVisible()) << "the curve bends: it takes the row";
    EXPECT_EQ(column.getCollapsedSectionForTest(MixerSection::Eq).getSummary(), "EQ");
}
