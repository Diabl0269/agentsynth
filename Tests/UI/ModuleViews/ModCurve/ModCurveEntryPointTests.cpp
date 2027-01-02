// The places that open a curve (dot-row chip, matrix chip, cable) all reach the one attenuverter curve, and the cable
// menu and cable chips behave by cable kind and by the preference. Every glyph of a curve (the chip, a Macros knob's
// chip in its output's panel, the chip on a cable) morphs through a preset, an add, a delete, undo and redo, and
// follows a drag.

#include "../../Graph/ModuleComponent/ModuleComponentTestFixture.h"
#include "../../Layout/PointEditing/PointZoomKeys.h"
#include "../CurveEditor/CurveEditorTestHelpers.h"
#include "../ShapeEditor/ShapeEditorTestHelpers.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "GlyphMorphTestHelpers.h"
#include "ModCurveTestRig.h"
#include "Modules/ADSRModule.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/GraphEditor/GraphEditorCableCurveChips.h"
#include "UI/Graph/GraphEditor/GraphEditorCableMenu.h"
#include "UI/Graph/ModMatrixCurveColumn.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h"
#include "UI/Graph/Snapshots/SnapshotsCard.h"
#include "UI/Graph/Snapshots/SnapshotsPanel.h"
#include "UI/Layout/PointEditing/PointZoomBar.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/ModCurve/ModCurveChip.h"
#include "UI/ModuleViews/ModCurve/ModCurveWindow.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaPanel.h"
#include "UI/ModuleViews/ShapeEditor/LfoShapesAdapter.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDropCurve.h"
#include "UI/ModuleViews/ShapeEditor/ShapeListEditor.h"
#include "UI/Settings/PreferencesSettingsTab/PreferencesSettingsTab.h"
#include <cmath>
#include <set>

using synth::ui::CableMenuItem;
using Cable = graph_editor_types::VisibleCable;

namespace {
Cable cableOf(Cable::Kind kind, synth::ui::CableSignal signal, bool poly) {
    Cable c;
    c.kind = kind;
    c.signal = signal;
    c.isPolyBus = poly;
    return c;
}

struct Launched {
    std::unique_ptr<synth::ui::ModCurveBox> box;
    Launched() {
        synth::ui::test_hooks::modCurvePopoverLauncherForTest() = [this](std::unique_ptr<synth::ui::ModCurveBox> b,
                                                                         juce::Component&) { box = std::move(b); };
    }
    ~Launched() {
        box.reset();
        synth::ui::test_hooks::modCurvePopoverLauncherForTest() = nullptr;
    }
};
} // namespace

TEST(CableMenuItems, EditCurveIsOfferedByCableKind) {
    using K = Cable::Kind;
    using S = synth::ui::CableSignal;
    EXPECT_EQ(synth::ui::cableMenuItemsFor(cableOf(K::AttenuverterChain, S::ModCV, false)).size(), 2u);
    EXPECT_EQ(synth::ui::cableMenuItemsFor(cableOf(K::ModRouting, S::ModCV, false)).size(), 2u);
    EXPECT_EQ(synth::ui::cableMenuItemsFor(cableOf(K::ModRouting, S::PolyBus, true)).size(), 1u);
    EXPECT_EQ(synth::ui::cableMenuItemsFor(cableOf(K::Direct, S::Audio, false)).size(), 1u);
    EXPECT_EQ(synth::ui::cableMenuItemsFor(cableOf(K::Direct, S::Midi, false)).size(), 1u);
}

TEST_F(ModuleComponentTest, DotRowChipAndMatrixChipEditTheSameCurve) {
    Fixture f;
    Launched launched;
    juce::Component anchor;
    synth::ui::ModCurveChip dotChip, matrixChip;
    synth::ui::wireModCurveChip(dotChip, *f.editor, f.attenId, "LFO");
    synth::ui::mod_matrix_curve::wireChip(matrixChip, f.editor.get(), f.attenId);
    synth::ui::mod_matrix_curve::nameChip(matrixChip, 2);
    EXPECT_EQ(matrixChip.getTitle(), "Routing 3 curve");
    EXPECT_FALSE(dotChip.showsBentCurve());

    clickNow(dotChip);
    ASSERT_NE(launched.box, nullptr) << "the dot row chip opens the box";
    synth::ui::ModCurveEditTarget(*f.editor, f.attenId).setOnce(synth::ModCurve::preset(synth::ModCurve::Preset::Log));
    dotChip.refresh();
    matrixChip.refresh();
    EXPECT_TRUE(dotChip.showsBentCurve());
    EXPECT_TRUE(matrixChip.showsBentCurve()) << "both chips read the one attenuverter curve";
    EXPECT_EQ(synth::ui::ModCurveEditTarget(*f.editor, f.attenId).read().value(),
              synth::ModCurve::preset(synth::ModCurve::Preset::Log));
}

