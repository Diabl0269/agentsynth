// KeyboardReachTests.cpp -- every control in every keyboard focus region, and in every dialog, is a keyboard stop.
// The regions are discovered from a real MainComponent's FocusRegionRegistry (each main view in turn, a piano roll and
// a drum machine open on a clip), the dialogs from the theme sweep registry, so a new region or dialog is walked
// without being listed here. A region that reaches some controls with keys of its own is described by an adapter below.
// A gap that is known and ticketed lives in kKnownGaps; the list may only shrink (docs/development/accessibility.md).
#include "../../TestSettingsHelpers.h"
#include "../../TestWait.h"
#include "../Mixer/MixerKeyWalk.h"
#include "../Theme/ThemeSweep/ThemeSweepSurfaces.h"
#include "KeyboardReachFixture.h"
#include "KeyboardSweepShell.h"
#include "ReachSweepRings.h"
#include "RealKeyDelivery.h"
#include "TestMode/TestModeInput.h"
#include "UI/Chrome/CanvasToolbar/CanvasToolbar.h"
#include "UI/Chrome/ToolbarComponent.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Layout/KeyRing.h"
#include "UI/Layout/LaneChips/LaneChipRow.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerIconColumns.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#if defined(__GNUG__)
#include <cxxabi.h>
#endif
#include <algorithm>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <typeinfo>
#include <vector>

using synth::test::theme_sweep::dialogSurfaces;
using synth::test::theme_sweep::SweepEnvironment;
using Tab = synth::ui::BottomDockComponent::Tab;

