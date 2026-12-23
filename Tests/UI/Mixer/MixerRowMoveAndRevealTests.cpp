// MixerRowMoveAndRevealTests.cpp (docs/mixer/row-motion.md, docs/mixer/edit-on-canvas.md): the keyboard move of a
// focused insert or send row (Alt+Up / Alt+Down, the rebindable "mixerMoveRowUp" / "mixerMoveRowDown") and the
// "Show on canvas" button on insert rows and menu item on send rows, on a real off-screen MainComponent.
#include "../../TestSettingsHelpers.h"
#include "../../TestWait.h"
#include "AI/AIProvider.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "MixerNativeHost.h"
#include "MixerZonesTestRig.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CardRemovalAnimation.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerHeader/MixerColourDot.h"
#include "UI/Mixer/MixerInsertList/MixerInsertList.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerSendList.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::MixerRowKind;
using synth::ui::MixerRowRef;
using NodeID = juce::AudioProcessorGraph::NodeID;

class MockProviderMRMT : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "MockMRMT"; }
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

juce::KeyPress key(int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }
juce::KeyPress altDown() { return key(juce::KeyPress::downKey, juce::ModifierKeys::altModifier); }
juce::KeyPress altUp() { return key(juce::KeyPress::upKey, juce::ModifierKeys::altModifier); }

using synth::test::mixer::NativeHost;

/** Two tracks, two buses, and two sends on the first track (slot 0 -> busA, slot 1 -> busB). */
struct MoveRig {
    synth::test::PersistedKeysGuard guard{{"bottomDockVisible", "bottomDockActiveTab", "bottomDockTabOrder",
                                           "mixerSectionInsertsHidden", "mixerSectionSendsHidden",
                                           "mixerSectionEqHidden"}};
    MainComponent mc{std::make_unique<MockProviderMRMT>()};
    NodeID busA, busB;

    MoveRig() {
        mc.setSize(1400, 900);
        mc.getBottomDock().getMixerPanel().setVisible(true);
        mc.getAudioEngine().suspendDeviceCallback();
        mc.newPatchForTest();
        mc.simulateAddAudioTrackClick();
        mc.simulateAddAudioTrackClick();
        busA = panel().createBus();
        busB = panel().createBus();
        panel().rebuild();
        panel().getStripColumnForTest(0)->getSendList().addSendTo(busA);
        panel().getStripColumnForTest(0)->getSendList().addSendTo(busB);
        panel().rebuild();
        for (const auto section :
             {synth::ui::MixerSection::Inserts, synth::ui::MixerSection::Sends, synth::ui::MixerSection::Eq})
            panel().getSectionLayout().setHidden(section, false);
        panel().setSize(1400, 700);
        panel().resized();
    }

    synth::ui::MixerPanelComponent& panel() { return mc.getBottomDock().getMixerPanel(); }
    synth::ui::MixerColumnComponent& column() { return *panel().getStripColumnForTest(0); }
    juce::AudioProcessorGraph& graph() { return mc.getAudioEngine().getGraph(); }

    void enterRows() {
        ASSERT_TRUE(panel().keyPressed(key(juce::KeyPress::rightKey)));
        ASSERT_TRUE(panel().keyPressed(key(juce::KeyPress::downKey)));
    }

    int insertRows() { return column().getInsertList().getRowCount(); }

    void stepToFirstSend() {
        for (int i = 0; i < insertRows(); ++i)
            panel().keyPressed(key(juce::KeyPress::downKey));
        ASSERT_EQ(panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Send, 0}));
    }

    juce::String insertUuid(int row) { return column().getInsertList().getRowUuid(row); }

    synth::ui::MixerInsertList& inserts() { return column().getInsertList(); }
    synth::ui::MixerSendList& sends() { return column().getSendList(); }
    juce::Point<int> insertPoint(int row) { return inserts().getRowBounds(row).withTrimmedRight(56).getCentre(); }
    // The default chain comes with bypassed modules; a test about an active row turns them on.
    void unbypassAll() {
        for (int row = 0; row < inserts().getRowCount(); ++row)
            if (auto* bypass = inserts().getBypassButtonForTest(row); bypass != nullptr && bypass->getToggleState()) {
                inserts().toggleBypassForRow(row);
                panel().rebuild();
            }
    }
    // Room for every section, so a press on a send row lands on it.
    void showOn(NativeHost& host) {
        host.setSize(1400, 780);
        panel().setBounds(0, 0, 1400, 700);
        host.canvas.setBounds(0, 710, 1400, 60);
    }
    juce::Point<int> sendNamePoint(int row) {
        const auto bounds = sends().getRowBounds(row);
        return {bounds.getX() + 10, bounds.getCentreY()};
    }
};

using synth::test::mixer::click;
constexpr auto kRight = synth::testmode::Button::right;
constexpr int kRemoveItem = 3; // the module row menu's "Remove"

struct MenuCapture {
    std::function<void(int)> pick;
    std::function<void()> whileOpen;
    int opened = 0;
    MenuCapture() {
        synth::ui::MixerInsertList::menuHookForTest() = [this](juce::PopupMenu&, std::function<void(int)> done) {
            ++opened;
            pick = std::move(done);
            if (whileOpen)
                whileOpen();
        };
    }
    ~MenuCapture() { synth::ui::MixerInsertList::menuHookForTest() = nullptr; }
};

juce::CallOutBox* openCallOut() {
    auto& desktop = juce::Desktop::getInstance();
    for (int i = desktop.getNumComponents(); --i >= 0;)
        if (auto* box = dynamic_cast<juce::CallOutBox*>(desktop.getComponent(i)))
            return box;
    return nullptr;
}

bool colourDotHasKeys() {
    return dynamic_cast<synth::ui::MixerColourDot*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
}