TEST_F(ModuleComponentTest, DirectCableSpliceKeepsChannelsAtAmountOneLinearAndUndoesInOneStep) {
    Fixture f(false);
    auto& graph = f.engine.getGraph();
    const juce::AudioProcessorGraph::Connection direct{{f.lfoId, 0}, {f.vcaId, f.gainChannel}};
    ASSERT_TRUE(graph.addConnection(direct));
    const int nodesBefore = graph.getNumNodes();

    Cable cable = cableOf(Cable::Kind::ModRouting, synth::ui::CableSignal::ModCV, false);
    cable.id = {f.lfoId.uid, 0, f.vcaId.uid, f.gainChannel, 0};
    const auto atten = synth::ui::spliceAttenuverterIntoCable(*f.editor, cable);
    ASSERT_NE(atten.uid, 0u);
    EXPECT_FALSE(graph.isConnected(direct));
    EXPECT_TRUE(graph.isConnected({{f.lfoId, 0}, {atten, 0}}));
    EXPECT_TRUE(graph.isConnected({{atten, 0}, {f.vcaId, f.gainChannel}}));
    auto* module = dynamic_cast<AttenuverterModule*>(graph.getNodeForId(atten)->getProcessor());
    ASSERT_NE(module, nullptr);
    EXPECT_TRUE(module->getCurve().isLinear());
    auto* amount = dynamic_cast<juce::AudioParameterFloat*>(module->getParameters()[1]);
    ASSERT_NE(amount, nullptr);
    EXPECT_NEAR(amount->get(), 1.0f, 1e-4f);

    f.undo.undo();
    EXPECT_TRUE(graph.isConnected(direct));
    EXPECT_EQ(graph.getNumNodes(), nodesBefore);
}

TEST_F(ModuleComponentTest, CableChipHasNoHitAreaWhilePreferenceIsOffAndOpensBoxWhenOn) {
    Fixture f;
    Launched launched;
    f.refresh();
    const auto cables = f.editor->buildVisibleCables();
    const Cable* chain = nullptr;
    for (const auto& c : cables)
        if (c.kind == Cable::Kind::AttenuverterChain)
            chain = &c;
    ASSERT_NE(chain, nullptr);
    const auto centre =
        synth::ui::cable_curve_chips::rectOf(synth::ui::cable_curve_chips::layoutFor(*f.editor), chain->id.attenUid)
            .getCentre();

    f.editor->showCurvesOnCables = false;
    EXPECT_EQ(synth::ui::cable_curve_chips::chipAt(*f.editor, centre).uid, 0u);
    EXPECT_FALSE(synth::ui::cable_curve_chips::press(*f.editor, *f.editor, centre));
    EXPECT_EQ(launched.box, nullptr);

    f.editor->showCurvesOnCables = true;
    EXPECT_EQ(synth::ui::cable_curve_chips::chipAt(*f.editor, centre).uid, f.attenId.uid);
    EXPECT_TRUE(synth::ui::cable_curve_chips::press(*f.editor, *f.editor, centre));
    EXPECT_NE(launched.box, nullptr) << "a press on the chip opens the box";
    const auto knob = juce::Point<float>((chain->p1.x + chain->p2.x) * 0.5f, (chain->p1.y + chain->p2.y) * 0.5f);
    EXPECT_EQ(synth::ui::cable_curve_chips::chipAt(*f.editor, knob).uid, 0u) << "the knob itself is not the chip";
}

class CurvePreferenceTest : public ::testing::Test {
protected:
    void SetUp() override {
        juce::PropertiesFile::Options options;
        options.applicationName = "ModCurvePrefTest";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        appProperties.setStorageParameters(options);
        appProperties.getUserSettings()->clear();
    }
    void TearDown() override { appProperties.getUserSettings()->clear(); }
    juce::ApplicationProperties appProperties;
};

TEST_F(CurvePreferenceTest, ShowCurvesOnCablesDefaultsOffPersistsAndReachesTheEditor) {
    {
        PreferencesSettingsTab tab(appProperties);
        EXPECT_FALSE(tab.isShowCurvesOnCablesEnabled());
        EXPECT_FALSE(appProperties.getUserSettings()->containsKey("showCurvesOnCables"));
        tab.setShowCurvesOnCablesEnabled(true);
    }
    PreferencesSettingsTab again(appProperties);
    EXPECT_TRUE(again.isShowCurvesOnCablesEnabled());
}

