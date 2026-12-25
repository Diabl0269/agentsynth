// MixerPanelComponentTests.cpp (docs/mixer/panel.md#what-the-mixer-shows): the mixer panel's column
// set, PNG render smoke test (dark + light built-in theme, per the ticket's own test list), and
// the column-click-selects-macro gesture. Drives a real, off-screen MainComponent
// (newPatchForTest() + simulateAddAudioTrackClick(), the ChannelFlow suite's own rig style).
#include "../../TestWait.h"
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../Layout/ChipSweepLitChip.h"
#include "../SourceScan.h"
#include "AI/AIProvider.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/MasterModule.h"
#include "UI/Chrome/CanvasToolbar/CanvasToolbar.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/PanelResizeHandle.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerValueField.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/Theme.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorStrip.h"
#include "UI/Timeline/ClipSizingButton.h"
#include "UI/Timeline/TempoLane/TempoLane.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>
#include <regex>
#include <vector>

namespace {

// Same minimal mock as every other headless MainComponent test in this suite (ChannelFlowTestFixture.h's
// MockProviderCFT) -- a unique name to avoid an ODR clash across test translation units.
class MockProviderMPCT : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockMPCT"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        callback({"MockModel"}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        AIResponse response;
        response.success = true;
        if (callback)
            callback(response);
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String& name) override { model = name; }
    juce::String getCurrentModel() const override { return model; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    juce::String model = "MockModel";
    int requestTimeoutMs = 240000;
};

} // namespace

TEST(MixerPanelComponentTests, MixerPanelRendersOneColumnPerStripPlusDirectPlusMaster) {
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();
    mc.simulateAddAudioTrackClick();
    mc.simulateAddAudioTrackClick();

    auto& mixerPanel = mc.getBottomDock().getMixerPanel();
    mixerPanel.rebuild();

    EXPECT_EQ(mixerPanel.getColumnCount(), 4)
        << "2 strips + Direct + Master (docs/mixer/panel.md#what-the-mixer-shows)";
}

TEST(MixerPanelComponentTests, MixerPanelPngRenderSmokeTestDarkTheme) {
    // Isolates "bottomDockActiveTab" on the shared on-disk settings file -- dock.setActiveTab()
    // below persists it, and left uncleared it would clobber a later test's "Timeline" default
    // assumption (see the guard's own comment / BottomDockComponentTests.cpp's own use of it).
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();
    mc.simulateAddAudioTrackClick();

    auto& dock = mc.getBottomDock();
    dock.setActiveTab(synth::ui::BottomDockComponent::Tab::Mixer);
    dock.setSize(1400, 300);

    synth::theme::AppLookAndFeel laf;
    for (const auto& t : synth::theme::builtInThemes()) {
        if (t.name != "Obsidian")
            continue;
        laf.applyTheme(t);
        dock.setLookAndFeel(&laf);
        const auto img = dock.createComponentSnapshot(dock.getLocalBounds());
        EXPECT_GT(img.getWidth(), 0);
        EXPECT_GT(img.getHeight(), 0);
        dock.setLookAndFeel(nullptr);
    }
}

TEST(MixerPanelComponentTests, MixerPanelPngRenderSmokeTestLightTheme) {
    // Same isolation as the dark-theme test above.
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();
    mc.simulateAddAudioTrackClick();

    auto& dock = mc.getBottomDock();
    dock.setActiveTab(synth::ui::BottomDockComponent::Tab::Mixer);
    dock.setSize(1400, 300);

    synth::theme::AppLookAndFeel laf;
    for (const auto& t : synth::theme::builtInThemes()) {
        if (t.name != "Daylight")
            continue;
        laf.applyTheme(t);
        dock.setLookAndFeel(&laf);
        const auto img = dock.createComponentSnapshot(dock.getLocalBounds());
        EXPECT_GT(img.getWidth(), 0);
        EXPECT_GT(img.getHeight(), 0);
        dock.setLookAndFeel(nullptr);
    }
}

TEST(MixerPanelComponentTests, ClickingAColumnSelectsItsOwningMacroOnTheCanvas) {
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();
    mc.simulateAddAudioTrackClick(); // boxes {Track Audio, Gate, EQ, Compressor, Strip} into one macro

    auto& mixerPanel = mc.getBottomDock().getMixerPanel();
    mixerPanel.rebuild();
    mixerPanel.setSize(1400, 300);
    mixerPanel.resized();

    ASSERT_EQ(mc.getGraphEditor().getMacros().size(), 1);
    const auto macroId = mc.getGraphEditor().getMacros().getAll().front().id;
    EXPECT_FALSE(mc.getGraphEditor().getMacroController().isMacroSelected(macroId));

    // getStripColumnForTest is a stable handle onto the real column component -- a real
    // juce::Viewport's own child layout (scrollbars, the viewed-content wrapper) is not something
    // a test should have to reason about (see this accessor's own comment).
    auto* columnComponent = mixerPanel.getStripColumnForTest(0);
    ASSERT_NE(columnComponent, nullptr);
    const juce::Point<int> centre(columnComponent->getWidth() / 2, 12); // inside the header band
    columnComponent->mouseDown(juce::MouseEvent(
        juce::Desktop::getInstance().getMainMouseSource(), centre.toFloat(),
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, columnComponent,
        columnComponent, juce::Time::getCurrentTime(), centre.toFloat(), juce::Time::getCurrentTime(), 1, false));
    columnComponent->mouseUp(juce::MouseEvent(
        juce::Desktop::getInstance().getMainMouseSource(), centre.toFloat(),
        juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, columnComponent,
        columnComponent, juce::Time::getCurrentTime(), centre.toFloat(), juce::Time::getCurrentTime(), 1, false));

    EXPECT_TRUE(mc.getGraphEditor().getMacroController().isMacroSelected(macroId));
}