#define SKIP_WITHOUT_WINDOWS()                                                                                         \
    if (synth::test::mixer::nativeWindowsUnavailable())                                                                \
    GTEST_SKIP() << "no native windows here"

/** No insert or send row of any column has its icons out, bar the row under the pointer. */
void expectNoRowRevealed(synth::ui::MixerPanelComponent& panel) {
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    const auto check = [](auto& list, const juce::String& where) {
        const auto pointer = synth::ui::pointerIn(list);
        for (int row = 0; row < list.getRowCount(); ++row)
            if (!(list.reallyContains(pointer, true) && list.getRowBounds(row).contains(pointer))) {
                EXPECT_EQ(list.getRowRevealForTest(row), 0.0f) << where << " row " << row;
            }
    };
    for (int i = 0; auto* column = panel.getStripColumnForTest(i); ++i) {
        check(column->getInsertList(), "strip " + juce::String(i) + " insert");
        check(column->getSendList(), "strip " + juce::String(i) + " send");
    }
    if (auto* master = panel.getMasterColumnForTest())
        check(master->getInsertList(), "master insert");
}

} // namespace

TEST(MixerRowMoveTest, AltDownMovesTheFocusedInsertDownAndTheFocusFollowsIt) {
    MoveRig rig;
    rig.enterRows();
    ASSERT_GE(rig.insertRows(), 3) << "two default inserts and the + Insert row at least";
    const auto first = rig.insertUuid(0);
    const auto second = rig.insertUuid(1);
    ASSERT_FALSE(first.isEmpty());

    EXPECT_TRUE(rig.panel().keyPressed(altDown()));
    EXPECT_EQ(rig.insertUuid(0), second);
    EXPECT_EQ(rig.insertUuid(1), first);
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 1}));

    EXPECT_TRUE(rig.panel().keyPressed(altUp()));
    EXPECT_EQ(rig.insertUuid(0), first) << "and back";
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 0}));
}

TEST(MixerRowMoveTest, AMoveThatCannotHappenIsSwallowedAndChangesNothing) {
    MoveRig rig;
    rig.enterRows();
    const auto first = rig.insertUuid(0);
    EXPECT_TRUE(rig.panel().keyPressed(altUp())) << "consumed, so it never walks columns or reaches the window";
    EXPECT_EQ(rig.insertUuid(0), first);
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 0}));
}

TEST(MixerRowMoveTest, TheAddRowIsReachableByDownFromTheLastInsertAndIsNotMovable) {
    MoveRig rig;
    rig.enterRows();
    const int addRow = rig.column().getInsertList().getAddRowIndex();
    ASSERT_GE(addRow, 1);
    for (int i = 0; i < addRow; ++i)
        rig.panel().keyPressed(key(juce::KeyPress::downKey));
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, addRow}));
    EXPECT_TRUE(rig.panel().keyPressed(altUp()));
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, addRow}));
}

// A sound source (an instrument at the head of the chain, nothing feeding it) stays first: it cannot move, and no row
// moves above it.
TEST(MixerRowMoveTest, AnInstrumentRowAtTheHeadOfTheChainCannotMoveAndNothingMovesAboveIt) {
    MoveRig rig;
    rig.mc.simulateAddInstrumentTrackClick(synth::ui::TimelinePanelComponent::kAddInstrumentOscillatorMenuId);
    rig.panel().rebuild();
    auto& list = rig.panel().getStripColumnForTest(2)->getInsertList();
    ASSERT_GE(list.getAddRowIndex(), 2) << "the instrument and at least one more module";
    std::vector<juce::String> order;
    for (int row = 0; row < list.getAddRowIndex(); ++row)
        order.push_back(list.getRowUuid(row));

    EXPECT_FALSE(list.canMoveRowForTest(0, 1)) << "the sound source does not move down";
    EXPECT_FALSE(list.canMoveRowForTest(1, -1)) << "nothing moves above the sound source";
    EXPECT_FALSE(list.moveRowTo(0, 1));
    EXPECT_FALSE(list.moveRowTo(1, 0));
    for (int row = 0; row < list.getAddRowIndex(); ++row)
        EXPECT_EQ(list.getRowUuid(row), order[(size_t)row]);
}

TEST(MixerRowMoveTest, AltDownMovesTheFocusedSendAndTheFocusFollowsIt) {
    MoveRig rig;
    rig.enterRows();
    rig.stepToFirstSend();
    const auto stripId = rig.column().getNodeId();
    ASSERT_EQ(synth::findSendTarget(rig.graph(), stripId, 0), rig.busA);

    EXPECT_TRUE(rig.panel().keyPressed(altDown()));
    EXPECT_EQ(synth::findSendTarget(rig.graph(), stripId, 0), rig.busB);
    EXPECT_EQ(synth::findSendTarget(rig.graph(), stripId, 1), rig.busA);
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Send, 1}));

    EXPECT_TRUE(rig.panel().keyPressed(altDown())) << "already last: swallowed";
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Send, 1}));
    EXPECT_EQ(synth::findSendTarget(rig.graph(), stripId, 1), rig.busA);
}

TEST(MixerRowMoveTest, TheMoveKeysAreRebindable) {
    MoveRig rig;
    ShortcutManager shortcuts;
    rig.panel().setShortcutManager(&shortcuts);
    rig.enterRows();
    const auto first = rig.insertUuid(0);
    shortcuts.setBinding("mixerMoveRowDown", juce::KeyPress('q', juce::ModifierKeys(), 0));
    rig.panel().keyPressed(altDown());
    EXPECT_EQ(rig.insertUuid(0), first) << "Alt+Down no longer moves";
    rig.panel().keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys(), 0)); // it only stepped a row
    rig.panel().keyPressed(juce::KeyPress('q', juce::ModifierKeys(), 0));
    EXPECT_NE(rig.insertUuid(0), first);
    rig.panel().setShortcutManager(nullptr);
}