// Regression test for FRO1445: every curve editor draws its first and last dot whole and the shape edge to edge. One
// guard over every user of CurveEditorComponent: the envelope card, the LFO card and its morph card, the shape window
// (Filter and LFO), the modulation curve box and window and the "Draw or type" box. A user missing from
// `registeredUsers()` fails the scan below, so a new editor cannot join without a dot check.
using synth::ui::CurveEditorComponent;
using synth::ui::CurveEditorGeometry;

namespace {

constexpr float kDotExtent = CurveEditorGeometry::kNodeMaxExtentPx;

/** The line as drawn runs from the first node to the last; each dot, at its widest, must lie inside the component. */
void expectEndDotsInside(CurveEditorComponent& editor, const juce::String& what) {
    ASSERT_GT(editor.getWidth(), 40) << what;
    const auto line = editor.getDrawnCurvePointsForTest();
    ASSERT_GE(line.size(), 2u) << what;
    EXPECT_GE(line.front().x - kDotExtent, editor.plotBounds().getX())
        << what << ": the first dot is cut by the left edge";
    EXPECT_LE(line.back().x + kDotExtent, editor.plotBounds().getRight())
        << what << ": the last dot is cut by the right edge";
}

/** A free-mode editor's shape spans the box: its ends sit at the insets and nowhere short of them. */
void expectSpansTheBox(CurveEditorComponent& editor, const juce::String& what) {
    const auto line = editor.getDrawnCurvePointsForTest();
    ASSERT_GE(line.size(), 2u) << what;
    EXPECT_NEAR(line.front().x, editor.plotBounds().getX() + CurveEditorGeometry::kNodeInsetPx, 0.51f) << what;
    EXPECT_NEAR(line.back().x, editor.plotBounds().getRight() - CurveEditorGeometry::kNodeInsetPx, 0.51f)
        << what << ": the shape stops short of the right edge";
}

/** The ring of the first dot is painted at its left extreme: not clipped away by the edge. */
void expectFirstDotPaintedWhole(CurveEditorComponent& editor, const juce::String& what) {
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), false, 1.0f);
    const auto first = editor.getDrawnCurvePointsForTest().front();
    const auto ringLeft =
        image.getPixelAt((int)std::floor(first.x - CurveEditorGeometry::kNodeRadiusPx), (int)std::round(first.y));
    const auto beyond = image.getPixelAt((int)editor.plotBounds().getX() - 1, (int)std::round(first.y));
    EXPECT_NE(ringLeft, beyond) << what << ": no ring pixel where the first dot's left edge should be";
}

std::set<juce::String> registeredUsers() {
    return {"Graph/CardBody/CardBodyViews.cpp",
            "Graph/ModuleComponent/ModuleComponentLfoCard.cpp",
            "Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h",
            "ModuleViews/ModCurve/ModCurveEditorView.cpp",
            "ModuleViews/ShapeEditor/Formula/FormulaPanel.cpp",
            "ModuleViews/ShapeEditor/ShapeListEditor.h"};
}

} // namespace

TEST_F(ModuleComponentTest, EveryCurveEditorUserIsCoveredByTheEdgeDotGuard) {
    // The checkout that holds this very test file, found from the working directory upwards: a plain "first
    // directory with Source/UI" walk lands in an enclosing checkout when the tests run from a worktree's root.
    auto root = juce::File::getCurrentWorkingDirectory();
    const juce::String thisTest = "Tests/UI/ModuleViews/ModCurve/ModCurveEntryPointTests.cpp";
    while (root.getParentDirectory() != root &&
           !(root.getChildFile("Source/UI").isDirectory() && root.getChildFile(thisTest).existsAsFile()))
        root = root.getParentDirectory();
    const auto source = root.getChildFile("Source/UI");
    ASSERT_TRUE(source.isDirectory()) << source.getFullPathName();
    std::set<juce::String> found;
    for (const auto& file : source.findChildFiles(juce::File::findFiles, true, "*.h;*.cpp")) {
        const auto text = file.loadFileAsString();
        const bool owns = text.contains("CurveEditorComponent curve") ||
                          text.contains("CurveEditorComponent editor_") ||
                          text.contains("make_unique<synth::ui::CurveEditorComponent>") ||
                          text.contains("make_unique<CurveEditorComponent>");
        if (owns)
            found.insert(file.getRelativePathFrom(source).replaceCharacter('\\', '/'));
    }
    EXPECT_FALSE(found.empty());
    for (const auto& path : found)
        EXPECT_TRUE(registeredUsers().count(path) > 0)
            << path << " owns a curve editor but the edge-dot guard does not cover it: add a case below";
}