// Regression test for FRO894: the button selects the channel's macro like a header click does, and brings it into
// view, so a press always shows something.
TEST(MixerPanelComponentTests, TheEditOnCanvasButtonSelectsTheMacroAndBringsItIntoView) {
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();
    mc.simulateAddAudioTrackClick();

    auto& mixerPanel = mc.getBottomDock().getMixerPanel();
    mixerPanel.rebuild();
    mixerPanel.setSize(1400, 300);
    mixerPanel.resized();

    auto& canvas = mc.getGraphEditor();
    ASSERT_EQ(canvas.getMacros().size(), 1);
    const auto macro = canvas.getMacros().getAll().front();
    const auto macroCentre = macro.bounds.toFloat().getCentre();
    canvas.centreViewOn({macroCentre.x + 1500.0f, macroCentre.y + 1500.0f});
    ASSERT_FALSE(canvas.getVisibleCanvasRect().contains(macroCentre)) << "the macro starts off screen";
    ASSERT_FALSE(canvas.getMacroController().isMacroSelected(macro.id));

    auto* column = mixerPanel.getStripColumnForTest(0);
    ASSERT_NE(column, nullptr);
    column->getHeaderForTest().getEditOnCanvasButtonForTest().triggerClick();
    synth::test::waitUntil([&] { return canvas.getMacroController().isMacroSelected(macro.id); });

    EXPECT_TRUE(canvas.getMacroController().isMacroSelected(macro.id));
    EXPECT_TRUE(canvas.getVisibleCanvasRect().contains(macroCentre));
}

// An empty graph (the default new patch, before any track or bus exists) shows a hint
// instead of a blank panel; adding a channel hides it again, and removing that channel brings it
// back -- exercised with createBus() (public, and the smallest path to a column) rather than
// simulateAddAudioTrackClick()'s full track/macro/channel-flow machinery.
TEST(MixerPanelComponentTests, EmptyHintShowsWithNoChannelsAndHidesOnceOneExists) {
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();

    auto& mixerPanel = mc.getBottomDock().getMixerPanel();
    mixerPanel.rebuild();

    ASSERT_EQ(mixerPanel.getColumnCount(), 0) << "the default new patch starts with no channels";
    EXPECT_TRUE(mixerPanel.getEmptyHintForTest().isVisible());
    EXPECT_TRUE(mixerPanel.getEmptyHintForTest().getText().isNotEmpty());

    const auto busId = mixerPanel.createBus();
    ASSERT_NE(busId, juce::AudioProcessorGraph::NodeID{});
    mixerPanel.rebuild();

    EXPECT_GT(mixerPanel.getColumnCount(), 0);
    EXPECT_FALSE(mixerPanel.getEmptyHintForTest().isVisible());

    // Undoing createBus()'s ONE recordGraphAndMacroChange step is what actually gets back to zero
    // columns: it also spliced in a Master node (buildChannelChain's own spliceMasterNode, ahead of
    // this new strip), which a `deleteMacroAndMembers` on the bus's own macro would leave behind (the
    // Master is not one of that macro's members). The restore's after-hook rebuilds the mixer itself
    // (MixerPanelUndoUnbindTests.cpp's own precedent), unbinding the freed strip's fader first.
    ASSERT_TRUE(mc.getUndoManager().canUndo());
    ASSERT_TRUE(mc.getUndoManager().undo());

    EXPECT_EQ(mixerPanel.getColumnCount(), 0);
    EXPECT_TRUE(mixerPanel.getEmptyHintForTest().isVisible());
}