// ---- Show on canvas ----

TEST(MixerRowRevealTest, TheInsertRowsButtonSelectsThatModuleNotTheChannelMacro) {
    MoveRig rig;
    auto& inserts = rig.column().getInsertList();
    const auto uuid = inserts.getRowUuid(0);
    ASSERT_FALSE(uuid.isEmpty());
    auto* button = inserts.getShowButtonForTest(0);
    ASSERT_NE(button, nullptr);
    button->onClick();

    auto& editor = rig.mc.getGraphEditor();
    const auto selected = editor.getSelectedNodes();
    ASSERT_EQ(selected.size(), 1u);
    auto* node = rig.graph().getNodeForId(selected.front());
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(node->properties["uuid"].toString(), uuid) << "the module itself";
    for (const auto& macro : editor.getMacros().getAll())
        EXPECT_FALSE(editor.getMacroController().isMacroSelected(macro.id));
}

TEST(MixerRowRevealTest, ItCentresTheModulesCardInTheCanvasView) {
    MoveRig rig;
    auto& editor = rig.mc.getGraphEditor();
    editor.setSize(1000, 700);
    const auto uuid = rig.column().getInsertList().getRowUuid(0);
    rig.panel().revealModuleOnCanvas(uuid);
    const auto selected = editor.getSelectedNodes();
    ASSERT_EQ(selected.size(), 1u);
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getNodeId() == selected.front()) {
            const auto centre = editor.getLocalArea(card, card->getLocalBounds()).getCentre();
            EXPECT_NEAR(centre.x, editor.getLocalBounds().getCentreX(), 3);
            EXPECT_NEAR(centre.y, editor.getLocalBounds().getCentreY(), 3);
            return;
        }
    FAIL() << "no card for the selected module";
}

TEST(MixerRowRevealTest, AModuleInsideACollapsedMacroUnfoldsItFirst) {
    MoveRig rig;
    auto& editor = rig.mc.getGraphEditor();
    const auto uuid = rig.column().getInsertList().getRowUuid(0);
    const auto* macro = editor.getMacros().findByMember(uuid);
    ASSERT_NE(macro, nullptr) << "the channel's modules are boxed in a macro";
    const auto macroId = macro->id;
    editor.getMacroController().setMacroCollapsed(macroId, true);
    ASSERT_TRUE(editor.getMacros().find(macroId)->collapsed);

    rig.panel().revealModuleOnCanvas(uuid);
    EXPECT_FALSE(editor.getMacros().find(macroId)->collapsed) << "unfolded so the module has a card";
    ASSERT_EQ(editor.getSelectedNodes().size(), 1u);
}

// Regression test for FRO1204: the view flew only after the unfold had settled (a jump), instead of flying while the
// macro opens. The fly starts in the call that starts the unfold, from the old view, to the module's final centre.
TEST(MixerRowRevealTest, ACollapsedMacroUnfoldsWhileTheViewAlreadyFliesToTheModule) {
    MoveRig rig;
    auto& editor = rig.mc.getGraphEditor();
    editor.setSize(1000, 700);
    editor.viewFlyForTest().setAnimateOffScreenForTest(true);
    synth::ui::setReducedMotionForTest(false);
    const auto uuid = rig.column().getInsertList().getRowUuid(0);
    const auto macroId = editor.getMacros().findByMember(uuid)->id;
    editor.getMacroController().setMacroCollapsed(macroId, true);
    editor.centreViewOn({9000.0f, 9000.0f});
    const auto before = editor.getVisibleCanvasRect().getCentre();

    rig.panel().revealModuleOnCanvas(uuid);

    EXPECT_FALSE(editor.getMacros().find(macroId)->collapsed) << "the unfold has begun";
    EXPECT_TRUE(editor.viewFlyForTest().isActive()) << "and so has the fly, in the same call";
    EXPECT_LT(editor.getVisibleCanvasRect().getCentre().getDistanceFrom(before), 1.0f) << "from the old view";
    editor.viewFlyForTest().stepForTest(1000.0);
    synth::ui::setReducedMotionForTest(std::nullopt);
    ASSERT_EQ(editor.getSelectedNodes().size(), 1u);
    for (auto* card : editor.getModuleComponents())
        if (card != nullptr && card->getNodeId() == editor.getSelectedNodes().front()) {
            const auto centre = editor.getLocalArea(card, card->getLocalBounds()).getCentre();
            EXPECT_NEAR(centre.x, editor.getLocalBounds().getCentreX(), 3);
            EXPECT_NEAR(centre.y, editor.getLocalBounds().getCentreY(), 3);
        }
}

/** The row menu a single click on a send row's name opens, captured through the menu hook instead of a real popup. */
juce::PopupMenu captureSendMenu(MoveRig& rig, int row) {
    juce::PopupMenu captured;
    auto& sends = rig.column().getSendListForTest();
    sends.setShowMenuHookForTest([&captured](juce::PopupMenu& menu) { captured = menu; });
    const auto point = juce::Point<float>(10.0f, (float)sends.getRowTopForTest(row) + 5.0f);
    const auto time = juce::Time::getCurrentTime();
    const juce::ModifierKeys mods(juce::ModifierKeys::leftButtonModifier);
    const juce::MouseEvent down(juce::Desktop::getInstance().getMainMouseSource(), point, mods, 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &sends, &sends, time, point, time, 1, false);
    sends.mouseDown(down);
    sends.mouseUp(down);
    sends.setShowMenuHookForTest(nullptr);
    return captured;
}