TEST_F(ModuleComponentTest, ModCurveBoxAndWindowDrawBothEndDotsWholeAndSpanTheBox) {
    BoxRig box;
    box.box->setSize(320, 260);
    expectEndDotsInside(box.editor(), "mod curve box");
    expectSpansTheBox(box.editor(), "mod curve box");
    expectFirstDotPaintedWhole(box.editor(), "mod curve box");

    synth::ui::ModCurveWindowContent window(box.target);
    window.setSize(520, 440);
    expectEndDotsInside(window.view().editor(), "mod curve window");
    expectSpansTheBox(window.view().editor(), "mod curve window");
}

TEST_F(ModuleComponentTest, ShapeWindowsDrawBothEndDotsWhole) {
    synth::ui::test::ShapeRig filter;
    synth::ui::ShapeListEditor filterEditor(filter.adapter, 0);
    filterEditor.setSize(720, 460);
    expectEndDotsInside(filterEditor.getCurveEditor(), "filter shape window");
    expectFirstDotPaintedWhole(filterEditor.getCurveEditor(), "filter shape window");

    AudioEngine engine;
    auto* lfo = new LFOModule();
    const auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
    AppUndoManager undo;
    auto adapter = std::make_shared<synth::ui::LfoShapesAdapter>(*lfo, &undo, engine.getGraph(), node->nodeID, "LFO");
    synth::ui::ShapeListEditor lfoEditor(adapter, 0);
    lfoEditor.setSize(720, 460);
    expectEndDotsInside(lfoEditor.getCurveEditor(), "LFO shape window");
    expectSpansTheBox(lfoEditor.getCurveEditor(), "LFO shape window");
}

TEST_F(ModuleComponentTest, TheDrawOrTypeBoxDrawsBothEndDotsWholeSmallAndGrown) {
    synth::ui::FormulaPanel box({.sketch = synth::ui::typedSketch("x")});
    expectEndDotsInside(box.getPicture(), "small box");
    expectSpansTheBox(box.getPicture(), "small box");
    expectFirstDotPaintedWhole(box.getPicture(), "small box");
    box.setGrown(true);
    expectEndDotsInside(box.getPicture(), "grown box");
    expectSpansTheBox(box.getPicture(), "grown box");
}

// The morph map joins the same guard: a dot or the cursor at any corner of its plot, with its selected ring and its
// keyboard stop's ring, lies inside the plot's border, in every host of a map (the Filter card, the LFO card and the
// shape window). A host missing from `registeredMapOwners()` fails the scan, so a new map cannot join without a check.
namespace {

void expectMorphMapCornersInside(synth::ui::MorphMap& map, const juce::String& what) {
    using synth::ui::MorphMap;
    ASSERT_GT(map.getWidth(), 40) << what;
    const auto plot = map.getPlotArea();
    constexpr float kRing = MorphMap::kDotRadius + MorphMap::kDotRingGap + 1.0f;
    std::vector<MorphMap::Dot> dots;
    int slot = 0;
    for (const float x : {0.0f, 1.0f})
        for (const float y : {0.0f, 1.0f})
            dots.push_back({"corner" + juce::String(slot), x, y, std::nullopt, slot++});
    map.setDots(dots);
    for (int i = 0; i < 4; ++i) {
        map.setSelected(i);
        EXPECT_TRUE(plot.contains(juce::Rectangle<float>(kRing * 2.0f, kRing * 2.0f).withCentre(map.getDotCentre(i))))
            << what << ": dot " << i << " crosses the border";
        EXPECT_TRUE(plot.contains(map.getDotStop(i)->getBounds().toFloat()))
            << what << ": dot " << i << "'s keyboard ring crosses the border";
    }
}

std::set<juce::String> registeredMapOwners() {
    return {"Graph/ModuleComponent/MorphShapesCard/MorphShapesCard.h", "Graph/Snapshots/SnapshotsPanel.h",
            "ModuleViews/ShapeEditor/ShapeListEditor.h"};
}

} // namespace

TEST_F(ModuleComponentTest, EveryMorphMapOwnerIsCoveredByTheEdgeDotGuard) {
    auto root = juce::File::getCurrentWorkingDirectory();
    const juce::String thisTest = "Tests/UI/ModuleViews/ModCurve/ModCurveEntryPointTests.cpp";
    while (root.getParentDirectory() != root &&
           !(root.getChildFile("Source/UI").isDirectory() && root.getChildFile(thisTest).existsAsFile()))
        root = root.getParentDirectory();
    const auto source = root.getChildFile("Source/UI");
    ASSERT_TRUE(source.isDirectory()) << source.getFullPathName();
    std::set<juce::String> found;
    for (const auto& file : source.findChildFiles(juce::File::findFiles, true, "*.h;*.cpp")) {
        const auto text = file.loadFileAsString();
        if (text.contains("ShapeWindowMap map") || text.contains(" MorphMap map") ||
            text.contains("make_unique<MorphMap>") || text.contains("make_unique<synth::ui::MorphMap>"))
            found.insert(file.getRelativePathFrom(source).replaceCharacter('\\', '/'));
    }
    EXPECT_FALSE(found.empty());
    for (const auto& path : found)
        if (!path.startsWith("ModuleViews/MorphMap/"))
            EXPECT_TRUE(registeredMapOwners().count(path) > 0)
                << path << " owns a morph map but the edge-dot guard does not cover it: add a case below";
}