namespace {

// A gap that is known and has a ticket. Key: "<region id or dialog name> / <control>" as the failure message prints it.
struct KnownGap {
    const char* key;
    const char* ticket;
};

const std::vector<KnownGap> kKnownGaps = {};

// A region that reaches some of its controls with keys of its own. `reaches` answers for one control; `reason` says
// how, in one line. A region with no adapter is held to the general rule: the control is one of
// synth::ui::focusableDescendants(region root).
struct Adapter {
    const char* regionId;
    const char* reason;
    // True when the root takes every key itself, so a child that wants keyboard focus is still not reachable (Tab is
    // the app's region cycle): only `reaches` decides.
    bool ownKeysOnly;
    // Controls the region owns that are not its descendants (siblings laid over its bounds); null when there are none.
    std::vector<juce::Component*> (*extraControls)(juce::Component& regionRoot);
    bool (*reaches)(juce::Component& control, juce::Component& regionRoot);
};

// The visible, enabled buttons that are siblings of `root` and sit inside its bounds.
std::vector<juce::Component*> siblingButtonsOver(juce::Component& root) {
    std::vector<juce::Component*> found;
    if (auto* parent = root.getParentComponent())
        for (auto* child : parent->getChildren())
            if (dynamic_cast<juce::Button*>(child) != nullptr && child->isVisible() && child->isEnabled() &&
                root.getBounds().contains(child->getBounds().getCentre()))
                found.push_back(child);
    return found;
}

// Home, then Right until the ring stops, reading the name of the button it sits on at each step.
template <typename Strip>
bool ringReaches(juce::Component& control, juce::Component& root) {
    auto& strip = static_cast<Strip&>(root);
    const auto press = [&](int code) { return strip.keyPressed(juce::KeyPress(code)); };
    const juce::String name =
        control.getTitle().isNotEmpty() ? control.getTitle() : static_cast<juce::Button&>(control).getButtonText();
    press(juce::KeyPress::homeKey);
    for (int guard = 0; guard < 40; ++guard) {
        if (strip.getFocusedButtonName() == name)
            return true;
        const int before = strip.getFocusedSlot();
        press(juce::KeyPress::rightKey);
        if (strip.getFocusedSlot() == before)
            break;
    }
    return strip.getFocusedButtonName() == name;
}

// The timeline's top bar is a key ring entered with Up from the track column; its stops are the ring.
bool timelineReaches(juce::Component& control, juce::Component& root) {
    if (dynamic_cast<synth::ui::TimelineTrackHeaderComponent*>(control.getParentComponent()) != nullptr)
        return true; // M, S and R on a focused track row
    const auto stops = static_cast<synth::ui::TimelinePanelComponent&>(root).getTopBarKeysForTest().getStops();
    return std::find(stops.begin(), stops.end(), &control) != stops.end();
}

// The mixer panel is one focusable leaf: Left/Right pick a column, Shift+Up/Down nudge its fader, M and S mute and solo
// it, C opens its colour picker, Option+Shift+Left/Right pan it, Shift+Left/Right extend the strip selection, H hides
// it (and shows or hides the side pane's cursor row), Return selects it on the canvas and the section keys toggle the
// Inserts, Sends and EQ rows. Down walks into the column's insert, send and EQ rows (Return, B and the arrows act on
// the focused row): a row's controls are reached by really walking there. The rest of the top bar (toolbar, zones pane
// filter and chips, master pan law) is the key ring's stops.
bool mixerKeysReach(juce::Component& control, juce::Component& root) {
    auto& panel = static_cast<synth::ui::MixerPanelComponent&>(root);
    const auto stops = panel.getTopBarRingForTest().getStops();
    if (std::find(stops.begin(), stops.end(), &control) != stops.end())
        return true;
    const auto title = control.getTitle();
    if (title == "Inserts" || title == "Sends" || title == "EQ")
        return true;
    if (title.endsWith(" fader") || title.endsWith(" colour") || title.endsWith(" pan") ||
        title.endsWith(" visibility") || title.contains(" mute") || title.contains(" solo") ||
        (title.startsWith("Edit ") && title.endsWith(" on canvas")))
        return true;
    const auto press = [&panel](const juce::KeyPress& key) { return panel.keyPressed(key); };
    const bool reached = synth::test::mixer::walkRowsTo(panel, control, press);
    synth::test::mixer::leaveToColumn(panel, press);
    return reached;
}

// The EQ window's track list is one stop: Home, then Down until the cursor is on the control's row. There Return
// presses its name or Add EQ, P its power button, Right and Left its box, and Tab goes on to its clash count.
bool eqListKeysReach(juce::Component& control, juce::Component&) {
    auto* row = dynamic_cast<synth::ui::EqTrackListRow*>(control.getParentComponent());
    auto* list = control.findParentComponentOfClass<synth::ui::AllEqsTrackList>();
    if (row == nullptr || list == nullptr || !list->getRowsArea().getWantsKeyboardFocus())
        return false;
    if (&control != &row->getNameButton() && &control != &row->getPowerButton() && &control != &row->getAddButton() &&
        &control != &row->getTickBox() && &control != &row->getCount())
        return false;
    const auto press = [list](int code) { return list->getRowsArea().keyPressed(juce::KeyPress(code)); };
    press(juce::KeyPress::homeKey);
    for (size_t guard = 0; guard <= list->listedKeys().size(); ++guard) {
        if (list->findRow(list->getCursor()) == row)
            return &control != &row->getCount() || row->getCount().getWantsKeyboardFocus();
        press(juce::KeyPress::downKey);
    }
    return false;
}

const std::vector<Adapter> kAdapters = {
    {"toolbar", "buttons are siblings of the root; Left/Right/Home/End move a ring over them", false,
     siblingButtonsOver, ringReaches<ToolbarComponent>},
    {"canvasToolbar", "Left/Right/Home/End move a ring over the buttons", false, nullptr,
     ringReaches<synth::ui::CanvasToolbar>},
    {"timeline",
     "the top bar is a key ring (Up from the track column, Left/Right along it); M, S and R are keys of a track row",
     false, nullptr, timelineReaches},
    {"mixer",
     "one focusable leaf: column, fader, colour, pan, hide, mute, solo, select and section keys; Down walks the "
     "insert, send and EQ rows; the top bar is a key ring (Cmd+Up)",
     true, nullptr, mixerKeysReach},
    {"modMatrix", "a painted grid: the arrow keys move its cell cursor", false, nullptr, nullptr},
    {"dockTabs", "the tabs are painted: Left/Right/Home/End select one; Shift/Option+Return press its icons", false,
     nullptr, nullptr},
    {"EQ window",
     "the track list is one stop: Up/Down/Home/End pick a row, Return edits or adds its EQ, P is its power, "
     "Right/Left tick its box, Tab goes on to its clash count",
     false, nullptr, eqListKeysReach},
    {"Settings", "the tab strip is one stop; Left/Right/Home/End switch tabs", false, nullptr,
     [](juce::Component& control, juce::Component&) { return dynamic_cast<juce::TabBarButton*>(&control) != nullptr; }},
};

struct Control {
    juce::Component* component;
    std::string name;
};

std::string className(const juce::Component& c) {
#if defined(__GNUG__)
    int status = 0;
    char* demangled = abi::__cxa_demangle(typeid(c).name(), nullptr, nullptr, &status);
    std::string name = status == 0 && demangled != nullptr ? demangled : typeid(c).name();
    std::free(demangled);
#else
    // MSVC already gives a readable name, prefixed with "class " or "struct ".
    std::string name = typeid(c).name();
    for (const char* prefix : {"class ", "struct "})
        if (name.rfind(prefix, 0) == 0)
            name = name.substr(std::char_traits<char>::length(prefix));
#endif
    const auto colons = name.rfind("::");
    return colons == std::string::npos ? name : name.substr(colons + 2);
}

// The title, else a button's text, else the class name.
std::string controlName(juce::Component& c) {
    if (c.getTitle().isNotEmpty())
        return c.getTitle().toStdString();
    if (auto* button = dynamic_cast<juce::Button*>(&c); button != nullptr && button->getButtonText().isNotEmpty())
        return button->getButtonText().toStdString();
    return className(c);
}

bool isOperable(juce::Component& c) {
    // A control that takes no clicks is read-only (a meter chip beside the link that does the finding): not a stop.
    bool takesClicks = true;
    bool childrenTakeClicks = true;
    c.getInterceptsMouseClicks(takesClicks, childrenTakeClicks);
    if (!takesClicks)
        return false;
    // A segmented switch and a lane chip row are each one control: it is the stop, and the arrow keys move between
    // its parts.
    return dynamic_cast<juce::Button*>(&c) != nullptr || dynamic_cast<juce::Slider*>(&c) != nullptr ||
           dynamic_cast<synth::ui::CardSegmentedSwitch*>(&c) != nullptr ||
           dynamic_cast<synth::ui::LaneChipRow*>(&c) != nullptr || dynamic_cast<juce::ComboBox*>(&c) != nullptr ||
           dynamic_cast<juce::TextEditor*>(&c) != nullptr;
}

bool isOnScreenInside(juce::Component& c, const juce::Component& root) {
    for (auto* p = &c; p != nullptr; p = p->getParentComponent()) {
        if (!p->isVisible() || p->getAlpha() <= 0.0f || p->getWidth() <= 0 || p->getHeight() <= 0)
            return false;
        if (p == &root)
            return true;
    }
    return false;
}

// Every visible, enabled button, slider, combo box and text editor under `root`. A control's own parts (a slider's text
// box, a combo box's label) are not looked into.
void collectOperable(juce::Component& root, juce::Component& node, std::vector<Control>& out) {
    for (auto* child : node.getChildren()) {
        if (!isOnScreenInside(*child, root))
            continue;
        if (isOperable(*child)) {
            if (child->isEnabled())
                out.push_back({child, controlName(*child)});
            continue;
        }
        collectOperable(root, *child, out);
    }
}

struct RegionReport {
    std::string name;
    int controls = 0;
    int stops = 0;
    std::string adapterReason;
    std::set<std::string> unreachable;
    std::set<std::string> hiddenStops; // stops a key can land on that show nothing
};

// The stops of a region's top bar key ring, for the regions that have one.
std::vector<juce::Component*> keyRingStops(const std::string& regionId, juce::Component& root) {
    if (regionId == "timeline")
        return static_cast<synth::ui::TimelinePanelComponent&>(root).getTopBarKeysForTest().getStops();
    if (regionId == "mixer")
        return static_cast<synth::ui::MixerPanelComponent&>(root).getTopBarRingForTest().getStops();
    return {};
}

// Every stop the step keys or a key ring can land on must show: visible and opaque up to the root, with a size.
void checkStopsShow(RegionReport& report, juce::Component& root, const std::vector<juce::Component*>& stops) {
    for (auto* stop : stops)
        // A list row's icon is transparent at rest and shows once it holds the keys (its own test drives that).
        if (stop != nullptr && !stop->getProperties()[synth::mixer_columns::kRowIconProperty] &&
            !isOnScreenInside(*stop, root))
            report.hiddenStops.insert(report.name + " / " + controlName(*stop));
}

const Adapter* adapterFor(const std::string& id) {
    for (const auto& a : kAdapters)
        if (id == a.regionId)
            return &a;
    return nullptr;
}

// `owns` decides whether a control belongs to this surface (a nested region's controls are judged under that region).
RegionReport walkSurface(const std::string& name, juce::Component& root, const std::string& adapterId,
                         const std::function<bool(juce::Component&)>& owns) {
    RegionReport report;
    report.name = name;
    std::vector<Control> controls;
    collectOperable(root, root, controls);
    const auto* adapter = adapterFor(adapterId);
    const size_t ownControls = controls.size();
    if (adapter != nullptr && adapter->extraControls != nullptr)
        for (auto* extra : adapter->extraControls(root))
            controls.push_back({extra, controlName(*extra)});
    const auto stops = synth::ui::focusableDescendants(root);
    if (adapter != nullptr)
        report.adapterReason = adapter->reason;
    report.stops = (int)stops.size();
    checkStopsShow(report, root, synth::ui::shownFocusableDescendants(root));
    checkStopsShow(report, root, keyRingStops(adapterId, root));
    for (size_t i = 0; i < controls.size(); ++i) {
        const auto& control = controls[i];
        if (i < ownControls && !owns(*control.component))
            continue;
        ++report.controls;
        const bool isStop = std::find(stops.begin(), stops.end(), control.component) != stops.end();
        const bool ownKeysOnly = adapter != nullptr && adapter->ownKeysOnly;
        const bool byOwnKeys =
            adapter != nullptr && adapter->reaches != nullptr && adapter->reaches(*control.component, root);
        if ((isStop && !ownKeysOnly) || byOwnKeys)
            continue;
        report.unreachable.insert(name + " / " + control.name);
    }
    return report;
}

void printReport(const RegionReport& r) {
    std::cout << "[ keyboard reach ] " << r.name << ": " << r.controls << " controls, " << r.stops << " stops, "
              << r.unreachable.size() << " unreachable"
              << (r.adapterReason.empty() ? "" : ", adapter: " + r.adapterReason) << "\n";
}

// Collects every report of a run, then compares the unreachable controls with kKnownGaps.
class Findings {
public:
    void add(const RegionReport& report) {
        printReport(report);
        walked_.insert(report.name);
        found_.insert(report.unreachable.begin(), report.unreachable.end());
        for (const auto& key : report.hiddenStops)
            ADD_FAILURE() << "a keyboard stop that does not show: " << key;
        if (report.controls == 0 && report.adapterReason.empty())
            ADD_FAILURE() << report.name
                          << ": no operable controls and no adapter - the walk is not seeing this surface";
    }