TEST(MixerRowRevealTest, TheSendRowMenuShowsTheBusItFeedsOnTheCanvas) {
    MoveRig rig;
    auto& sends = rig.column().getSendListForTest();
    ASSERT_EQ(sends.getRowCountForTest(), 2);
    auto menu = captureSendMenu(rig, 1);
    juce::PopupMenu::MenuItemIterator it(menu);
    bool found = false;
    while (it.next()) {
        const auto& item = it.getItem();
        if (item.text.startsWith("Show ") && item.text.endsWith(" on canvas")) {
            found = true;
            EXPECT_TRUE(item.isEnabled);
            ASSERT_TRUE(item.action != nullptr);
            item.action();
        }
    }
    ASSERT_TRUE(found) << "the row menu has a Show <bus> on canvas item";

    const auto selected = rig.mc.getGraphEditor().getSelectedNodes();
    ASSERT_EQ(selected.size(), 1u);
    EXPECT_EQ(selected.front(), rig.busB) << "send row 1 feeds bus B";
}

TEST(MixerRowRevealTest, ASendRowHasNoShowButtonAndTheNameKeepsItsWidth) {
    MoveRig rig;
    auto& sends = rig.column().getSendListForTest();
    ASSERT_LE(sends.getWidth(), 140) << "at most the fixed mixer column width";
    // With the row's icons out the name runs from the left edge to the painted PRE/POST, and the controls take the
    // cross, two knobs, bypass, M and PRE/POST (18 + 18 + 18 + 16 + 16 + 26) and nothing else.
    constexpr int kControlsWidth = 18 + 26 + 16 + 16 + 18 + 18;
    for (int row = 0; row < 2; ++row) {
        std::vector<juce::Rectangle<int>> controls{
            sends.getBypassButtonForTest(row)->getBounds(), sends.getMuteButtonForTest(row)->getBounds(),
            sends.getKnobForTest(row)->getBounds(), sends.getPanKnobForTest(row)->getBounds(),
            sends.getRemoveButtonForTest(row)->getBounds()};
        int leftmost = sends.getWidth();
        for (size_t a = 0; a < controls.size(); ++a) {
            EXPECT_FALSE(controls[a].isEmpty()) << row << "/" << a;
            EXPECT_GE(controls[a].getX(), 0);
            EXPECT_LE(controls[a].getRight(), sends.getWidth());
            leftmost = std::min(leftmost, controls[a].getX());
            for (size_t b = a + 1; b < controls.size(); ++b)
                EXPECT_FALSE(controls[a].intersects(controls[b])) << row << ": " << a << " vs " << b;
        }
        // Each control is inset by 1 px, so the leftmost starts one pixel inside the controls' strip.
        EXPECT_EQ(leftmost, sends.getWidth() - kControlsWidth + 26 + 1)
            << "the name area is " << leftmost << " px wide";
    }
}

TEST(MixerRowRevealTest, AnInsertRowsShowAndBypassButtonsDoNotOverlap) {
    MoveRig rig;
    auto& inserts = rig.column().getInsertList();
    int checked = 0;
    for (int row = 0; row < inserts.getRowCount(); ++row) {
        auto* show = inserts.getShowButtonForTest(row);
        auto* bypass = inserts.getBypassButtonForTest(row);
        if (show == nullptr || bypass == nullptr)
            continue;
        ++checked;
        EXPECT_FALSE(show->getBounds().isEmpty());
        EXPECT_FALSE(show->getBounds().intersects(bypass->getBounds())) << "row " << row;
        EXPECT_GE(show->getX(), 0);
        EXPECT_LE(bypass->getRight(), inserts.getWidth());
    }
    EXPECT_GE(checked, 1);
}

// The canvas follows a reorder (docs/mixer/row-motion.md#the-canvas-follows-a-reorder): a keyboard reorder of a
// focused insert (Alt+Down) also trades the two modules' cards along their row on the canvas, with the card glide, and
// ONE undo restores the chain order and both card positions. Cards that do not sit on one row stay where they are.
// Drives a real off-screen MainComponent, so every edit goes through the real undo and rebuild path.
namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::ui::MixerRowKind;
using synth::ui::MixerRowRef;
using synth::ui::MixerSection;

struct SwapRig {
    MixerZonesRig r{1};
    GraphEditor& editor = r.mc.getGraphEditor();
    synth::ui::MixerPanelComponent& panel = *r.panel;

    SwapRig() {
        for (const auto section : {MixerSection::Inserts, MixerSection::Sends, MixerSection::Eq})
            panel.getSectionLayout().setHidden(section, false);
        panel.setSize(1400, 700);
        panel.resized();
        editor.setSize(1600, 900);
        openEveryMacro();
        editor.getCardGlideForTest().setForceAnimateForTest(true);
    }

    // A new track's channel macro starts folded; opened (as a double-click does), its member cards show.
    void openEveryMacro() {
        std::vector<juce::String> ids;
        for (const auto& macro : editor.getMacros().getAll())
            ids.push_back(macro.id);
        for (const auto& id : ids)
            editor.getMacroController().setMacroCollapsed(id, false);
        editor.updateComponents();
    }

    synth::ui::MixerInsertList& inserts() { return panel.getStripColumnForTest(0)->getInsertList(); }
    juce::String uuidAt(int row) { return inserts().getRowUuid(row); }

    ModuleComponent* card(const juce::String& uuid) {
        for (auto* c : editor.getModuleComponents())
            if (c != nullptr && c->getModule() != nullptr) {
                auto* node = r.mc.getAudioEngine().getGraph().getNodeForId(c->getNodeId());
                if (node != nullptr && node->properties["uuid"].toString() == uuid)
                    return c;
            }
        return nullptr;
    }