// (docs/mixer/panel.md#what-the-mixer-shows): a column's header swatch + top stripe show the linked track's
// colour, and a track colour edit re-tints it live -- through the real doc notification, no manual rebuild().
TEST(MixerPanelComponentTests, ColumnHeaderShowsLinkedTrackColourAndFollowsColourEdits) {
    MainComponent mc(std::make_unique<MockProviderMPCT>());
    mc.setSize(1400, 900);
    mc.getBottomDock().getMixerPanel().setVisible(true); // a hidden mixer defers its rebuilds
    mc.newPatchForTest();
    mc.simulateAddAudioTrackClick();
    mc.simulateAddAudioTrackClick();

    auto& doc = mc.getTimelineDoc();
    ASSERT_EQ(doc.getTracks().size(), 2u);
    const auto idA = doc.getTracks()[0].id;
    const auto idB = doc.getTracks()[1].id;
    doc.setTrackColour(idA, 0xffe0503c);
    doc.setTrackColour(idB, 0xff3cb0e0);

    auto& mixerPanel = mc.getBottomDock().getMixerPanel();
    mixerPanel.rebuild();
    auto* colA = mixerPanel.getStripColumnForTest(0);
    auto* colB = mixerPanel.getStripColumnForTest(1);
    ASSERT_NE(colA, nullptr);
    ASSERT_NE(colB, nullptr);
    EXPECT_EQ(colA->getHeaderForTest().getColour(), juce::Colour(0xffe0503c));
    EXPECT_EQ(colB->getHeaderForTest().getColour(), juce::Colour(0xff3cb0e0));

    // A colour edit in the doc (what the timeline header's picker does) re-tints in place -- same column objects.
    doc.setTrackColour(idB, 0xff11aa11);
    EXPECT_EQ(mixerPanel.getStripColumnForTest(1), colB) << "re-tinted in place, not rebuilt";
    EXPECT_EQ(colB->getHeaderForTest().getColour(), juce::Colour(0xff11aa11));
    EXPECT_EQ(colA->getHeaderForTest().getColour(), juce::Colour(0xffe0503c)) << "the other column is untouched";

    // The painted header carries the stripe in that colour.
    auto& header = colB->getHeaderForTest();
    header.setBounds(0, 0, 140, 28);
    const auto img = header.createComponentSnapshot(header.getLocalBounds(), false);
    ASSERT_GT(img.getWidth(), 0);
    EXPECT_EQ(img.getPixelAt(img.getWidth() / 2, 0), juce::Colour(0xff11aa11));
    EXPECT_NE(img.getPixelAt(img.getWidth() / 2, 6), juce::Colour(0xff11aa11));
}

// The boxed numbers of a mixer strip (Source/UI/Mixer/MixerValueField.h): every number must sit centred INSIDE its own
// field, in every theme, at every column width and in a short column, and the fields must not touch their neighbours.
namespace {

using synth::ui::MixerSectionLayout;
using synth::ui::MixerValueField;

// Declared first so it outlives the columns that point at it.
struct ThemedStrip {
    synth::theme::AppLookAndFeel laf;
    AudioEngine engine;
    AppUndoManager undoManager;
    GraphEditor editor{engine, &undoManager};
    synth::ui::MixerColumnComponent column;

    ThemedStrip() {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        editor.setSize(900, 600);
        const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
        const auto channel = synth::buildBusChannel(graph, layout);
        column.configure(graph, undoManager, editor.getMacros(), editor, engine);
        column.setLookAndFeel(&laf);
        synth::MixerColumn model;
        model.nodeId = channel.strip->nodeID;
        model.name = "Test Strip";
        column.setColumn(model, "");
        column.setSize(140, 600);
    }
    ~ThemedStrip() { column.setLookAndFeel(nullptr); }
};

struct ThemedMaster {
    synth::theme::AppLookAndFeel laf;
    AudioEngine engine;
    AppUndoManager undoManager;
    GraphEditor editor{engine, &undoManager};
    synth::MacroSet macros;
    synth::ui::MixerMasterColumn column;

    ThemedMaster() {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, 44100.0, 512);
        editor.setSize(900, 600);
        auto master = graph.addNode(std::make_unique<MasterModule>());
        column.configure(graph, undoManager, macros, editor, engine);
        column.setLookAndFeel(&laf);
        column.setNodeId(master->nodeID);
        column.setSize(140, 600);
    }
    ~ThemedMaster() { column.setLookAndFeel(nullptr); }
};

// Same-size ink-free copy: the pixels a field paints with `text` that it does not paint with none = the number's ink.
juce::Image paintField(MixerValueField& field) {
    juce::Image image(juce::Image::ARGB, field.getWidth(), field.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    field.paintEntireComponent(g, false);
    return image;
}

juce::Rectangle<int> inkBounds(MixerValueField& field, const juce::String& text) {
    field.setText("");
    const auto blank = paintField(field);
    field.setText(text);
    const auto drawn = paintField(field);
    juce::Rectangle<int> ink;
    for (int y = 0; y < field.getHeight(); ++y)
        for (int x = 0; x < field.getWidth(); ++x)
            if (blank.getPixelAt(x, y) != drawn.getPixelAt(x, y))
                ink = ink.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : ink.getUnion({x, y, 1, 1});
    return ink;
}

struct Case {
    juce::String what;
    MixerValueField* field;
    std::vector<juce::String> texts;
};

// The text rectangle paint() draws into sits wholly inside the box and is centred in it, both ways.
void expectCentredInside(const Case& c, const juce::String& text, const juce::String& where) {
    auto& field = *c.field;
    field.setText(text);
    const auto box = field.getFieldBounds().toFloat();
    const auto textRect = field.getTextBoundsForTest();
    const auto msg = c.what + " \"" + text + "\" " + where;
    EXPECT_TRUE(box.reduced(1.0f).contains(textRect))
        << msg << " text " << textRect.toString() << " in " << box.toString();
    EXPECT_NEAR(textRect.getCentreX(), box.getCentreX(), 1.0f) << msg;
    EXPECT_NEAR(textRect.getCentreY(), box.getCentreY(), 1.0f) << msg;
}

std::vector<Case> casesOfStrip(synth::ui::MixerColumnComponent& column) {
    return {{"pan", &column.getPanValueTextForTest(), {"L 100", "R 100", "C", "R 60"}},
            {"level", &column.getFaderForTest().getLevelFieldForTest(), {"-60.0", "+6.0", "-inf", "+12.0"}},
            {"peak", &column.getMeterReadoutForTest(), {"-60.0", "+12.0", "-inf"}}};
}

std::vector<Case> casesOfMaster(synth::ui::MixerMasterColumn& column) {
    return {{"master level", &column.getFaderForTest().getLevelFieldForTest(), {"-60.0", "+6.0", "-inf", "+12.0"}},
            {"master peak", &column.getMeterReadoutForTest(), {"-60.0", "+12.0", "-inf"}}};
}

} // namespace