    // An unlisted gap fails; a listed one that is now reachable fails too, so the list only shrinks. A known gap on a
    // surface this run did not walk is not judged.
    void expectOnlyKnownGaps() const {
        std::set<std::string> listed;
        for (const auto& gap : kKnownGaps) {
            const std::string key = gap.key;
            listed.insert(key);
            if (walked_.count(key.substr(0, key.find(" / "))) != 0 && found_.count(key) == 0)
                ADD_FAILURE() << "fixed - remove it from kKnownGaps: " << key << " (" << gap.ticket << ")";
        }
        for (const auto& key : found_)
            if (listed.count(key) == 0)
                ADD_FAILURE() << "not a keyboard stop: " << key;
    }

private:
    std::set<std::string> walked_;
    std::set<std::string> found_;
};

class KeyboardReachShell : public KeyboardReachFixture {
protected:
    // A control belongs to the deepest region that contains it.
    void walkRegions(Findings& findings, std::set<std::string>& seen, const std::string& suffix) {
        const auto& registry = mc_->getFocusRegionsForTest();
        for (const auto& region : openRegions()) {
            const std::string name = (region.id + suffix).toStdString();
            if (!seen.insert(name).second)
                continue;
            const auto id = region.id;
            findings.add(walkSurface(name, *region.root, id.toStdString(), [&registry, id](juce::Component& c) {
                const auto* owner = registry.regionContaining(&c);
                return owner != nullptr && owner->id == id;
            }));
        }
    }