    // Puts the cards of `a` and `b` on one row, `gap` apart, through the canvas's own position write.
    void lineUp(ModuleComponent& a, ModuleComponent& b, int x, int y, int gap) {
        a.setTopLeftPosition(x, y);
        editor.updateModulePosition(&a);
        b.setTopLeftPosition(a.getRight() + gap, y);
        editor.updateModulePosition(&b);
    }

    juce::Point<int> storedPosition(const juce::String& uuid) {
        for (auto* node : r.mc.getAudioEngine().getGraph().getNodes())
            if (node->properties["uuid"].toString() == uuid)
                return {(int)node->properties["x"], (int)node->properties["y"]};
        return {-1, -1};
    }

    void enterFirstInsert() {
        ASSERT_TRUE(panel.keyPressed(key(juce::KeyPress::rightKey)));
        ASSERT_TRUE(panel.keyPressed(key(juce::KeyPress::downKey)));
        ASSERT_EQ(panel.getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 0}));
    }
};

} // namespace

TEST(MixerInsertCardSwapTest, AltDownSwapsTheTwoCardsAlongTheirRowAndOneUndoRestoresOrderAndPositions) {
    SwapRig rig;
    const auto first = rig.uuidAt(0);
    const auto second = rig.uuidAt(1);
    ASSERT_FALSE(first.isEmpty());
    ASSERT_FALSE(second.isEmpty());
    auto* a = rig.card(first);
    auto* b = rig.card(second);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_TRUE(a->isVisible() && b->isVisible()) << "the channel's macro is open, so its cards show";
    rig.lineUp(*a, *b, 200, 300, 40);
    const auto aBefore = a->getPosition();
    const auto bBefore = b->getPosition();
    rig.enterFirstInsert();

    ASSERT_TRUE(rig.panel.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::altModifier)));
    EXPECT_EQ(rig.uuidAt(0), second);
    EXPECT_EQ(rig.uuidAt(1), first);
    EXPECT_EQ(rig.panel.getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 1})) << "the focus stays on it";

    a = rig.card(first);
    b = rig.card(second);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(b->getPosition(), aBefore) << "the new first card takes the first slot";
    EXPECT_EQ(a->getPosition(), juce::Point<int>(aBefore.x + b->getWidth() + 40, aBefore.y))
        << "the moved card follows it, the gap kept";
    EXPECT_EQ(rig.storedPosition(second), aBefore) << "the move is in the graph, not only on screen";
    EXPECT_TRUE(rig.editor.getCardGlideForTest().isLive()) << "the cards glide to their new places";
    rig.editor.finishCardGlideForTest();

    ASSERT_TRUE(rig.r.mc.getUndoManager().undo());
    rig.editor.finishCardGlideForTest();
    EXPECT_EQ(rig.uuidAt(0), first) << "one undo restores the chain order";
    EXPECT_EQ(rig.uuidAt(1), second);
    EXPECT_EQ(rig.storedPosition(first), aBefore) << "and both card positions";
    EXPECT_EQ(rig.storedPosition(second), bBefore);
    a = rig.card(first);
    b = rig.card(second);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(a->getPosition(), aBefore);
    EXPECT_EQ(b->getPosition(), bBefore);
}

TEST(MixerInsertCardSwapTest, CardsNotOnOneRowStayWhereTheUserPutThem) {
    SwapRig rig;
    const auto first = rig.uuidAt(0);
    const auto second = rig.uuidAt(1);
    auto* a = rig.card(first);
    auto* b = rig.card(second);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    rig.lineUp(*a, *b, 200, 300, 40);
    b->setTopLeftPosition(b->getX(), b->getY() + 250); // the second card on a row of its own
    rig.editor.updateModulePosition(b);
    const auto aBefore = rig.storedPosition(first);
    const auto bBefore = rig.storedPosition(second);
    rig.enterFirstInsert();

    ASSERT_TRUE(rig.panel.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::altModifier)));
    EXPECT_EQ(rig.uuidAt(0), second) << "the chain still reorders";
    EXPECT_EQ(rig.storedPosition(first), aBefore) << "but neither card moves";
    EXPECT_EQ(rig.storedPosition(second), bBefore);
}

TEST(MixerInsertCardSwapTest, CardsLaidOutAgainstTheChainOrderStayToo) {
    SwapRig rig;
    const auto first = rig.uuidAt(0);
    const auto second = rig.uuidAt(1);
    auto* a = rig.card(first);
    auto* b = rig.card(second);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    rig.lineUp(*b, *a, 200, 300, 40); // the downstream card already sits on the left
    const auto aBefore = rig.storedPosition(first);
    const auto bBefore = rig.storedPosition(second);
    rig.enterFirstInsert();

    ASSERT_TRUE(rig.panel.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::altModifier)));
    EXPECT_EQ(rig.uuidAt(0), second);
    EXPECT_EQ(rig.storedPosition(first), aBefore);
    EXPECT_EQ(rig.storedPosition(second), bBefore);
}

// Regression test for FRO3087: a press on an insert row left the ring where it was.
TEST(MixerRowPressTest, ALeftThenARightPressMovesTheRingAndItStaysWhileTheMenuIsOpen) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    MenuCapture menu;
    ASSERT_GE(rig.inserts().getRowCount(), 3);

    click(rig.inserts(), rig.insertPoint(0));
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 0}));
    EXPECT_TRUE(rig.panel().hasKeyboardFocus(false));
    EXPECT_FALSE(rig.panel().getFocusedRowBoundsForTest().isEmpty());

    menu.whileOpen = [&] {
        EXPECT_TRUE(rig.panel().hasKeyboardFocus(false)) << "the menu gives the keys back to what holds them now";
        EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 1}));
    };
    click(rig.inserts(), rig.insertPoint(1), kRight);
    EXPECT_EQ(menu.opened, 1);
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 1}));
}

