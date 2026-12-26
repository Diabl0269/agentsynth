// PressFocusAppSweepTests.cpp -- the app's rows of the press-focus table (PressFocusSweep.h): the mixer's rows and
// channel list, the module library and the two toolbars, on a real main window. Then what the mixer's keys do after
// such a press: Backspace removes the pressed insert or send, and never one the user has pressed away from.
#include "../../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "KeyboardSweepShell.h"
#include "Modules/ChannelStripModule.h"
#include "PressFocusSweep.h"
#include "ReachSweepRings.h"
#include "UI/Chrome/CanvasToolbar/CanvasToolbar.h"
#include "UI/Chrome/ToolbarComponent.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerEqThumbnail.h"
#include "UI/Mixer/MixerLoudnessReadouts.h"
#include "UI/Mixer/MixerMasterColumn.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Mixer/MixerZonesPane/MixerZonesPane.h"
#include "UI/Mixer/MixerZonesPane/MixerZonesRow.h"

namespace {

using synth::test::press_focus::centreOf;
using synth::test::press_focus::leftClick;
using synth::test::press_focus::Press;
using synth::test::press_focus::pressFocusSweep;
using synth::test::press_focus::Spot;
using synth::test::press_focus::Surface;
using synth::test::real_keys::deliver;
using synth::test::real_keys::takeFocus;
using synth::testmode::Button;
using synth::ui::MixerRowKind;
using synth::ui::MixerRowRef;
using Tab = synth::ui::BottomDockComponent::Tab;

const juce::KeyPress kBackspace(juce::KeyPress::backspaceKey, juce::ModifierKeys(), 0);

struct AppHelper : juce::Component {
    AppHelper() { setWantsKeyboardFocus(true); }
};

class PressFocusAppSweep : public synth::test::keyboard_sweep::KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (IsSkipped() || mc_ == nullptr)
            return;
        synth::ui::installFocusVisible();
        mc_->addAndMakeVisible(helper_);
        helper_.setBounds(0, 0, 4, 4);
        synth::test::flushMessageQueue();
    }
    void TearDown() override {
        if (mc_ != nullptr)
            mc_->removeChildComponent(&helper_);
        KeyboardDesktopShell::TearDown();
    }
    void sweep(const Surface& s) { pressFocusSweep(s, helper_); }

    synth::ui::MixerPanelComponent& panel() { return mc_->getBottomDock().getMixerPanel(); }
    synth::ui::MixerColumnComponent& strip(int i) { return *panel().getStripColumnForTest(i); }

    /** The Mixer as the main view with two audio strips; the first has its default inserts and two sends. */
    void openMixer() {
        mc_->simulateAddAudioTrackClick();
        mc_->setMainViewForTest(Tab::Mixer);
        mc_->resized();
        ASSERT_TRUE(synth::test::waitUntil([&] { return panel().isShowing() && panel().getHeight() > 400; }, 3000));
        for (int i = 0; i < 2; ++i) {
            const auto bus = panel().createBus();
            panel().rebuild();
            strip(0).getSendList().addSendTo(bus);
            panel().rebuild();
        }
        synth::test::flushMessageQueue();
        ASSERT_GE(strip(0).getInsertList().getRowCount(), 2);
        ASSERT_EQ(strip(0).getSendList().getRowCount(), 2);
    }
    // A row's name, clear of its switches.
    Spot insertSpot(int row) {
        auto& list = strip(0).getInsertList();
        return {&list, list.getRowBounds(row).withWidth(list.getWidth() / 2).getCentre()};
    }
    Spot sendSpot(int row) {
        auto& list = strip(0).getSendList();
        return {&list, {20, list.getRowBounds(row).getCentreY()}};
    }
    // The pressed row's index while the first strip's rows of `kind` have the keys, else -1.
    int rowOf(MixerRowKind kind) {
        const auto row = panel().getFocusedRowForTest();
        return row.has_value() && row->kind == kind && panel().hasKeyboardFocus(true) ? row->index : -1;
    }
    // Which of the first two strips the focused row of `kind` is on.
    int stripOf(MixerRowKind kind) {
        if (rowOf(kind) != 0)
            return -1;
        const auto at = panel().getFocusedRowBoundsForTest().getCentre();
        for (int i = 0; i < 2; ++i)
            if (panel().getLocalArea(&strip(i), strip(i).getLocalBounds()).contains(at))
                return i;
        return -1;
    }

    AppHelper helper_;
};

} // namespace