// Alignment, the product owner's condition: in all four themes, at the strip's real width and at others, in a tall and
// a short column, every number is inside its own field and centred in it.
TEST(MixerValueFieldTest, EveryNumberSitsCentredInsideItsFieldInEveryThemeWidthAndHeight) {
    const int widths[] = {140, 120, 200};
    const int heights[] = {600, 346, 260, 150, 90};
    for (const auto& theme : synth::theme::builtInThemes()) {
        ThemedStrip strip;
        ThemedMaster master;
        strip.laf.applyTheme(theme);
        master.laf.applyTheme(theme);
        for (const int width : widths)
            for (const int height : heights) {
                strip.column.setSize(width, height);
                master.column.setSize(width, height);
                const auto where = "in " + theme.id + " at " + juce::String(width) + "x" + juce::String(height);
                auto cases = casesOfStrip(strip.column);
                for (auto& c : casesOfMaster(master.column))
                    cases.push_back(c);
                for (const auto& c : cases) {
                    if (!c.field->isVisible() || c.field->getBounds().isEmpty())
                        continue; // a row too short for its field hides it (see the pan test below)
                    for (const auto& text : c.texts)
                        expectCentredInside(c, text, where);
                }
            }
    }
}

// What is actually painted, not only what is measured: the number's ink stays inside the border line, centred in the
// box.
TEST(MixerValueFieldTest, PaintedInkStaysInsideTheBorderAndCentredInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        ThemedStrip strip;
        ThemedMaster master;
        strip.laf.applyTheme(theme);
        master.laf.applyTheme(theme);
        auto cases = casesOfStrip(strip.column);
        for (auto& c : casesOfMaster(master.column))
            cases.push_back(c);
        for (const auto& c : cases)
            for (const auto& text : c.texts) {
                const auto ink = inkBounds(*c.field, text);
                const auto box = c.field->getFieldBounds();
                const auto msg = c.what + " \"" + text + "\" in " + theme.id;
                ASSERT_FALSE(ink.isEmpty()) << msg << " painted nothing";
                EXPECT_TRUE(box.reduced(1).contains(ink))
                    << msg << " ink " << ink.toString() << " box " << box.toString();
                EXPECT_NEAR(ink.toFloat().getCentreX(), box.toFloat().getCentreX(), 1.5f) << msg;
                EXPECT_NEAR(ink.toFloat().getCentreY(), box.toFloat().getCentreY(), 2.0f) << msg;
            }
    }
}

TEST(MixerValueFieldTest, PanGroupIsOneCentredBlockThatKeepsOffItsNeighbours) {
    ThemedStrip strip;
    auto& column = strip.column;
    const auto geometry = MixerSectionLayout{}.resolve(column.getHeight());
    const auto inner = column.getLocalBounds().reduced(MixerSectionLayout::kColumnInset);
    const auto row = juce::Rectangle<int>(inner.getX(), geometry.panTop, inner.getWidth(), geometry.panHeight);
    const auto knob = column.getPanSliderForTest().getBounds();
    const auto field = column.getPanValueTextForTest().getBounds();

    EXPECT_EQ(geometry.panHeight, MixerSectionLayout::kPanHeight);
    EXPECT_EQ(knob.getWidth(), MixerSectionLayout::kPanKnobSize);
    EXPECT_EQ(field.getWidth(), MixerSectionLayout::kPanFieldWidth);
    EXPECT_EQ(field.getHeight(), MixerSectionLayout::kPanFieldHeight);
    EXPECT_EQ(field.getX() - knob.getRight(), MixerSectionLayout::kPanGroupGap);
    EXPECT_FALSE(knob.intersects(field));
    EXPECT_TRUE(row.contains(knob));
    EXPECT_TRUE(row.contains(field));
    const auto group = knob.getUnion(field);
    EXPECT_NEAR(group.getCentreX(), row.getCentreX(), 1.0f) << "the group is centred in the row";
    EXPECT_EQ(knob.getCentreY(), row.getCentreY());
    EXPECT_EQ(field.getCentreY(), row.getCentreY()) << "knob and field share one vertical centre";
    EXPECT_FALSE(group.intersects(column.getMuteButtonForTest().getBounds()));
}