TEST(MixerRowPressTest, BackspaceAfterAPressRemovesTheRowAndNotTheTrack) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    const int rows = rig.inserts().getRowCount();
    const int columns = rig.panel().getColumnCount();
    click(rig.inserts(), rig.insertPoint(0));
    ASSERT_TRUE(synth::test::mixer::pressThroughPeer(host, juce::KeyPress(juce::KeyPress::backspaceKey)));
    rig.panel().rebuild();
    EXPECT_EQ(rig.inserts().getRowCount(), rows - 1);
    EXPECT_EQ(rig.panel().getColumnCount(), columns) << "the key removed the row, not the track";
}

TEST(MixerRowPressTest, APressOnASendRowOrOnARowsButtonPutsTheRingThere) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    rig.showOn(host);
    rig.sends().setShowMenuHookForTest([](juce::PopupMenu&) {});

    click(rig.sends(), rig.sendNamePoint(0));
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Send, 0}));
    click(rig.inserts(), rig.insertPoint(0));
    click(rig.sends(), rig.sendNamePoint(0), kRight);
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Send, 0}));

    auto* show = rig.inserts().getShowButtonForTest(1);
    ASSERT_NE(show, nullptr);
    click(*show, show->getLocalBounds().getCentre());
    EXPECT_EQ(rig.panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 1}));
}

TEST(MixerRowPressTest, TheRingLeavesWhenTheCanvasIsPressed) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    click(rig.inserts(), rig.insertPoint(0));
    click(host.canvas, {20, 20});
    EXPECT_FALSE(rig.panel().getFocusedRowForTest().has_value());
}

// Regression test for FRO3088: the colour dot took the keys when an empty insert list was pressed, and a picker or
// menu then handed them back to it.
TEST(MixerRowPressTest, AddingAnInsertAfterARemoveNeverPutsTheKeysOnTheColourDot) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    MenuCapture menu;
    synth::test::flushMessageQueue();

    for (int guard = 0; guard < 16 && rig.inserts().getRowCount() > 1; ++guard) {
        click(rig.inserts(), rig.insertPoint(0), kRight);
        ASSERT_TRUE(menu.pick != nullptr);
        menu.pick(kRemoveItem);
        rig.panel().rebuild();
        EXPECT_FALSE(colourDotHasKeys()) << "removing a row must not move the keys to the colour dot";
    }
    ASSERT_EQ(rig.inserts().getRowCount(), 1) << "only the + Insert row is left";
    click(rig.inserts(), rig.insertPoint(0));
    juce::CallOutBox* picker = openCallOut();
    ASSERT_NE(picker, nullptr) << "+ Insert opens the picker";
    const juce::Component::SafePointer<juce::CallOutBox> open(picker);
    // The keys are in the picker's search field, so Escape goes there first, not to the box.
    std::function<juce::TextEditor*(juce::Component&)> searchIn = [&](juce::Component& root) -> juce::TextEditor* {
        if (auto* editor = dynamic_cast<juce::TextEditor*>(&root))
            return editor;
        for (auto* child : root.getChildren())
            if (auto* found = searchIn(*child))
                return found;
        return nullptr;
    };
    auto* search = searchIn(*picker);
    ASSERT_NE(search, nullptr);
    search->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    synth::test::waitUntil([&] { return open == nullptr; });
    EXPECT_FALSE(colourDotHasKeys()) << "Escape gives the keys back to the strip, not the dot";
    synth::test::waitUntil([&] { return rig.panel().hasKeyboardFocus(false); });
    EXPECT_TRUE(rig.panel().hasKeyboardFocus(false)) << "the mixer panel holds them";
    synth::test::flushMessageQueue();
    expectNoRowRevealed(rig.panel());
}

TEST(MixerRowPressTest, RemovingARowByItsMenuShrinksItsCardAway) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    MenuCapture menu;
    rig.panel().revealModuleOnCanvas(rig.insertUuid(0)); // its card is inside the track's collapsed macro
    auto& glide = rig.mc.getGraphEditor().getCardGlideForTest();
    glide.setForceAnimateForTest(true);
    click(rig.inserts(), rig.insertPoint(0), kRight);
    ASSERT_TRUE(menu.pick != nullptr);
    menu.pick(kRemoveItem);
    EXPECT_EQ(glide.exitGhostCount(), 1) << "the canvas card shrinks away as the canvas's own Delete does";
}

namespace {

void movePointer(juce::Component& target, juce::Point<int> local) {
    juce::String error;
    EXPECT_TRUE(synth::testmode::sendMouse({&target, local, {}, false, synth::testmode::Button::left}, error)) << error;
    synth::ui::FadeAmount::stepAllForTest(1.0f);
}

/** How far right `button` reaches, in the coordinates of the list holding it. */
int rightEdge(juce::Component& list, juce::Component& button) {
    return list.getLocalArea(button.getParentComponent(), button.getBounds()).getRight();
}

void expectSideBySide(const std::vector<juce::Component*>& leftToRight) {
    for (size_t i = 1; i < leftToRight.size(); ++i)
        EXPECT_LE(leftToRight[i - 1]->getRight(), leftToRight[i]->getX()) << "icon " << i;
}

} // namespace

TEST(MixerRowIconsTest, APointerLeavingOntoSomethingLyingOverTheListPutsTheIconsAway) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    auto& list = rig.inserts();
    movePointer(list, rig.insertPoint(0));
    ASSERT_EQ(list.getRowRevealForTest(0), 1.0f);

    // A tooltip or pop-up over the list: the pointer goes onto it while still inside the list's own bounds.
    juce::Component cover;
    rig.panel().addAndMakeVisible(cover);
    cover.setBounds(rig.panel().getLocalArea(&list, list.getRowBounds(0).withTrimmedLeft(list.getWidth() / 2)));
    movePointer(cover, cover.getLocalBounds().getCentre());
    EXPECT_EQ(list.getRowRevealForTest(0), 0.0f);
}