    // From every open region's root, the Focus Transport Bar key walks up the real parent chain (each keyPressed in
    // turn, the way the window delivers an unclaimed key) and must end with the timeline's ring on a transport
    // control. Returns "<region><suffix>" for each region where it does not.
    std::set<std::string> regionsMissingTheTransportBar(const std::string& suffix,
                                                        const std::function<void()>& restoreView) {
        std::set<std::string> missing;
        const juce::KeyPress key(juce::KeyPress::upKey,
                                 juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
        auto& timeline = mc_->getTimelinePanel();
        auto& transport = timeline.getTransportBar();
        for (const auto& region : openRegions()) {
            restoreView();
            if (!region.isCurrentlyOpen() && region.open)
                region.open();
            mc_->resized();
            timeline.getTopBarKeysForTest().leave();
            for (auto* at = region.root; at != nullptr; at = at->getParentComponent())
                if (at->keyPressed(key))
                    break;
            synth::test::waitUntil([&] { return timeline.getTopBarKeysForTest().isActive(); }, 1000); // async command
            const auto* ringed = timeline.getTopBarKeysForTest().getRingedStop();
            const bool onTransport =
                timeline.getTopBarKeysForTest().isActive() && ringed != nullptr && transport.isParentOf(ringed);
            if (!onTransport)
                missing.insert((region.id + suffix).toStdString());
        }
        timeline.getTopBarKeysForTest().leave();
        return missing;
    }
};

class KeyboardReachDialogs : public KeyboardReachDialogFixture {};

} // namespace

void KeyboardReachFixture::rebuildMixer() { mc_->getBottomDock().getMixerPanel().rebuild(); }

namespace synth::test::reach {

namespace {
synth::ui::MixerZonesRow* cursorRow(synth::ui::MixerZonesPane& pane) {
    for (int i = 0; i < pane.getRowCountForTest(); ++i)
        if (auto* row = pane.getRowForTest(i); row != nullptr && row->hasKeyboardCursor())
            return row;
    return nullptr;
}
} // namespace

std::vector<RingSource> mixerRingSources(juce::Component& mixerPanel) {
    auto& panel = static_cast<synth::ui::MixerPanelComponent&>(mixerPanel);
    std::vector<RingSource> sources;
    sources.push_back(detail::keyRingSource("top bar", panel.getTopBarRingForTest(), panel));
    RingSource column;
    column.name = "focused column";
    column.owner = &panel;
    column.active = [&panel] { return panel.isFocusedColumnOutlineShownForTest(); };
    column.stops = [] { return std::vector<juce::Component*>{}; };
    column.ringed = [] { return nullptr; };
    sources.push_back(column);
    auto& zones = panel.getZonesPaneForTest();
    RingSource cursor;
    cursor.name = "zones cursor";
    cursor.owner = &zones;
    cursor.active = [&zones] { return cursorRow(zones) != nullptr; };
    cursor.stops = [&zones] {
        std::vector<juce::Component*> rows;
        for (int i = 0; i < zones.getRowCountForTest(); ++i)
            if (auto* row = zones.getRowForTest(i); row != nullptr && row->isShowing())
                rows.push_back(row);
        return rows;
    };
    cursor.ringed = [&zones]() -> juce::Component* { return cursorRow(zones); };
    sources.push_back(cursor);
    return sources;
}

bool insideMixerColumn(juce::Component& c) {
    for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (dynamic_cast<synth::ui::MixerColumnComponent*>(p) != nullptr ||
            dynamic_cast<synth::ui::MixerDirectColumn*>(p) != nullptr ||
            dynamic_cast<synth::ui::MixerMasterColumn*>(p) != nullptr)
            return true;
    return false;
}

MixerFocusView mixerFocusView(MainComponent& mc) {
    auto& panel = mc.getBottomDock().getMixerPanel();
    MixerFocusView view;
    view.panel = &panel;
    for (int i = 0; auto* column = panel.getStripColumnForTest(i); ++i)
        view.stripsRinging += column->isKeyboardFocusRingShown() ? 1 : 0;
    view.outlineShown = panel.isFocusedColumnOutlineShownForTest();
    view.holdsKeys = panel.hasKeyboardFocus(true);
    view.visible = panel.isVisible();
    view.focusedColumn = panel.getFocusedColumnIndexForTest();
    view.inRows = panel.getFocusedRowForTest().has_value();
    return view;
}

void setMixerSidePaneOpen(MainComponent& mc, bool open) {
    auto& panel = mc.getBottomDock().getMixerPanel();
    if (panel.getSidePane().isOpen() != open)
        panel.toggleSidePane(open);
}

} // namespace synth::test::reach

TEST_F(KeyboardReachShell, EveryControlInEveryMainViewRegionIsAKeyboardStop) {
    Findings findings;
    std::set<std::string> seen;
    // The routing pane is a region only while the side pane is open, and shows the selected track.
    const auto firstTrack = mc_->getTimelineDoc().getTracks().front().id;
    mc_->getTimelinePanel().selectTracks({firstTrack}, firstTrack);
    mc_->getTimelinePanel().toggleSidePane(true);
    mc_->simulateToggleModMatrixClick();
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer, Tab::MidiRemote}) {
        mc_->setMainViewForTest(view); // false when `view` is already there
        walkRegions(findings, seen, "");
    }
    findings.expectOnlyKnownGaps();
}

TEST_F(KeyboardReachShell, EveryControlWithThePianoRollOpenIsAKeyboardStop) {
    auto& panel = mc_->getTimelinePanel();
    ASSERT_TRUE(mc_->setMainViewForTest(Tab::Timeline));
    const auto clip = mc_->getTimelineDoc().addClip(mc_->getTimelineDoc().getTracks().front().id, 0.0, 8.0, "Clip");
    Findings findings;
    std::set<std::string> seen;
    panel.openPianoRoll(clip);
    panel.getPianoRoll().toggleScalePanel();
    mc_->resized();
    walkRegions(findings, seen, " [piano roll open]");
    findings.expectOnlyKnownGaps();
}

TEST_F(KeyboardReachShell, EveryControlWithTheDrumMachineOpenIsAKeyboardStop) {
    auto& panel = mc_->getTimelinePanel();
    ASSERT_TRUE(mc_->setMainViewForTest(Tab::Timeline));
    const auto clip = mc_->getTimelineDoc().addClip(mc_->getTimelineDoc().getTracks().front().id, 0.0, 8.0, "Clip");
    Findings findings;
    std::set<std::string> seen;
    panel.openDrumMachine(clip);
    mc_->resized();
    walkRegions(findings, seen, " [drum machine open]");
    findings.expectOnlyKnownGaps();
}

TEST_F(KeyboardReachDialogs, EveryControlInEveryDialogIsAKeyboardStop) {
    Findings findings;
    const auto theme = synth::theme::builtInThemes().front();
    for (const auto& surface : dialogSurfaces()) {
        if (!surface.open)
            continue;
        SweepEnvironment env(theme);
        auto* window = surface.open(env);
        ASSERT_NE(window, nullptr) << surface.name;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
        findings.add(walkSurface(surface.name, *window, surface.name, [](juce::Component&) { return true; }));
    }
    findings.expectOnlyKnownGaps();
}