// A short column shrinks the pan row: the group scales down (never overlapping) and steps aside when the row is gone.
TEST(MixerValueFieldTest, PanGroupScalesDownInAShortColumnAndHidesWithTheRow) {
    ThemedStrip strip;
    auto& column = strip.column;
    bool sawShrunk = false;
    bool sawHidden = false;
    for (int height = 346; height >= 60; height -= 2) {
        column.setSize(140, height);
        const auto geometry = MixerSectionLayout{}.resolve(height);
        const auto row = juce::Rectangle<int>(2, geometry.panTop, 136, geometry.panHeight);
        const auto knob = column.getPanSliderForTest().getBounds();
        const auto field = column.getPanValueTextForTest().getBounds();
        if (column.getPanSliderForTest().isVisible()) {
            EXPECT_TRUE(row.contains(knob)) << "height " << height;
            EXPECT_TRUE(row.contains(field)) << "height " << height;
            EXPECT_FALSE(knob.intersects(field)) << "height " << height;
            EXPECT_LE(field.getHeight(), MixerSectionLayout::kPanFieldHeight);
            EXPECT_LE(knob.getHeight(), MixerSectionLayout::kPanKnobSize);
            EXPECT_TRUE(column.getPanValueTextForTest().isVisible());
            sawShrunk = sawShrunk || geometry.panHeight < MixerSectionLayout::kPanHeight;
        } else {
            sawHidden = true;
            EXPECT_FALSE(column.getPanValueTextForTest().isVisible()) << "no field without its knob";
            EXPECT_TRUE(knob.isEmpty() && field.isEmpty());
        }
    }
    EXPECT_TRUE(sawShrunk) << "some column height scales the group down";
    EXPECT_TRUE(sawHidden) << "some column height hides it";
}

// One readout line above the fader and meter: the level field centred over the slider, the peak field exactly over the
// meter, inside the strip and clear of the knob, the mute row, the slider and each other.
TEST(MixerValueFieldTest, ReadoutLineFieldsSitOverTheFaderAndMeterAndKeepClear) {
    ThemedStrip strip;
    auto& column = strip.column;
    const auto geometry = MixerSectionLayout{}.resolve(column.getHeight());
    auto& fader = column.getFaderForTest();
    const auto& slider = fader.getSlider();
    const auto level = column.getLocalArea(&fader, fader.getLevelFieldForTest().getBounds());
    const auto peak = column.getMeterReadoutForTest().getBounds();
    const auto meter = column.getMeterForTest().getBounds();
    const auto sliderBox = column.getLocalArea(&fader, slider.getBounds());
    const auto inner = column.getLocalBounds().reduced(MixerSectionLayout::kColumnInset);

    EXPECT_EQ(geometry.faderTop, geometry.readoutTop + MixerSectionLayout::kMeterReadoutHeight);
    EXPECT_EQ(level.getWidth(), MixerSectionLayout::kLevelFieldWidth);
    EXPECT_EQ(level.getHeight(), MixerSectionLayout::kReadoutFieldHeight);
    EXPECT_EQ(level.getY(), geometry.readoutTop + MixerSectionLayout::kValueFieldTopGap);
    EXPECT_NEAR(level.getCentreX(), sliderBox.getCentreX(), 1.0f) << "level centred over the slider's width";
    EXPECT_LE(level.getBottom(), sliderBox.getY());
    EXPECT_EQ(sliderBox.getY(), geometry.faderTop);

    EXPECT_EQ(peak.getX(), meter.getX()) << "the peak field is exactly the meter's width";
    EXPECT_EQ(peak.getWidth(), meter.getWidth());
    EXPECT_EQ(peak.getWidth(), MixerSectionLayout::kMeterWidth);
    EXPECT_EQ(peak.getY(), level.getY());
    EXPECT_LE(peak.getBottom(), meter.getY());

    EXPECT_FALSE(level.intersects(peak));
    for (const auto& r : {level, peak}) {
        EXPECT_TRUE(inner.contains(r));
        EXPECT_FALSE(r.intersects(column.getPanSliderForTest().getBounds()));
        EXPECT_FALSE(r.intersects(column.getPanValueTextForTest().getBounds()));
        EXPECT_FALSE(r.intersects(column.getMuteButtonForTest().getBounds()));
        EXPECT_FALSE(r.intersects(column.getSoloButtonForTest().getBounds()));
        EXPECT_FALSE(r.intersects(sliderBox));
        EXPECT_FALSE(r.intersects(meter));
    }
    EXPECT_FALSE(sliderBox.intersects(meter));
}

TEST(MixerValueFieldTest, MasterColumnHasTheSameReadoutLineAsAStrip) {
    ThemedStrip strip;
    ThemedMaster master;
    auto& fader = master.column.getFaderForTest();
    const auto level = master.column.getLocalArea(&fader, fader.getLevelFieldForTest().getBounds());
    const auto peak = master.column.getMeterReadoutForTest().getBounds();
    const auto meter = master.column.getMeterForTest().getBounds();
    const auto sliderBox = master.column.getLocalArea(&fader, fader.getSlider().getBounds());

    EXPECT_EQ(level.getWidth(), MixerSectionLayout::kLevelFieldWidth);
    EXPECT_NEAR(level.getCentreX(), sliderBox.getCentreX(), 1.0f);
    EXPECT_EQ(peak.getX(), meter.getX());
    EXPECT_EQ(peak.getWidth(), meter.getWidth());
    EXPECT_EQ(peak.getY(), level.getY());
    EXPECT_FALSE(level.intersects(peak));
    EXPECT_LE(level.getBottom(), sliderBox.getY());
    EXPECT_LE(peak.getBottom(), meter.getY());
    EXPECT_EQ(fader.getSlider().getY() + fader.getY(),
              strip.column.getFaderForTest().getSlider().getY() + strip.column.getFaderForTest().getY())
        << "Master's fader starts on the same line as a strip's";
}