TEST_F(PressFocusAppSweep, TheMixerRows) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    sweep({"mixer insert row", [&](int i) { return insertSpot(i); }, [&] { return rowOf(MixerRowKind::Insert); }});
    sweep({"mixer send row", [&](int i) { return sendSpot(i); }, [&] { return rowOf(MixerRowKind::Send); }});
    sweep({"mixer EQ row",
           [&](int i) { return centreOf(const_cast<synth::ui::MixerEqThumbnail*>(&strip(i).getEqThumbnail())); },
           [&] { return stripOf(MixerRowKind::Eq); }});
    sweep({"mixer output row", [&](int i) { return centreOf(&strip(i).getOutputButton()); },
           [&] { return stripOf(MixerRowKind::Output); }});
    auto& readouts = panel().getMasterColumnForTest()->getLoudnessReadouts();
    sweep({"mixer loudness cell",
           [&](int i) {
               const auto at = readouts.getCellBounds(i).getCentre();
               auto* hit = readouts.getComponentAt(at);
               return hit != nullptr ? Spot{hit, hit->getLocalPoint(&readouts, at)} : Spot{};
           },
           [&] { return rowOf(MixerRowKind::Loudness); }});
}

TEST_F(PressFocusAppSweep, TheMixerChannelList) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    synth::test::reach::setMixerSidePaneOpen(*mc_, true);
    mc_->resized();
    synth::test::flushMessageQueue();
    auto& zones = panel().getZonesPaneForTest();
    ASSERT_GE(zones.getRowCountForTest(), 2);
    const auto cursor = [&] {
        for (int i = 0; i < 2; ++i)
            if (zones.getRowForTest(i)->getChannel().id == zones.getCursorIdForTest() && zones.hasKeyboardFocus(true))
                return i;
        return -1;
    };
    sweep({"mixer channel row",
           [&](int i) {
               auto* row = zones.getRowForTest(i);
               return Spot{row, {row->getWidth() / 3, row->getHeight() / 2}};
           },
           cursor});
    sweep({"mixer channel eye", [&](int i) { return centreOf(&zones.getRowForTest(i)->getEyeForTest()); }, cursor});
}

TEST_F(PressFocusAppSweep, TheModuleLibrary) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->resized();
    auto& library = mc_->getModuleLibrary();
    ASSERT_TRUE(library.isShowing());
    const int first = library.getFirstDraggableEntryIndex();
    ASSERT_GE(first, 0);
    const auto yOf = [&](int entry) {
        for (int y = 0; y < library.getHeight(); ++y)
            if (library.getEntryIndexAtComponentY(y) == entry)
                return y + 4;
        return -1;
    };
    // A press keeps the row for the arrows and leaves the keys where they were, so nothing rings.
    sweep({"library row",
           [&](int i) {
               const int y = yOf(first + i);
               return y < 0 ? Spot{} : Spot{&library, {library.getWidth() / 3, y}};
           },
           [&] {
               const int row = library.getKeyboardFocusedIndex();
               return row == first ? 0 : row == first + 1 ? 1 : -1;
           },
           false});
}

TEST_F(PressFocusAppSweep, TheTwoToolbars) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->resized();
    auto& toolbar = mc_->getToolbar();
    auto* chat = findById(*mc_, "toggleAiPanel");
    auto* dock = findById(*mc_, "toggleBottomPanel");
    ASSERT_NE(chat, nullptr);
    ASSERT_NE(dock, nullptr);
    const auto slotOf = [](int slot, int a, int b) { return slot == a ? 0 : slot == b ? 1 : -1; };
    sweep({"app toolbar", [&](int i) { return centreOf(i == 0 ? chat : dock); },
           [&] {
               return slotOf(toolbar.getFocusedSlot(), ToolbarComponent::ToggleAiPanel,
                             ToolbarComponent::ToggleBottomPanel);
           }});
    using synth::ui::CanvasToolbar;
    auto& canvas = mc_->getCanvasToolbar();
    sweep({"canvas toolbar",
           [&](int i) { return centreOf(&canvas.buttonAt(i == 0 ? CanvasToolbar::Minimap : CanvasToolbar::Matrix)); },
           [&] { return slotOf(canvas.getFocusedSlot(), CanvasToolbar::Minimap, CanvasToolbar::Matrix); }});
}