// Regression test for FRO1525: with the bottom panel closed the key opened it but put no ring on the transport bar,
// since the bar has no bounds until the slide lands.
TEST_F(KeyboardReachShell, TheFocusTransportBarKeyWorksWithTheBottomPanelClosedInEveryMainView) {
    auto& panel = mc_->getTimelinePanel();
    const juce::KeyPress key(juce::KeyPress::upKey,
                             juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    for (const Tab view : {Tab::Canvas, Tab::Mixer, Tab::MidiRemote}) {
        mc_->setMainViewForTest(view);
        if (mc_->isBottomDockConfiguredVisible())
            mc_->simulateToggleBottomPanelClick();
        synth::test::waitUntil([&] { return !mc_->isPanelSlideAnimatingForTest(); }, 2000);
        mc_->resized();
        ASSERT_FALSE(mc_->isBottomDockConfiguredVisible()) << "view " << (int)view;
        panel.getTopBarKeysForTest().leave();

        // The key reaches the window's own handler (nothing in the timeline holds focus).
        for (juce::Component* at = mc_.get(); at != nullptr; at = at->getParentComponent())
            if (at->keyPressed(key))
                break;
        synth::test::waitUntil(
            [&] { return panel.getTopBarKeysForTest().isActive() && !mc_->isPanelSlideAnimatingForTest(); }, 2000);
        const auto* ringed = panel.getTopBarKeysForTest().getRingedStop();
        EXPECT_TRUE(panel.getTopBarKeysForTest().isActive()) << "view " << (int)view;
        EXPECT_EQ(ringed, &panel.getTransportBar().getPlayStopButton()) << "view " << (int)view;
        EXPECT_TRUE(mc_->isBottomDockConfiguredVisible()) << "the key opened the panel, view " << (int)view;
    }
}

// Regression test for FRO1403: the transport bar had no key path from the canvas, the library, the mixer or the
// piano roll; only from inside the timeline, with Up from its track column.
TEST_F(KeyboardReachShell, TheFocusTransportBarKeyReachesTheTransportFromEveryRegion) {
    std::set<std::string> missing;
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer, Tab::MidiRemote}) {
        mc_->setMainViewForTest(view);
        if (view == Tab::Mixer) // a focused column, whose fader takes the plain arrows
            mc_->getBottomDock().getMixerPanel().keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
        const auto suffix = std::string(" [view ") + std::to_string((int)view) + "]";
        const auto found = regionsMissingTheTransportBar(suffix, [this, view] { mc_->setMainViewForTest(view); });
        missing.insert(found.begin(), found.end());
    }
    mc_->setMainViewForTest(Tab::Timeline); // false when it is already there
    auto& panel = mc_->getTimelinePanel();
    const auto clip = mc_->getTimelineDoc().addClip(mc_->getTimelineDoc().getTracks().front().id, 0.0, 8.0, "Clip");
    panel.openPianoRoll(clip);
    panel.getPianoRoll().toggleScalePanel();
    mc_->resized();
    const auto withRoll =
        regionsMissingTheTransportBar(" [piano roll open]", [this] { mc_->setMainViewForTest(Tab::Timeline); });
    missing.insert(withRoll.begin(), withRoll.end());
    for (const auto& region : missing)
        ADD_FAILURE() << "Cmd+Shift+Up does not reach the transport bar from " << region;

    // From a focused track row too, whose plain Up and Down step the rows.
    panel.closePianoRoll();
    mc_->resized();
    panel.getTopBarKeysForTest().leave();
    const juce::KeyPress key(juce::KeyPress::upKey,
                             juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    for (juce::Component* at = panel.getTrackHeaderAt(0); at != nullptr; at = at->getParentComponent())
        if (at->keyPressed(key))
            break;
    synth::test::waitUntil([&] { return panel.getTopBarKeysForTest().isActive(); }, 1000);
    EXPECT_TRUE(panel.getTopBarKeysForTest().isActive()) << "Cmd+Shift+Up from a track row";
}

namespace {
// The first part of `column` that takes the keyboard on a press (a bypass button, the colour dot), or null.
juce::Component* focusableStripPart(juce::Component& column) {
    for (auto* child : column.getChildren()) {
        if (child->isShowing() && child->getWantsKeyboardFocus() && child->isEnabled())
            return child;
        if (auto* inner = focusableStripPart(*child))
            return inner;
    }
    return nullptr;
}
// A point of `column` where a press lands on the column itself (nothing on top of it).
juce::Point<int> bareSpotOf(juce::Component& column) {
    for (int y = 4; y < column.getHeight(); y += 3)
        for (int x = 2; x < column.getWidth(); x += 3)
            if (column.getComponentAt(x, y) == &column)
                return {x, y};
    return {-1, -1};
}
} // namespace

// The keyboard-reach shell with the app's look and feel, as the reach sweep builds it.
class StripPressReach : public synth::test::keyboard_sweep::KeyboardDesktopShell {};