// A selected strip paints the focus ring on its edge: in every theme, plain and clipped, the peak field keeps at least
// one clear pixel column off it.
template <typename Column>
void expectPeakClearOfRing(Column& column, const juce::String& where) {
    const auto snapshot = [&] {
        return column.createComponentSnapshot(column.getLocalBounds(), false, 1.0f, juce::SoftwareImageType());
    };
    const auto peak = column.getMeterReadoutForTest().getBounds();
    const int y = peak.getCentreY();
    column.setKeyboardFocused(false);
    const auto plain = snapshot();
    column.setKeyboardFocused(true);
    const auto ringed = snapshot();
    int ringLeft = column.getWidth();
    for (int x = column.getWidth() - 1; x >= column.getWidth() / 2; --x)
        if (plain.getPixelAt(x, y) != ringed.getPixelAt(x, y))
            ringLeft = x;
    ASSERT_LT(ringLeft, column.getWidth()) << "no ring painted " << where;
    EXPECT_GE(ringLeft - peak.getRight(), 1) << "peak field touches the ring " << where;
}

TEST(MixerValueFieldTest, PeakFieldKeepsClearOfTheSelectedStripsRingInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        ThemedStrip strip;
        ThemedMaster master;
        strip.laf.applyTheme(theme);
        master.laf.applyTheme(theme);
        strip.column.setTrackSelected(true);
        for (const bool clipped : {false, true}) {
            if (clipped) {
                strip.column.getMeterReadoutForTest().updatePeak(4.1f);
                master.column.getMeterReadoutForTest().updatePeak(4.1f);
                synth::ui::FadeAmount::stepAllForTest(1.0f);
            }
            const auto state = theme.id + (clipped ? " clipped" : " plain");
            expectPeakClearOfRing(strip.column, "on a strip in " + state);
            expectPeakClearOfRing(master.column, "on Master in " + state);
        }
    }
}

// The fader's field is the slider's level without a unit; the unit rides in the accessible value.
TEST(MixerValueFieldTest, LevelFieldPaintsNoUnitAndCarriesDbToScreenReaders) {
    ThemedStrip strip;
    auto& level = strip.column.getFaderForTest().getLevelFieldForTest();
    EXPECT_EQ(level.getText(), "+0.0");
    strip.column.getFaderForTest().getSlider().setValue(-3.5, juce::sendNotificationSync);
    synth::test::flushMessageQueue();
    EXPECT_EQ(level.getText(), "-3.5");
    EXPECT_FALSE(level.getText().containsIgnoreCase("db"));
}

// The peak field paints no unit, its tooltip and accessible value carry dB, and its box fades to the clip colour and
// back instead of popping.
TEST(MixerValueFieldTest, PeakFieldFadesToTheClipColourAndBack) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    ThemedStrip strip;
    auto& peak = strip.column.getMeterReadoutForTest();
    EXPECT_FLOAT_EQ(peak.getClipAmountForTest(), 0.0f);

    peak.updatePeak(4.1f);
    EXPECT_EQ(peak.getText(), "+4.1");
    EXPECT_LT(peak.getClipAmountForTest(), 1.0f) << "it starts to fade in, no pop";
    synth::ui::FadeAmount::stepAllForTest(0.4f);
    const float partway = peak.getClipAmountForTest();
    EXPECT_GT(partway, 0.0f);
    EXPECT_LT(partway, 1.0f);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(peak.getClipAmountForTest(), 1.0f);
    peak.updatePeak(-30.0f);
    EXPECT_FLOAT_EQ(peak.getClipAmountForTest(), 1.0f) << "clip stays until reset";

    const auto fillPixel = [&] { return paintField(peak).getPixelAt(2, peak.getHeight() / 2); };
    const auto clippedPixel = fillPixel();
    peak.reset();
    EXPECT_TRUE(peak.isFadingForTest()) << "it fades out, no pop";
    synth::ui::FadeAmount::stepAllForTest(0.5f);
    EXPECT_GT(peak.getClipAmountForTest(), 0.0f);
    EXPECT_LT(peak.getClipAmountForTest(), 1.0f);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(peak.getClipAmountForTest(), 0.0f);
    EXPECT_NE(clippedPixel, fillPixel()) << "the clipped box is filled differently from the plain one";
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

// ---- Lit mixer chips (bug kinds painted-ignores-own-shape, focus-ring-box) ----
//
// A lit captioned chip (Inserts, Sends, EQ) is one box with and without focus: a click gives it focus and the ring
// stands off the tile, which has permanent room for it. The other inline chips are in
// Tests/UI/Mixer/MixerPanelComponentTests.cpp.