TEST(MixerRowIconsTest, AtRestAnInsertRowShowsNoIconsAndItsNameHasTheWholeRow) {
    MoveRig rig;
    rig.unbypassAll();
    auto& list = rig.inserts();
    for (int row = 0; row < list.getAddRowIndex(); ++row) {
        auto* cross = list.getRemoveButtonForTest(row);
        ASSERT_NE(cross, nullptr);
        EXPECT_EQ(cross->getAlpha(), 0.0f);
        EXPECT_EQ(list.getBypassButtonForTest(row)->getAlpha(), 0.0f);
        EXPECT_EQ(list.getRowNameRightForTest(row), list.getWidth());
        EXPECT_EQ(rightEdge(list, *cross), list.getWidth() - 1) << "the cross is at the right edge";
        EXPECT_TRUE(cross->getTitle().startsWith("Remove ")) << cross->getTitle();
        EXPECT_TRUE(cross->getTooltip().contains("Backspace")) << cross->getTooltip();
    }
}

TEST(MixerRowIconsTest, PointingAtARowBringsItsIconsOutAndLeavingPutsThemAway) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    rig.unbypassAll();
    auto& list = rig.inserts();
    movePointer(list, rig.insertPoint(0));
    EXPECT_EQ(list.getRemoveButtonForTest(0)->getAlpha(), 1.0f);
    EXPECT_EQ(list.getBypassButtonForTest(0)->getAlpha(), 1.0f);
    EXPECT_LT(list.getRowNameRightForTest(0), list.getWidth()) << "the name makes room";
    EXPECT_EQ(list.getRemoveButtonForTest(1)->getAlpha(), 0.0f) << "only the row under the pointer";

    auto* cross = list.getRemoveButtonForTest(0);
    movePointer(*cross, cross->getLocalBounds().getCentre());
    EXPECT_EQ(cross->getAlpha(), 1.0f) << "moving onto the cross keeps the row's icons out";
    EXPECT_TRUE(cross->isOver());

    movePointer(host.canvas, {20, 20});
    EXPECT_EQ(cross->getAlpha(), 0.0f);
    EXPECT_EQ(list.getRowNameRightForTest(0), list.getWidth());
}

TEST(MixerRowIconsTest, ClickingTheCrossRemovesTheRowAndARightClickOnItOpensTheMenu) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    MenuCapture menu;
    const int rows = rig.inserts().getRowCount();
    const auto first = rig.insertUuid(0);
    auto* cross = rig.inserts().getRemoveButtonForTest(0);
    movePointer(*cross, cross->getLocalBounds().getCentre());

    click(*cross, cross->getLocalBounds().getCentre(), kRight);
    EXPECT_EQ(menu.opened, 1);
    EXPECT_EQ(rig.inserts().getRowCount(), rows);
    menu.pick(0);

    click(*cross, cross->getLocalBounds().getCentre());
    synth::test::waitUntil([&] { return rig.insertUuid(0) != first; });
    rig.panel().rebuild();
    EXPECT_EQ(rig.inserts().getRowCount(), rows - 1);
}

TEST(MixerRowIconsTest, ABypassedInsertHidesItsBypassIconAtRest) {
    MoveRig rig;
    rig.unbypassAll();
    rig.inserts().toggleBypassForRow(0);
    rig.panel().rebuild();
    auto& list = rig.inserts();
    EXPECT_EQ(list.getBypassButtonForTest(0)->getAlpha(), 0.0f) << "the dimmed name says it is bypassed";
    EXPECT_EQ(list.getRowNameRightForTest(0), list.getWidth());
}

TEST(MixerRowIconsTest, ABypassedSendHidesItsBypassIconAtRest) {
    MoveRig rig;
    auto& sends = rig.sends();
    const int restName = sends.getRowNameRightForTest(0);
    sends.toggleBypassForRow(0);
    rig.panel().rebuild();
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_EQ(rig.sends().getBypassButtonForTest(0)->getAlpha(), 0.0f) << "the dimmed row says it is bypassed";
    EXPECT_EQ(rig.sends().getRowNameRightForTest(0), restName);
}

TEST(MixerRowIconsTest, TheKeyboardRowRingShowsThatRowsIcons) {
    MoveRig rig;
    rig.enterRows();
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_EQ(rig.inserts().getRemoveButtonForTest(0)->getAlpha(), 1.0f);
    EXPECT_EQ(rig.inserts().getRemoveButtonForTest(1)->getAlpha(), 0.0f);
}

// What a Tab stop owes: a hidden icon that takes the keys comes out with its row's other icons.
TEST(MixerRowIconsTest, AHiddenIconThatTakesTheKeysBringsItsRowOut) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    synth::test::flushMessageQueue(); // the setup's own queued rebuild would replace the buttons mid-test
    auto* cross = rig.inserts().getRemoveButtonForTest(1);
    ASSERT_EQ(cross->getAlpha(), 0.0f);
    // The focus change is reported on the message loop.
    const auto settlesAt = [&](float alpha) {
        synth::test::waitUntil([&] {
            synth::ui::FadeAmount::stepAllForTest(1.0f);
            return cross->getAlpha() == alpha;
        });
        return cross->getAlpha();
    };
    click(host.canvas, {20, 20}); // the window takes the keys, as a hand gives them
    cross->grabKeyboardFocus();
    ASSERT_TRUE(cross->hasKeyboardFocus(false));
    EXPECT_EQ(settlesAt(1.0f), 1.0f);
    click(host.canvas, {20, 20});
    ASSERT_TRUE(host.canvas.hasKeyboardFocus(false));
    EXPECT_EQ(settlesAt(0.0f), 0.0f);
}