// Regression test for FRO1970: a strip kept its ring after a press on a control of another strip, or on its own
// control that took the keys, while no strip key acted on the ringed strip. Regression test for FRO2151: the pressed
// strip drew a ring. A press moves the keys and shows no ring; the next key acts there and shows it. Real presses
// through the window's peer.
TEST_F(StripPressReach, APressMovesTheKeysWithoutARingAndTheNextKeyRingsTheStripItActsOn) {
    // A real press through the window's peer, as test mode sends it (TestModeInput.h): JUCE's own dispatch runs, so the
    // pressed part takes focus if it wants it before the panel's listener hears the press.
    using synth::test::real_keys::deliver;
    using synth::test::real_keys::takeFocus;
    struct IgnoreWindowOrder { // the suite's windows are hidden behind the developer's own
        const bool previous = juce::ComponentPeer::ignoreWindowOrderForHitTests;
        IgnoreWindowOrder() { juce::ComponentPeer::ignoreWindowOrderForHitTests = true; }
        ~IgnoreWindowOrder() { juce::ComponentPeer::ignoreWindowOrderForHitTests = previous; }
    } ignoreWindowOrder;
    const auto click = [](juce::Component& target, juce::Point<int> local, juce::ModifierKeys mods = {}) {
        juce::String error;
        const bool sent = synth::testmode::click(target, local, synth::testmode::Button::left, 1, mods, error);
        synth::test::flushMessageQueue();
        return sent;
    };
    mc_->simulateAddAudioTrackClick();
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->ensureBottomDockOpen();
    mc_->getBottomDock().setActiveTab(Tab::Mixer);
    mc_->resized();
    auto& panel = mc_->getBottomDock().getMixerPanel();
    ASSERT_TRUE(synth::test::waitUntil(
        [&] {
            auto* column = panel.getStripColumnForTest(1);
            return panel.isShowing() && column != nullptr && column->getHeight() > 200; // the dock has slid open
        },
        3000));
    auto& first = *panel.getStripColumnForTest(0);
    auto& second = *panel.getStripColumnForTest(1);
    const auto rings = [&] { return std::pair{first.isKeyboardFocusRingShown(), second.isKeyboardFocusRingShown()}; };

    const auto pressShowsNoRing = [&](const char* what) {
        EXPECT_EQ(rings(), (std::pair{false, false})) << what << ": no ring after a press";
        EXPECT_FALSE(panel.isFocusedColumnOutlineShownForTest()) << what;
    };
    const auto anyKey = [&] { deliver(panel, juce::KeyPress(juce::KeyPress::F13Key)); };

    const auto bare = bareSpotOf(first);
    ASSERT_GE(bare.x, 0) << "a strip has bare space a press can land on: " << first.getWidth() << "x"
                         << first.getHeight() << " in a panel " << panel.getWidth() << "x" << panel.getHeight();
    // The window takes the keys first (a native window is made key by the system, not by a synthetic press).
    ASSERT_TRUE(takeFocus(panel)) << "this machine would not give a temporary window the keyboard";
    ASSERT_TRUE(click(first, bare));
    pressShowsNoRing("the bare strip");
    EXPECT_TRUE(first.isTrackSelectedForTest()) << "a press on the bare strip selects it";
    anyKey();
    EXPECT_EQ(rings(), (std::pair{true, false})) << "the next key rings the strip that has the keys";

    const auto secondBare = bareSpotOf(second);
    ASSERT_TRUE(click(second, secondBare, juce::ModifierKeys(juce::ModifierKeys::commandModifier)));
    EXPECT_TRUE(first.isTrackSelectedForTest()) << "a Cmd press on the bare strip adds it to the selection";
    EXPECT_TRUE(second.isTrackSelectedForTest());
    pressShowsNoRing("a Cmd press");
    anyKey();
    EXPECT_EQ(rings(), (std::pair{false, true}));

    auto& fader = first.getFaderForTest().getSlider();
    ASSERT_TRUE(click(fader, fader.getLocalBounds().getCentre()));
    pressShowsNoRing("the fader");
    EXPECT_TRUE(panel.hasKeyboardFocus(false));
    EXPECT_TRUE(first.isTrackSelectedForTest() && second.isTrackSelectedForTest())
        << "a press on a control of a selected strip keeps the set";
    const bool firstMuted = first.getMuteButtonForTest().getToggleState();
    ASSERT_TRUE(deliver(panel, juce::KeyPress('m', juce::ModifierKeys(), 'm')).handled);
    EXPECT_NE(first.getMuteButtonForTest().getToggleState(), firstMuted) << "M acts on the fader's strip";
    EXPECT_EQ(rings(), (std::pair{true, false})) << "and rings it, and only it";

    auto* own = focusableStripPart(second);
    ASSERT_NE(own, nullptr) << "a strip has a part that takes the keys (its name, colour dot or a bypass button)";
    ASSERT_TRUE(takeFocus(*own));
    synth::test::flushMessageQueue();
    EXPECT_EQ(rings(), (std::pair{false, false})) << "the part draws its own ring; no strip shows a second one";
    const bool secondMuted = second.getMuteButtonForTest().getToggleState();
    ASSERT_TRUE(deliver(*own, juce::KeyPress('m', juce::ModifierKeys(), 'm')).handled);
    EXPECT_NE(second.getMuteButtonForTest().getToggleState(), secondMuted) << "a strip key bubbles to the part's strip";
    EXPECT_TRUE(panel.hasKeyboardFocus(false)) << "and the strip takes the keys back";
    EXPECT_EQ(rings(), (std::pair{false, true})) << "so its ring shows on what the key acted on";

    // A press on the strip's name (a part that wants the keys for its rename, but is the strip's own surface) gives the
    // panel the keys, so the ring shows where they act.
    ASSERT_TRUE(click(first.getHeaderForTest(), first.getHeaderForTest().getLocalBounds().getCentre()));
    EXPECT_TRUE(panel.hasKeyboardFocus(false)) << "a press on the strip's header leaves the keys with the strip";
    pressShowsNoRing("the strip's name");
    anyKey();
    EXPECT_EQ(rings(), (std::pair{true, false}));

    // Direct and Master follow the same rule.
    auto* direct = panel.getDirectColumnForTest();
    auto* master = panel.getMasterColumnForTest();
    ASSERT_TRUE(direct != nullptr && master != nullptr);
    ASSERT_TRUE(click(*master, bareSpotOf(*master)));
    EXPECT_FALSE(master->isKeyboardFocusRingShown());
    anyKey();
    EXPECT_TRUE(master->isKeyboardFocusRingShown());
    if (direct->isShowing()) {
        ASSERT_TRUE(click(*direct, bareSpotOf(*direct)));
        EXPECT_FALSE(direct->isKeyboardFocusRingShown() || master->isKeyboardFocusRingShown());
        anyKey();
        EXPECT_TRUE(direct->isKeyboardFocusRingShown());
    }
}