TEST(MixerChipSweepTest, ALitMixerChipFillsTheSameBoxFocusedAndUnfocused) {
    using namespace chipsweep;
    const AnimationsOff animationsOff;
    int checked = 0;
    forEveryThemeAndDepth(
        [&](const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf, const std::string& label) {
            SCOPED_TRACE(label);
            synth::ui::MixerPanelToolbar toolbar;
            toolbar.setLookAndFeel(&lf);
            toolbar.setSize(700, synth::ui::MixerPanelToolbar::kHeight);
            toolbar.resized();
            Window window(toolbar);
            for (const auto section :
                 {synth::ui::MixerSection::Inserts, synth::ui::MixerSection::Sends, synth::ui::MixerSection::Eq}) {
                auto* chip = dynamic_cast<synth::ui::ToolbarButton*>(&toolbar.getSectionToggle(section));
                ASSERT_NE(chip, nullptr);
                ASSERT_TRUE(chip->getButtonText().isNotEmpty() && chip->isVisible());
                SCOPED_TRACE(chip->getButtonText().toStdString());
                checked += expectLitChipWhole(toolbar, *chip, theme, window, true);
            }
            toolbar.setLookAndFeel(nullptr);
        });
    EXPECT_GT(checked, 40);
}

// ---- The other inline chips ----
// Every ToolbarButton in an Inline, InlineCompact or InlineStrip layout stands in a button with permanent room for its
// focus ring, so a lit chip's fill is the same box focused after a click, focused by key and unfocused. A new call site
// that sets an inline layout fails the scan by name until it is added here with its sweep.

using chipsweep::AnimationsOff;
using chipsweep::expectLitChipWhole;
using chipsweep::forEveryThemeAndDepth;
using chipsweep::Window;
using synth::ui::ToolbarButton;
using synth::ui::ToolbarButtonLayout;

TEST(MixerChipSweepTest, EveryInlineLayoutHasRingRoomAroundItsChipCaptionedOrNot) {
    const AnimationsOff animationsOff;
    int measured = 0;
    forEveryThemeAndDepth(
        [&](const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf, const std::string& label) {
            SCOPED_TRACE(label);
            for (const auto layout :
                 {ToolbarButtonLayout::Inline, ToolbarButtonLayout::InlineCompact, ToolbarButtonLayout::InlineStrip})
                for (const bool captioned : {true, false}) {
                    const auto spec = synth::ui::toolbarChipSpec(layout);
                    SCOPED_TRACE("layout " + std::to_string((int)layout) + (captioned ? " captioned" : " icon only"));
                    juce::Component root;
                    root.setLookAndFeel(&lf);
                    auto* chip = new ToolbarButton("chip");
                    root.addAndMakeVisible(chip);
                    chip->setLayout(layout);
                    chip->setIcon(synth::theme::Icon::ToolbarSnap, synth::ui::ToolbarGroup::Edit);
                    chip->setClickingTogglesState(false);
                    chip->setWantsKeyboardFocus(true);
                    if (captioned)
                        chip->setButtonText("Snap");
                    // The least that fits: the chip and its room, and no more.
                    const int height = (int)spec.chipHeight + synth::ui::kChipRingPad;
                    root.setSize(chip->getPreferredWidth(), height);
                    chip->setBounds(root.getLocalBounds());
                    Window window(root);
                    measured += expectLitChipWhole(root, *chip, theme, window, true);
                    root.setLookAndFeel(nullptr);
                    delete chip;
                }
        });
    EXPECT_GT(measured, 100);
}

TEST(MixerChipSweepTest, TheTimelineTransportRowChipsAreAsTallAsTheirChipAndRingRoom) {
    const AnimationsOff animationsOff;
    int measured = 0;
    forEveryThemeAndDepth(
        [&](const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf, const std::string& label) {
            SCOPED_TRACE(label);
            synth::ui::TimelinePanelComponent panel;
            panel.setLookAndFeel(&lf);
            panel.setSize(1400, 600);
            panel.resized();
            Window window(panel);
            struct Site {
                const char* name;
                ToolbarButton* button;
                bool clickable; // a click on Snap only flips the view; Add Track and Sizing do something
            };
            for (const auto& site :
                 {Site{"Add Track", &panel.getAddTrackButton(), false},
                  Site{"Snap", &panel.getSnapToggleButton(), true}, Site{"Sizing", &panel.getClipSizingButton(), false},
                  Site{"Tempo", &panel.getTempoLane().toggleButton(), false}}) {
                SCOPED_TRACE(site.name);
                ASSERT_TRUE(site.button->isVisible()); // not isShowing: headless Linux has no native window
                // A neutral chip draws its ring inside itself, so it needs no room around it.
                if (!site.button->isNeutral())
                    EXPECT_GE(site.button->getHeight(),
                              (int)synth::ui::toolbarChipSpec(ToolbarButtonLayout::Inline).chipHeight +
                                  synth::ui::kChipRingPad);
                measured += expectLitChipWhole(panel, *site.button, theme, window, site.clickable);
            }
            panel.setLookAndFeel(nullptr);
        });
    EXPECT_GT(measured, 40);
}