// Regression test for FRO3090: a click on an insert then on the strip's fader left the keys on the insert, so
// Backspace removed a plugin the user had pressed away from.
TEST_F(PressFocusAppSweep, APressElsewhereOnTheStripTakesTheKeysOffItsInsert) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    if (!takeFocus(helper_))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    const int inserts = strip(0).getInsertList().getRowCount();
    const auto pressAway = [&](const char* what, Spot away) {
        SCOPED_TRACE(what);
        leftClick(insertSpot(0));
        ASSERT_EQ(panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Insert, 0}));
        leftClick(away);
        EXPECT_FALSE(panel().getFocusedRowForTest().has_value());
    };
    auto& fader = strip(0).getFaderForTest().getSlider();
    pressAway("the fader", centreOf(&fader));
    deliver(panel(), kBackspace);
    synth::test::flushMessageQueue();
    synth::test::keyboard_sweep::closeMenus();
    if (auto* modals = juce::ModalComponentManager::getInstanceWithoutCreating())
        modals->cancelAllModalComponents(); // Backspace on a whole strip asks before it deletes the track
    synth::test::flushMessageQueue();
    ASSERT_NE(panel().getStripColumnForTest(0), nullptr);
    EXPECT_EQ(strip(0).getInsertList().getRowCount(), inserts) << "the insert is still there";
}

TEST_F(PressFocusAppSweep, APressOnMastersFaderTakesTheKeysOffItsLoudnessRow) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    if (!takeFocus(helper_))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    auto& master = *panel().getMasterColumnForTest();
    auto& readouts = master.getLoudnessReadouts();
    const auto at = readouts.getCellBounds(0).getCentre();
    auto* cell = readouts.getComponentAt(at);
    ASSERT_NE(cell, nullptr);
    leftClick({cell, cell->getLocalPoint(&readouts, at)});
    ASSERT_EQ(panel().getFocusedRowForTest(), (MixerRowRef{MixerRowKind::Loudness, 0}));
    leftClick(centreOf(&master.getFaderForTest().getSlider()));
    EXPECT_FALSE(panel().getFocusedRowForTest().has_value());
    EXPECT_TRUE(panel().hasKeyboardFocus(false));
}

TEST_F(PressFocusAppSweep, ARightPressOnAnInsertOrSendThenBackspaceRemovesItAndUndoBringsItBack) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    if (!takeFocus(helper_))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    const auto inserts = [&] { return strip(0).getInsertList().getRowCount(); };
    const auto sends = [&] { return strip(0).getSendList().getRowCount(); };
    const auto removesAndUndoes = [&](Spot spot, const std::function<int()>& count) {
        const int before = count();
        Press(spot, Button::right).release();
        deliver(panel(), kBackspace);
        EXPECT_TRUE(synth::test::waitUntil([&] { return count() == before - 1; }, 2000)) << "Backspace removes the row";
        ASSERT_TRUE(mc_->getUndoManager().canUndo());
        deliver(panel(), synth::test::real_keys::kUndo);
        EXPECT_TRUE(synth::test::waitUntil([&] { return count() == before; }, 2000)) << "Undo brings it back";
    };
    {
        SCOPED_TRACE("insert");
        removesAndUndoes(insertSpot(0), inserts);
    }
    {
        SCOPED_TRACE("send");
        removesAndUndoes(sendSpot(0), sends);
    }
}

// Regression test for FRO3090: a right press on a send's Pre/Post column switched it as well as opening the menu.
TEST_F(PressFocusAppSweep, ARightPressAnywhereOnASendSwitchesNothing) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    auto& list = strip(0).getSendList();
    const auto states = [&] {
        auto* node = mc_->getAudioEngine().getGraph().getNodeForId(strip(0).getNodeId());
        const auto& module = dynamic_cast<ChannelStripModule&>(*node->getProcessor());
        std::vector<bool> out{module.isSendPreFader(0), module.isSendPreFader(1)};
        for (auto* param : node->getProcessor()->getParameters())
            out.push_back(param->getValue() > 0.5f);
        return out;
    };
    const auto before = states();
    const int y = list.getRowBounds(0).getCentreY();
    for (int x = 4; x < list.getWidth(); x += 6) {
        if (list.getComponentAt(x, y) != &list)
            continue;
        Press({&list, {x, y}}, Button::right).release();
        ASSERT_EQ(states(), before) << "pressed at x " << x; // each press on its own: two would switch it back
    }
}