// Real presses on the M buttons: the strip's place in the selection is read on mouse-down, before the button acts. M on
// a selected strip mutes every selected strip; M on any other selects it first and mutes it alone.
TEST_F(StripPressReach, APressOnMuteActsOnTheSelectionItLandsIn) {
    struct IgnoreWindowOrder { // the suite's windows are hidden behind the developer's own
        const bool previous = juce::ComponentPeer::ignoreWindowOrderForHitTests;
        IgnoreWindowOrder() { juce::ComponentPeer::ignoreWindowOrderForHitTests = true; }
        ~IgnoreWindowOrder() { juce::ComponentPeer::ignoreWindowOrderForHitTests = previous; }
    } ignoreWindowOrder;
    const auto click = [](juce::Component& target, juce::ModifierKeys mods = {}) {
        juce::String error;
        const bool sent = synth::testmode::click(target, target.getLocalBounds().getCentre(),
                                                 synth::testmode::Button::left, 1, mods, error);
        synth::test::flushMessageQueue();
        return sent;
    };
    mc_->newPatchForTest();
    for (int i = 0; i < 3; ++i)
        mc_->simulateAddAudioTrackClick();
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->ensureBottomDockOpen();
    mc_->getBottomDock().setActiveTab(Tab::Mixer);
    mc_->resized();
    auto& panel = mc_->getBottomDock().getMixerPanel();
    ASSERT_TRUE(synth::test::waitUntil(
        [&] {
            auto* column = panel.getStripColumnForTest(2);
            return panel.isShowing() && column != nullptr && column->getHeight() > 200;
        },
        3000));
    const auto strip = [&](int i) -> synth::ui::MixerColumnComponent& { return *panel.getStripColumnForTest(i); };
    const auto muted = [&](int i) { return strip(i).getMuteButtonForTest().getToggleState(); };

    ASSERT_TRUE(click(strip(0).getHeaderForTest()));
    ASSERT_TRUE(click(strip(1).getHeaderForTest(), juce::ModifierKeys(juce::ModifierKeys::commandModifier)));
    ASSERT_TRUE(click(strip(1).getMuteButtonForTest()));
    EXPECT_TRUE(muted(0) && muted(1));
    EXPECT_FALSE(muted(2));
    EXPECT_TRUE(strip(0).isTrackSelectedForTest() && strip(1).isTrackSelectedForTest()) << "the set is kept";

    ASSERT_TRUE(click(strip(2).getMuteButtonForTest()));
    EXPECT_TRUE(muted(2));
    EXPECT_TRUE(muted(0) && muted(1)) << "the old set is left as it was";
    EXPECT_TRUE(strip(2).isTrackSelectedForTest());
    EXPECT_FALSE(strip(0).isTrackSelectedForTest() || strip(1).isTrackSelectedForTest());
}

// ---------------------------------------------------------------------------------------------------------------------
// Bare L toggles the loop from every focus region, the way Space plays from every region: Loop is the General command
// transportToggleLoop, which MainComponent dispatches for any key no focused surface claimed. A focused text field
// takes the letter first, so typing an L never touches the loop.

namespace global_loop_key {

const juce::KeyPress kBareL('l', juce::ModifierKeys(), 'l');

class ClickCounter : public juce::Button::Listener {
public:
    void buttonClicked(juce::Button*) override { ++clicks; }
    int clicks = 0;
};

// The key walks up the parent chain from `start`, each keyPressed in turn, as the window delivers it.
void pressFrom(juce::Component& start, const juce::KeyPress& key) {
    for (auto* at = &start; at != nullptr; at = at->getParentComponent())
        if (at->keyPressed(key))
            break;
    // The key posts the command, and the command posts the loop button's click behind the first marker: one flush each.
    synth::test::flushMessageQueue();
    synth::test::flushMessageQueue();
}

// The first editable text field under `root` whose own and every ancestor's visibility is on (a headless window is not
// on the desktop, so isShowing() is false for everything).
juce::TextEditor* firstVisibleTextField(juce::Component& root) {
    for (auto* child : root.getChildren()) {
        if (!child->isVisible())
            continue;
        if (auto* field = dynamic_cast<juce::TextEditor*>(child); field != nullptr && !field->isReadOnly())
            return field;
        if (auto* inner = firstVisibleTextField(*child))
            return inner;
    }
    return nullptr;
}

} // namespace global_loop_key

class GlobalLoopKey : public KeyboardReachFixture {
protected:
    void SetUp() override {
        KeyboardReachFixture::SetUp();
        mc_->getTimelinePanel().getTransportBar().getLoopButton().addListener(&counter_);
    }
    void TearDown() override {
        mc_->getTimelinePanel().getTransportBar().getLoopButton().removeListener(&counter_);
        KeyboardReachFixture::TearDown();
    }
    global_loop_key::ClickCounter counter_;
};

// Regression test for AGE182: L toggled the loop only while the timeline panel had focus, because it was a timeline
// surface key; from the graph, the mixer or the library nothing happened.
TEST_F(GlobalLoopKey, BareLTogglesTheLoopOnceFromEveryRegionInEveryMainView) {
    std::set<std::string> missing;
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer, Tab::MidiRemote}) {
        mc_->setMainViewForTest(view);
        mc_->resized();
        for (const auto& region : openRegions()) {
            mc_->setMainViewForTest(view);
            if (!region.isCurrentlyOpen() && region.open)
                region.open();
            mc_->resized();
            const int before = counter_.clicks;
            global_loop_key::pressFrom(*region.root, global_loop_key::kBareL);
            if (counter_.clicks != before + 1)
                missing.insert((region.id + " [view " + juce::String((int)view) + "] clicks " +
                                juce::String(counter_.clicks - before))
                                   .toStdString());
        }
    }
    for (const auto& region : missing)
        ADD_FAILURE() << "bare L did not toggle the loop exactly once from " << region;
}

TEST_F(GlobalLoopKey, TypingLInATextFieldTypesTheLetterAndLeavesTheLoopAlone) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->resized();
    auto* field = global_loop_key::firstVisibleTextField(mc_->getLibrarySidebarForTest());
    ASSERT_NE(field, nullptr) << "the library shows its search field";
    field->setText({}, false);
    const int before = counter_.clicks;
    global_loop_key::pressFrom(*field, global_loop_key::kBareL);
    EXPECT_EQ(counter_.clicks, before) << "the field took the letter";
    EXPECT_EQ(field->getText(), "l");
}