TEST(MixerChipSweepTest, TheDockStripChipsHaveRingRoomInTheRowBelowTheResizeHandle) {
    const AnimationsOff animationsOff;
    int measured = 0;
    forEveryThemeAndDepth([&](const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf,
                              const std::string& label) {
        SCOPED_TRACE(label);
        synth::ui::CanvasToolbar toolbar;
        toolbar.setLookAndFeel(&lf);
        ASSERT_TRUE(toolbar.setInStrip(true));
        const int row = synth::ui::BottomDockComponent::kTabStripHeight - synth::ui::PanelResizeHandle::kHeight;
        toolbar.setSize(synth::ui::CanvasToolbar::stripWidth(), row);
        toolbar.resized();
        Window window(toolbar);
        for (int slot = 0; slot < synth::ui::CanvasToolbar::NumSlots; ++slot) {
            auto& chip = toolbar.buttonAt((synth::ui::CanvasToolbar::Slot)slot);
            SCOPED_TRACE(chip.getName());
            if (!chip.isVisible())
                continue;
            EXPECT_GE(chip.getHeight(), (int)synth::ui::toolbarChipSpec(ToolbarButtonLayout::InlineStrip).chipHeight +
                                            synth::ui::kChipRingPad);
            measured += expectLitChipWhole(toolbar, chip, theme, window, false);
        }
        toolbar.setLookAndFeel(nullptr);
    });
    EXPECT_GT(measured, 40);
}

TEST(MixerChipSweepTest, TheAudioEditorsSelectionStripHasRingRoomAroundEveryButton) {
    const AnimationsOff animationsOff;
    int measured = 0;
    forEveryThemeAndDepth(
        [&](const synth::theme::Theme& theme, synth::theme::AppLookAndFeel& lf, const std::string& label) {
            SCOPED_TRACE(label);
            using synth::ui::AudioClipEditorStrip;
            const auto action = [](const char* id, const char* text) {
                return AudioClipEditorStrip::Action{
                    id,   text, synth::theme::Icon::ToolSplit, [] { return juce::String("Cuts"); }, [] { return true; },
                    [] {}};
            };
            juce::Component root;
            root.setLookAndFeel(&lf);
            root.setSize(600, 200);
            AudioClipEditorStrip strip({action("first", "Delete"), action("last", "Split at edges")});
            root.addAndMakeVisible(strip);
            for (const int room : {600, 90}) { // captioned, then icons only
                SCOPED_TRACE(room);
                strip.showAt({0, 0, room, 100}, {0, 0, room, 200});
                Window window(root);
                for (const char* id : {"first", "last"}) {
                    auto* button = strip.buttonFor(id);
                    EXPECT_GE(button->getHeight(),
                              (int)synth::ui::toolbarChipSpec(ToolbarButtonLayout::InlineStrip).chipHeight +
                                  synth::ui::kChipRingPad);
                    measured += expectLitChipWhole(root, *button, theme, window, false);
                }
            }
            root.setLookAndFeel(nullptr);
        });
    EXPECT_GT(measured, 40);
}

// Every file that sets an inline layout is one swept above (or the mixer bar's test). A new one fails by name.
TEST(MixerChipSweepTest, EveryCallSiteThatSetsAnInlineLayoutIsSwept) {
    const std::regex inlineLayout(R"(setLayout\(\s*(synth::ui::)?ToolbarButtonLayout::Inline)");
    const std::map<std::string, std::string> swept = {
        {"Source/UI/Chrome/CanvasToolbar/CanvasToolbar.cpp", "the dock strip chips (InlineStrip, icon only)"},
        {"Source/UI/Chrome/ToolbarButton/SnapModeButton.cpp", "the Snap mode picker: pitch grid, mod curve window"},
        {"Source/UI/ModuleViews/ModCurve/ModCurveWindow.cpp", "the mod curve window's Snap"},
        {"Source/UI/ModuleViews/ShapeEditor/PitchGridRows.cpp", "the pitch grid's Snap"},
        {"Source/UI/Mixer/MixerPanelComponent/MixerPanelToolbar.cpp", "the mixer bar (MixerChipSweepTest)"},
        {"Source/UI/Timeline/AudioClipEditor/AudioClipEditorStrip.cpp", "the audio clip editor's selection strip"},
        {"Source/UI/Timeline/ClipSizingButton.cpp", "the timeline's Sizing"},
        // Neutral chips and cells draw their ring inside themselves: PaintedBounds.h measures them on their bars
        // (TimelineBarPaintTest, EditToolStripPaintTest, MixerTopBarRingTest).
        {"Source/UI/Layout/DetachablePanelHost/DockBackButton.h", "a detached window's Dock back (neutral)"},
        {"Source/UI/Layout/SidePane/SidePaneToggleButton.cpp", "the side pane button (neutral)"},
        {"Source/UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.cpp", "the Draw tool's cell (neutral)"},
        {"Source/UI/Timeline/EditToolStrip.cpp", "the edit tools' cells (neutral)"},
        {"Source/UI/Timeline/FollowPlayheadButton.h", "Follow (neutral)"},
        {"Source/UI/Timeline/TimelineTransportBar.cpp", "the transport buttons (neutral)"},
        {"Source/UI/Timeline/TimelinePanelComponent/TimelinePanelLayout.cpp", "the timeline's Add Track and Snap"},
        {"Source/UI/Timeline/TempoLane/TempoLane.cpp", "the timeline's Tempo button, on the Add row"},
    };
    for (const auto& [file, text] : synth::test::source_scan::sourceTexts())
        if (std::regex_search(text, inlineLayout))
            EXPECT_TRUE(swept.count(file) > 0)
                << file
                << " sets an inline ToolbarButton layout: give its chip room for the focus ring "
                   "(kChipRingPad) and add a sweep here";
}