TEST_F(ModuleComponentTest, EveryMorphMapHostKeepsItsCornerDotsInsideTheBorder) {
    {
        synth::ui::test::ShapeRig rig;
        synth::ui::ShapeListEditor editor(rig.adapter, 0);
        editor.setSize(720, 460);
        expectMorphMapCornersInside(editor.getMap(), "shape window");
    }
    AudioEngine engine;
    GraphEditor editor(engine);
    AppUndoManager undo;
    {
        auto* filter = new FilterModule();
        const auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(filter));
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(filter, "filterType")) =
            FilterModule::kCustomTypeIndex;
        ModuleComponent card(filter, node->nodeID, editor, &undo);
        card.timerCallback();
        ASSERT_NE(card.getMorphCard(), nullptr);
        expectMorphMapCornersInside(card.getMorphCard()->getMap(), "Filter card");
    }
    {
        auto* lfo = new LFOModule();
        const auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(lfo));
        synth::LfoCustomShapes list;
        for (int i = 0; i < 3; ++i)
            list.shapes.push_back({"s" + juce::String(i),
                                   synth::LfoCustomWave::preset(synth::LfoCustomWave::Preset::Triangle),
                                   {0.2f * (float)i + 0.1f, 0.5f}});
        lfo->setCustomShapes(list);
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(lfo, "shape")) = LFOModule::kCustomShapeIndex;
        ModuleComponent card(lfo, node->nodeID, editor, &undo);
        card.timerCallback();
        ASSERT_NE(card.getMorphCard(), nullptr);
        expectMorphMapCornersInside(card.getMorphCard()->getMap(), "LFO card");
    }
    {
        auto* delay = new DelayModule();
        const auto node = engine.getGraph().addNode(std::unique_ptr<juce::AudioProcessor>(delay));
        delay->getSnapshots()->setList({delay->getSnapshots()->capture("one")});
        juce::Component canvas;
        ModuleComponent card(delay, node->nodeID, editor, &undo);
        canvas.addAndMakeVisible(card);
        card.getSnapshotsCard()->open(false, false);
        ASSERT_NE(card.getSnapshotsCard()->panel(), nullptr);
        expectMorphMapCornersInside(card.getSnapshotsCard()->panel()->map(), "snapshots panel");
    }
}

TEST_F(ModuleComponentTest, LfoAndEnvelopeCardsDrawBothEndDotsWhole) {
    AudioEngine engine;
    GraphEditor editor(engine);
    {
        LFOModule lfo;
        ModuleComponent card(&lfo, juce::AudioProcessorGraph::NodeID(1), editor);
        *dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&lfo, "shape")) = LFOModule::kCustomShapeIndex;
        card.timerCallback();
        CurveEditorComponent* curve = nullptr;
        for (auto* child : card.getChildren())
            if (auto* c = dynamic_cast<CurveEditorComponent*>(child))
                curve = c;
        ASSERT_NE(curve, nullptr);
        expectEndDotsInside(*curve, "LFO card");
        expectSpansTheBox(*curve, "LFO card");
        expectFirstDotPaintedWhole(*curve, "LFO card");
    }
    {
        ADSRModule adsr;
        ModuleComponent card(&adsr, juce::AudioProcessorGraph::NodeID(2), editor);
        juce::ToggleButton* toggle = nullptr;
        for (auto* child : card.getChildren())
            if (auto* t = dynamic_cast<juce::ToggleButton*>(child))
                if (t->getTitle() == "Show Envelope Graph")
                    toggle = t;
        ASSERT_NE(toggle, nullptr);
        toggle->setToggleState(true, juce::sendNotificationSync);
        CurveEditorComponent* curve = nullptr;
        for (auto* child : card.getChildren())
            if (auto* c = dynamic_cast<CurveEditorComponent*>(child))
                curve = c;
        ASSERT_NE(curve, nullptr);
        expectEndDotsInside(*curve, "envelope card");
        expectFirstDotPaintedWhole(*curve, "envelope card");
    }
}

// ---- The glyphs of a curve morph through every edit (docs/layout/glyph-morph.md) ----

using namespace glyph_morph_test;