// Rebinding the one Loop action moves the key everywhere: the old L stops, the new key works from the canvas.
TEST_F(GlobalLoopKey, ARebindMovesTheGlobalKey) {
    auto& shortcuts = mc_->getShortcutManager();
    const auto original = shortcuts.getBinding("transportToggleLoop");
    const juce::KeyPress bareK('k', juce::ModifierKeys(), 'k');
    ASSERT_TRUE(shortcuts.getConflictingAction("transportToggleLoop", bareK).isEmpty());
    shortcuts.setBinding("transportToggleLoop", bareK);
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->resized();
    const int before = counter_.clicks;
    global_loop_key::pressFrom(*mc_, global_loop_key::kBareL);
    EXPECT_EQ(counter_.clicks, before);
    global_loop_key::pressFrom(*mc_, bareK);
    EXPECT_EQ(counter_.clicks, before + 1);
    shortcuts.setBinding("transportToggleLoop", original);
}

namespace {

// The keyboard-reach shell, so the mixer panel holds real keyboard focus as it does in the app.
class MixerTopBarTabReach : public synth::test::keyboard_sweep::KeyboardDesktopShell {
protected:
    void openMixer() {
        mc_->simulateAddAudioTrackClick();
        mc_->setMainViewForTest(Tab::Canvas);
        mc_->ensureBottomDockOpen();
        mc_->getBottomDock().setActiveTab(Tab::Mixer);
        mc_->resized();
        panel_ = &mc_->getBottomDock().getMixerPanel();
        ASSERT_TRUE(synth::test::waitUntil(
            [&] {
                auto* column = panel_->getStripColumnForTest(0);
                return panel_->isShowing() && column != nullptr && column->getHeight() > 200;
            },
            3000));
        ASSERT_TRUE(synth::test::real_keys::takeFocus(*panel_))
            << "this machine would not give the window the keyboard";
    }
    synth::ui::KeyRing& ring() { return panel_->getTopBarRingForTest(); }
    synth::ui::MixerPanelComponent* panel_ = nullptr;
};

const juce::KeyPress kTabKey(juce::KeyPress::tabKey, juce::ModifierKeys::noModifiers, 0);
const juce::KeyPress kShiftTabKey(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
const juce::KeyPress kRightKey(juce::KeyPress::rightKey, juce::ModifierKeys::noModifiers, 0);

} // namespace

// Regression test for FRO2464: Tab walked every top-bar button one by one; the top bar is one Tab stop now (the
// painted ring), the arrows move inside it, the next Tab leaves for the next region, and Shift+Tab steps back.
TEST_F(MixerTopBarTabReach, TabEntersTheTopBarOnceAndTheArrowsMoveInsideIt) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    auto& toolbar = panel_->getToolbarForTest();

    ASSERT_FALSE(ring().isActive());
    EXPECT_TRUE(panel_->keyPressed(kTabKey)) << "Tab on the root enters the top bar";
    ASSERT_TRUE(ring().isActive());
    const auto stops = ring().getStops();
    ASSERT_GT(stops.size(), 4u);
    EXPECT_EQ(ring().getRingedStop(), stops.front()) << "on the first stop";
    EXPECT_TRUE(panel_->hasKeyboardFocus(false)) << "the root keeps the keyboard; the ring is painted";

    // Right walks the toolbar's section toggles in reading order, then the rest of the bar.
    std::vector<juce::Component*> walked{ring().getRingedStop()};
    for (size_t i = 1; i < stops.size(); ++i) {
        ASSERT_TRUE(panel_->keyPressed(kRightKey));
        walked.push_back(ring().getRingedStop());
    }
    EXPECT_EQ(walked, stops) << "the arrows reach every stop Tab used to walk, in the same order";
    for (const auto section :
         {synth::ui::MixerSection::Inserts, synth::ui::MixerSection::Sends, synth::ui::MixerSection::Eq})
        EXPECT_NE(std::find(stops.begin(), stops.end(), &toolbar.getSectionToggle(section)), stops.end());
    for (auto* button : {static_cast<juce::Component*>(&toolbar.getResetMetersButtonForTest()),
                         static_cast<juce::Component*>(&toolbar.getAddBusButtonForTest())})
        EXPECT_NE(std::find(stops.begin(), stops.end(), button), stops.end()) << button->getName();

    EXPECT_FALSE(panel_->keyPressed(kTabKey)) << "the second Tab is not the panel's: the region cycle moves on";
    EXPECT_FALSE(ring().isActive()) << "and the ring is off, so the bar is one stop however many buttons it holds";
}

TEST_F(MixerTopBarTabReach, ShiftTabFromTheRingReturnsToTheRootAndFromTheRootLeavesBackwards) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    ASSERT_TRUE(panel_->keyPressed(kTabKey));
    ASSERT_TRUE(ring().isActive());

    EXPECT_TRUE(panel_->keyPressed(kShiftTabKey)) << "Shift+Tab from the ring is the panel's";
    EXPECT_FALSE(ring().isActive());
    EXPECT_TRUE(panel_->hasKeyboardFocus(false)) << "back on the panel root";

    EXPECT_FALSE(panel_->keyPressed(kShiftTabKey)) << "Shift+Tab from the root leaves for the previous region";
    EXPECT_FALSE(ring().isActive()) << "without entering the bar";
}

TEST_F(MixerTopBarTabReach, ATabInTheRealEventPathEntersTheBarThenLeavesTheMixer) {
    ASSERT_NO_FATAL_FAILURE(openMixer());
    using synth::test::real_keys::deliver;
    EXPECT_TRUE(deliver(*panel_, kTabKey).handled);
    EXPECT_TRUE(ring().isActive()) << "the first Tab, through the window's own dispatch, rings the bar";
    EXPECT_TRUE(panel_->hasKeyboardFocus(false));

    const auto second = deliver(*panel_, kTabKey);
    EXPECT_FALSE(ring().isActive());
    EXPECT_TRUE(second.handled) << "the region cycle took the second Tab";
    EXPECT_NE(second.handledBy.getComponent(), panel_);
    EXPECT_FALSE(panel_->hasKeyboardFocus(true)) << "focus is in the next region now";
}