TEST(MixerRowIconsTest, ASendRowHidesItsSwitchesAtRestAndTheCrossRemovesTheSend) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    rig.showOn(host);
    auto& sends = rig.sends();
    auto* cross = sends.getRemoveButtonForTest(0);
    ASSERT_NE(cross, nullptr);
    const int restName = sends.getRowNameRightForTest(0);
    EXPECT_EQ(cross->getAlpha(), 0.0f);
    EXPECT_EQ(sends.getMuteButtonForTest(0)->getAlpha(), 0.0f);
    EXPECT_EQ(sends.getBypassButtonForTest(0)->getAlpha(), 0.0f);
    EXPECT_EQ(sends.getPreFaderAlphaForTest(0), 0.0f);
    EXPECT_GT(sends.getKnobForTest(0)->getAlpha(), 0.0f) << "only the knob says what the level is";

    movePointer(sends, rig.sendNamePoint(0));
    EXPECT_EQ(cross->getAlpha(), 1.0f);
    EXPECT_EQ(sends.getMuteButtonForTest(0)->getAlpha(), 1.0f);
    EXPECT_EQ(sends.getPreFaderAlphaForTest(0), 1.0f);
    auto* mute = dynamic_cast<juce::TextButton*>(sends.getMuteButtonForTest(0));
    ASSERT_NE(mute, nullptr);
    EXPECT_GE(synth::theme::AppLookAndFeel::textButtonLabelArea(*mute).getWidth(), 10) << "the M must not ellipsise";
    EXPECT_LT(sends.getRowNameRightForTest(0), restName);
    EXPECT_EQ(rightEdge(sends, *cross), sends.getWidth() - 1);
    EXPECT_GT(sends.getRowNameRightForTest(0), 0) << "the narrowest strip still leaves the name some room";
    expectSideBySide({sends.getMuteButtonForTest(0), sends.getBypassButtonForTest(0), sends.getPanKnobForTest(0),
                      sends.getKnobForTest(0), cross});

    const int rows = sends.getRowCountForTest();
    click(*cross, cross->getLocalBounds().getCentre());
    synth::test::waitUntil([&] {
        rig.panel().rebuild();
        return rig.sends().getRowCountForTest() == rows - 1;
    });
    EXPECT_EQ(rig.sends().getRowCountForTest(), rows - 1);
}

// A removal the graph refuses (nothing to splice against) must not leave the card's exit behind.
TEST(MixerRowIconsTest, ARefusedRemovalLeavesNoCardExit) {
    SKIP_WITHOUT_WINDOWS();
    MoveRig rig;
    NativeHost host(rig.panel());
    rig.panel().revealModuleOnCanvas(rig.insertUuid(0));
    auto& editor = rig.mc.getGraphEditor();
    auto& glide = editor.getCardGlideForTest();
    glide.setForceAnimateForTest(true);
    const auto id = editor.getMacroController().resolveMemberNodeId(rig.insertUuid(0));
    synth::ui::removeWithCardExit(editor, {id}, [] {});
    EXPECT_EQ(glide.exitGhostCount(), 0);
}

// Regression test for FRO3087: every way a user removes a module pictures its card leaving.
TEST(MixerRowIconsTest, EveryWayOfRemovingAModuleShrinksItsCardAway) {
    SKIP_WITHOUT_WINDOWS();
    using Remove = std::function<void(MoveRig&, NativeHost&, NodeID)>;
    const std::vector<std::pair<const char*, Remove>> paths = {
        {"canvas card delete",
         [](MoveRig& rig, NativeHost&, NodeID id) { rig.mc.getGraphEditor().requestDeleteModule(id); }},
        {"canvas selection delete",
         [](MoveRig& rig, NativeHost&, NodeID id) {
             rig.mc.getGraphEditor().setSelectedNodes({id});
             rig.mc.getGraphEditor().deleteSelection();
         }},
        {"Mixer row menu",
         [](MoveRig& rig, NativeHost&, NodeID) {
             MenuCapture menu;
             click(rig.inserts(), rig.insertPoint(0), kRight);
             ASSERT_TRUE(menu.pick != nullptr);
             menu.pick(kRemoveItem);
         }},
        {"Mixer row cross",
         [](MoveRig& rig, NativeHost&, NodeID) {
             auto* cross = rig.inserts().getRemoveButtonForTest(0);
             movePointer(*cross, cross->getLocalBounds().getCentre());
             click(*cross, cross->getLocalBounds().getCentre());
         }},
        {"Mixer Backspace", [](MoveRig& rig, NativeHost& host, NodeID) {
             click(rig.inserts(), rig.insertPoint(0));
             synth::test::mixer::pressThroughPeer(host, juce::KeyPress(juce::KeyPress::backspaceKey));
         }}};
    for (const auto& [name, remove] : paths) {
        MoveRig rig;
        NativeHost host(rig.panel());
        rig.panel().revealModuleOnCanvas(rig.insertUuid(0)); // its card is inside the track's collapsed macro
        auto& glide = rig.mc.getGraphEditor().getCardGlideForTest();
        glide.setForceAnimateForTest(true);
        const auto id = rig.mc.getGraphEditor().getMacroController().resolveMemberNodeId(rig.insertUuid(0));
        remove(rig, host, id);
        synth::test::waitUntil([&] { return glide.exitGhostCount() > 0; });
        EXPECT_EQ(glide.exitGhostCount(), 1) << name;
    }
}