TEST(ModCurveGlyphMorph, AMacroKnobsIdentityIsTheSameKeyItsGlyphUses) {
    Fixture f;
    const juce::AudioProcessorGraph::NodeID bank{77};
    EXPECT_EQ(synth::ui::ModCurveEditTarget::forMacroKnob(*f.editor, bank, 2)->identity(),
              synth::ui::ModCurveEditTarget::identityOf(bank, 2));
    EXPECT_NE(synth::ui::ModCurveEditTarget::identityOf(bank, 2), synth::ui::ModCurveEditTarget::identityOf(bank, 3));
    EXPECT_NE(synth::ui::ModCurveEditTarget::identityOf(bank, 0), synth::ui::ModCurveEditTarget::identityOf(bank));
}

// ---- The owners ----

namespace {

// The curve box on an attenuverter, or on knob 0 of a Macros bank added to the same graph, with the edits every owner
// is held to: a preset, a double-click add, a double-click delete, undo and redo.
struct OwnerRig {
    GlyphClock clock;
    BoxRig rig;
    std::shared_ptr<synth::ui::ModCurveEditTarget> target;
    std::unique_ptr<synth::ui::ModCurveBox> macroBox;
    juce::AudioProcessorGraph::NodeID bank;

    explicit OwnerRig(bool macroKnob) {
        if (macroKnob) {
            bank = rig.f.engine.getGraph().addNode(std::make_unique<MacroControlModule>())->nodeID;
            target = synth::ui::ModCurveEditTarget::forMacroKnob(*rig.f.editor, bank, 0);
            macroBox = std::make_unique<synth::ui::ModCurveBox>(target, synth::ui::ModCurvePresetStore(rig.folder.dir));
            macroBox->setSize(320, 260);
        } else {
            target = rig.target;
            rig.box->setSize(320, 260);
        }
    }
    ~OwnerRig() { macroBox.reset(); }

    synth::ui::CurveEditorComponent& editor() { return macroBox != nullptr ? macroBox->view().editor() : rig.editor(); }
    ModCurve curve() const { return target->read().value(); }
    GlyphKey key() const { return target->identity(); }
    juce::Point<float> onLine(double x) {
        const synth::ui::CurveEditorGeometry g(editor().getModel(), editor().plotBounds());
        return g.playheadPosition(editor().getModel().playheadForX(x));
    }
    void doubleClick(juce::Point<float> p) {
        using synth::ui::test::makeCurveMouseEvent;
        auto& ed = editor();
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        ed.mouseDown(makeCurveMouseEvent(ed, p, left, false, p, 1));
        ed.mouseUp(makeCurveMouseEvent(ed, p, left, false, p, 1));
        ed.mouseDown(makeCurveMouseEvent(ed, p, left, false, p, 2));
        ed.mouseUp(makeCurveMouseEvent(ed, p, left, false, p, 2));
        ed.mouseDoubleClick(makeCurveMouseEvent(ed, p, left, false, p, 2));
    }

    // Runs every edit; `poll` is what the owner's host runs after an edit (a card's poll, or nothing), `paintNow`
    // paints the owner.
    void checkEveryEdit(const std::function<void()>& poll, const std::function<GlyphLevels()>& paintNow) {
        const auto edit = [&](const char* what, const std::function<void()>& run) {
            poll();
            (void)paintNow();
            clock.t += 1000.0;
            const auto before = paintNow();
            run();
            poll();
            expectMorph(clock, paintNow, before, glyphLevels(curve()), what);
        };
        edit("a preset", [&] { target->setOnce(preset("Exp")); });
        const auto at = onLine(0.5) + juce::Point<float>(0.0f, -60.0f);
        edit("an add", [&] { doubleClick(at); });
        ASSERT_EQ(editor().getModel().getNumNodes(), 3) << "the add put a dot between the Exp curve's two";
        const auto dot = synth::ui::CurveEditorGeometry(editor().getModel(), editor().plotBounds()).nodePosition(1);
        edit("a delete", [&] { doubleClick(dot); });
        edit("an undo", [&] { ASSERT_TRUE(rig.f.undo.undo()); });
        edit("a redo", [&] { ASSERT_TRUE(rig.f.undo.redo()); });
    }

    // A dot dragged with the mouse: every step lands on the glyph at once, and the release leaves nothing morphing.
    void checkDragFollows(const std::function<void()>& poll, const std::function<GlyphLevels()>& paintNow) {
        target->setOnce(preset("S-curve"));
        poll();
        (void)paintNow();
        clock.t += 1000.0;
        auto& ed = editor();
        const synth::ui::CurveEditorGeometry g(ed.getModel(), ed.plotBounds());
        const int node = 1; // the S-curve's middle dot
        const auto from = g.nodePosition(node);
        ed.mouseDown(synth::ui::test::curveLeftClick(ed, from));
        for (int step = 1; step <= 3; ++step) {
            ed.mouseDrag(
                synth::ui::test::curveLeftDrag(ed, from + juce::Point<float>(0.0f, -15.0f * (float)step), from));
            poll();
            EXPECT_TRUE(sameLevels(paintNow(), glyphLevels(curve()), 1e-3f)) << "drag step " << step << " follows";
            EXPECT_FALSE(morph::isMorphing(key()));
        }
        ed.mouseUp(synth::ui::test::curveLeftClick(ed, from + juce::Point<float>(0.0f, -45.0f)));
        poll();
        EXPECT_FALSE(morph::isMorphing(key())) << "the release lands, even for an owner that polls later";
        EXPECT_TRUE(sameLevels(paintNow(), glyphLevels(curve()), 1e-3f));
    }

    void checkOffLands(const std::function<void()>& poll, const std::function<GlyphLevels()>& paintNow) {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        target->setOnce(preset("Log"));
        poll();
        EXPECT_TRUE(sameLevels(paintNow(), glyphLevels(preset("Log")), 1e-3f)) << "Off lands at once";
        EXPECT_FALSE(morph::isMorphing(key()));
    }
};

GlyphLevels paintChip(synth::ui::ModCurveChip& chip) {
    juce::Image image(juce::Image::ARGB, chip.getWidth(), chip.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    chip.paintEntireComponent(g, false);
    return chip.paintedLevelsForTest();
}

struct ChipOwner {
    OwnerRig r{false};
    synth::ui::ModCurveChip chip;
    ChipOwner() {
        synth::ui::wireModCurveChip(chip, *r.rig.f.editor, r.rig.f.attenId, "LFO");
        chip.setSize(synth::ui::ModCurveChip::kWidth, synth::ui::ModCurveChip::kHeight);
    }
    std::function<void()> poll() {
        return [] {}; // the chip hears every change and restore itself
    }
    std::function<GlyphLevels()> paint() {
        return [this] { return paintChip(chip); };
    }
};

// The "All cables" row of a Macros output's jack panel: the same chip, on the knob's own curve.
struct MacroChipOwner {
    OwnerRig r{true};
    synth::ui::ModCurveChip chip;
    MacroChipOwner() {
        chip.setTarget(r.target, "Macro 1");
        chip.setSize(synth::ui::ModCurveChip::kWidth, synth::ui::ModCurveChip::kHeight);
    }
    std::function<void()> poll() {
        return [] {}; // the chip hears every change and restore itself
    }
    std::function<GlyphLevels()> paint() {
        return [this] { return paintChip(chip); };
    }
};

// The cable chip has no component: it is painted with the cables, so its frame is a picture of its rectangle.
struct CableChipOwner {
    OwnerRig r{false};
    CableChipOwner() { r.rig.f.editor->showCurvesOnCables = true; }
    std::function<void()> poll() {
        return [] {};
    }
    juce::Image paintImage() {
        const auto& cables = r.rig.f.editor->buildVisibleCables();
        const auto chips = synth::ui::cable_curve_chips::layout(cables);
        for (const auto& cable : cables)
            if (cable.kind == graph_editor_types::VisibleCable::Kind::AttenuverterChain &&
                cable.id.attenUid == r.rig.f.attenId.uid) {
                const auto rect = synth::ui::cable_curve_chips::rectOf(chips, cable.id.attenUid);
                juce::Image image(juce::Image::ARGB, (int)rect.getWidth() + 4, (int)rect.getHeight() + 4, true,
                                  juce::SoftwareImageType());
                juce::Graphics g(image);
                g.addTransform(juce::AffineTransform::translation(2.0f - rect.getX(), 2.0f - rect.getY()));
                synth::ui::cable_curve_chips::paint(g, *r.rig.f.editor, cable, chips);
                return image;
            }
        ADD_FAILURE() << "no curve chip on the modulation cable";
        return {};
    }
    // The levels the chip drew are the store's for its key: read without starting anything new.
    std::function<GlyphLevels()> paint() {
        return [this] {
            (void)paintImage();
            return morph::drawn(r.key());
        };
    }
};

bool sameImage(const juce::Image& a, const juce::Image& b) {
    if (!a.isValid() || !b.isValid() || a.getBounds() != b.getBounds())
        return false;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return false;
    return true;
}

} // namespace

TEST(ModCurveGlyphMorph, TheChipMorphsThroughEveryEdit) {
    ChipOwner o;
    o.r.checkEveryEdit(o.poll(), o.paint());
}

TEST(ModCurveGlyphMorph, TheChipFollowsADragAndLandsUnderAnimationsOff) {
    {
        ChipOwner o;
        o.r.checkDragFollows(o.poll(), o.paint());
    }
    ChipOwner o;
    o.r.checkOffLands(o.poll(), o.paint());
}

TEST(ModCurveGlyphMorph, AChipBuiltMidMorphContinuesItsPredecessorsMorph) {
    ChipOwner o;
    (void)paintChip(o.chip);
    o.r.clock.t += 1000.0;
    const auto before = paintChip(o.chip);
    o.r.target->setOnce(preset("Exp"));
    (void)paintChip(o.chip);
    o.r.clock.t += 60.0;
    const auto mid = paintChip(o.chip);
    synth::ui::ModCurveChip rebuilt; // a Mod Matrix row rebuilt by the undo
    synth::ui::wireModCurveChip(rebuilt, *o.r.rig.f.editor, o.r.rig.f.attenId, "LFO");
    rebuilt.setSize(synth::ui::ModCurveChip::kWidth, synth::ui::ModCurveChip::kHeight);
    EXPECT_TRUE(sameLevels(paintChip(rebuilt), mid, 1e-4f)) << "the new chip draws what the old one did";
    EXPECT_TRUE(strictlyBetween(mid, before, glyphLevels(preset("Exp"))));
}

TEST(ModCurveGlyphMorph, TheMacroKnobChipMorphsThroughEveryEdit) {
    MacroChipOwner o;
    o.r.checkEveryEdit(o.poll(), o.paint());
}

TEST(ModCurveGlyphMorph, TheMacroKnobChipFollowsADragAndLandsUnderAnimationsOff) {
    {
        MacroChipOwner o;
        o.r.checkDragFollows(o.poll(), o.paint());
    }
    MacroChipOwner o;
    o.r.checkOffLands(o.poll(), o.paint());
}

TEST(ModCurveGlyphMorph, AMacroChipARebuiltPanelMakesCarriesOnTheMorph) {
    MacroChipOwner o;
    (void)o.paint()();
    o.r.clock.t += 1000.0;
    o.r.target->setOnce(preset("Exp"));
    (void)o.paint()();
    o.r.clock.t += 60.0;
    const auto mid = o.paint()();
    synth::ui::ModCurveChip rebuilt; // the panel was rebuilt
    rebuilt.setTarget(o.r.target, "Macro 1");
    rebuilt.setSize(synth::ui::ModCurveChip::kWidth, synth::ui::ModCurveChip::kHeight);
    EXPECT_TRUE(sameLevels(paintChip(rebuilt), mid, 1e-4f));
    EXPECT_TRUE(rebuilt.showsBentCurve()) << "bent follows the real curve, not the drawn one";
}

TEST(ModCurveGlyphMorph, TheCableChipMorphsThroughEveryEdit) {
    CableChipOwner o;
    o.r.checkEveryEdit(o.poll(), o.paint());
}

TEST(ModCurveGlyphMorph, TheCableChipsFrameIsAPictureBetweenTheTwoCurves) {
    CableChipOwner o;
    (void)o.paintImage();
    o.r.clock.t += 1000.0;
    const auto before = o.paintImage();
    o.r.target->setOnce(preset("Exp"));
    const auto first = o.paintImage(); // the old glyph, in the bent chip's accent border
    EXPECT_FALSE(sameImage(first, before)) << "the border says bent at once";
    o.r.clock.t += 80.0;
    const auto mid = o.paintImage();
    o.r.clock.t += 1000.0;
    const auto after = o.paintImage();
    EXPECT_FALSE(sameImage(mid, first)) << "80 ms on, the glyph has left the old curve";
    EXPECT_FALSE(sameImage(mid, after)) << "and has not reached the new one";
    EXPECT_FALSE(sameImage(first, after)) << "the first frame is not the new curve";
}

TEST(ModCurveGlyphMorph, TheCableChipFollowsADragAndLandsUnderAnimationsOff) {
    {
        CableChipOwner o;
        o.r.checkDragFollows(o.poll(), o.paint());
    }
    CableChipOwner o;
    o.r.checkOffLands(o.poll(), o.paint());
}

TEST_F(ModuleComponentTest, TheZoomKeysZoomTheModCurveWindowAndNotTheApp) {
    Fixture f;
    synth::ui::ModCurveWindowContent content(std::make_shared<synth::ui::ModCurveEditTarget>(*f.editor, f.attenId));
    int relayed = 0;
    content.onAppShortcut = [&](const juce::KeyPress&) { return ++relayed > 0; };
    auto& zoom = *content.view().editor().getZoomView();
    point_zoom_keys::expectKeysStayInTheWindow(content, zoom, relayed);

    const int steps = f.undo.getEditSerial();
    zoom.setView({0.25, 0.25});
    EXPECT_TRUE(content.zoomBar().isShown());
    EXPECT_EQ(f.undo.getEditSerial(), steps) << "zooming is no edit";
    content.resetButton().onClick();
    EXPECT_TRUE(zoom.view().isFit()) << "another curve shows whole";
}
