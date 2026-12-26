// KeyStandardsSweepTests.cpp -- the app's key standards hold on every focusable control of every keyboard focus region
// and every dialog. Each control is given real keyboard focus and keys are delivered the way the operating system does
// (RealKeyDelivery.h: the window's peer, key listeners then keyPressed up the parents), never by calling keyPressed on
// a component. Regions come from a real MainComponent's FocusRegionRegistry (each main view in turn, a piano roll and a
// drum machine open on a clip), dialogs from the theme sweep registry, so a new surface is swept without being listed.
//
// Per control (docs/control/shortcuts.md, docs/development/accessibility.md):
//  - Space reaches the transport (the main window: the togglePlayback command fires; a tool window: the app received
//    the key; a modal prompt keeps it, as the shortcut relay rules say) and opens no menu or popup. A text editor keeps
//    Space for typing and is skipped. A focused button that presses itself on Space and consumes it (the accessibility
//    doc's Space on a focused button rule) is not a gap.
//  - Cmd+Z reaches the app's undo (a no-op step is put on the undo stack first and must be undone; a dialog must hand
//    the key to the app, except a modal prompt). A text editor keeps its own undo and is skipped, and so is the
//    Controllers panel, whose Cmd+Z undoes the controller edits (shortcuts.md).
//  - Return activates a button (its click handler, swapped for a counter for the length of the check, runs once) and
//    opens a combo box's menu. Other controls are skipped. The menu appears touching the control: its screen rectangle
//    meets the control's, widened by kMenuReach px.
//  - Escape closes the topmost popup the control opened. In a dialog it then closes the dialog (a text field keeps
//    Escape for its own editing and is skipped).
// A failure prints "<region id or dialog name> / <control>: <what>"; a control is named by its class and title, button
// text or component id, with digits written as '#'. A gap that is known and ticketed lives in kKnownGaps; the list may
// only shrink. A control that cannot take keyboard focus here is listed in the output and not judged.
#include "../../App/MainComponent/MainComponentTestFixture.h"
#include "../../TestSettingsHelpers.h"
#include "../Theme/ThemeSweep/ThemeSweepSurfaces.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "KeyboardReachFixture.h"
#include "KeyboardSweepShell.h"
#include "PopupTestCleanup.h"
#include "RealKeyDelivery.h"
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/ShortcutScope.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/ClipLoopPreview.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#if defined(__GNUG__)
#include <cxxabi.h>
#endif
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <typeinfo>

using namespace synth::test::keyboard_sweep;
using namespace synth::test::real_keys;
using synth::test::theme_sweep::dialogSurfaces;
using synth::test::theme_sweep::SweepEnvironment;
using Tab = synth::ui::BottomDockComponent::Tab;

namespace {

using synth::test::GapPlatform;

const std::vector<KnownGap> kKnownGaps = {};

constexpr int kMenuReach = 6; // how far from a control a menu it opened may start and still touch it

bool isTextEditorPart(juce::Component& c) {
    return dynamic_cast<juce::TextEditor*>(&c) != nullptr ||
           c.findParentComponentOfClass<juce::TextEditor>() != nullptr;
}

class Findings : public SweepFindings {
public:
    Findings()
        : SweepFindings("key standards", kKnownGaps) {}
};

// What "the key reached the app" means on a surface, and what the surface should do with it.
struct AppProbe {
    std::function<void()> beforeSpace;
    std::function<bool()> spaceReached;
    std::function<void()> afterSpace;
    std::function<void()> beforeUndo;
    std::function<bool()> undoReached;
    bool expectApp = true; // false: a modal prompt keeps Space and Cmd+Z
    bool undoToApp = true; // false: Cmd+Z is routed to a history of its own (the Controllers panel's edit history)
};

struct NoopStep : juce::UndoableAction {
    bool perform() override { return true; }
    bool undo() override { return true; }
};

std::string whoTook(const Delivery& d) {
    if (d.handledBy != nullptr)
        return "taken by " + describe(*d.handledBy);
    return d.handled ? "taken by a component that is gone" : "not handled";
}

void checkSpace(Findings& f, const std::string& surface, juce::Component& control, const AppProbe& app) {
    if (isTextEditorPart(control) || !takeFocus(control))
        return;
    app.beforeSpace();
    DesktopWatch watch;
    juce::Component::SafePointer<juce::Component> self(&control);
    const auto delivery = deliver(control, kSpace);
    const bool reached = synth::test::waitUntil(app.spaceReached, app.expectApp ? 1000 : 20, 5);
    if (self == nullptr) { // the press rebuilt the surface and took the control with it
        app.afterSpace();
        return;
    }
    // A focused button presses itself on Space and consumes it (SpaceClaimingButton, accessibility.md): not a gap.
    const bool buttonClaimed = dynamic_cast<juce::Button*>(&control) != nullptr && delivery.handledBy == &control;
    if (app.expectApp && !reached && !buttonClaimed)
        f.add(surface, describe(control), "Space does not reach the transport", whoTook(delivery));
    if (!app.expectApp && reached)
        f.add(surface, describe(control), "Space reached the app from a modal prompt");
    // A button that opens a popover (Metronome Options) is activated by its own Space: that is what the key is for, so
    // only a menu or popup from a control that did not claim the key is a finding. The call-out it opened holds the
    // modal state and the keyboard, so it is closed either way before the next control.
    if (!watch.opened().empty() && !buttonClaimed)
        f.add(surface, describe(control), "Space opened a menu or popup");
    closeMenus();
    synth::test::closeOpenPopups();
    app.afterSpace();
}

void checkUndo(Findings& f, const std::string& surface, juce::Component& control, const AppProbe& app) {
    if (!app.undoToApp || isTextEditorPart(control) || !takeFocus(control))
        return;
    app.beforeUndo();
    juce::Component::SafePointer<juce::Component> self(&control);
    const auto delivery = deliver(control, kUndo);
    const bool reached = synth::test::waitUntil(app.undoReached, app.expectApp ? 1000 : 20, 5);
    if (self == nullptr)
        return;
    if (app.expectApp && !reached)
        f.add(surface, describe(control), "Cmd+Z does not reach the app's undo", whoTook(delivery));
    if (!app.expectApp && reached)
        f.add(surface, describe(control), "Cmd+Z reached the app from a modal prompt");
}

// Return on a combo box: the menu opens, touches the control and the next Escape closes it.
//
// Whether Return reached the combo is read at once: JUCE sets isPopupActive() inside the key handler and only then
// posts the popup window. The window itself is waited for, to a long ceiling that costs nothing when it shows early. A
// popup that was shown and is already gone (JUCE dismisses a menu on its own when the process is not the foreground
// one, which a loaded Windows runner is for a moment, and one slow pump slice runs the show and the dismissal together)
// leaves isPopupActive() false and no window to measure: it is not a Return that failed, so its position is not judged.
void checkComboReturn(Findings& f, const std::string& surface, juce::ComboBox& combo) {
    constexpr int kMenuWaitMs = 5000;
    DesktopWatch watch;
    deliver(combo, kReturn);
    if (!combo.isPopupActive() && watch.opened().empty()) {
        f.add(surface, describe(combo), "Return does not open its menu");
        return;
    }
    synth::test::waitUntil([&] { return !watch.opened().empty() || !combo.isPopupActive(); }, kMenuWaitMs, 5);
    const auto menus = watch.opened();
    // A menu is kept inside its display, so a control on or past the screen's edge (a small CI display under a 1400 x
    // 900 window) gets it moved: only judge where the control is fully on screen.
    const auto onScreen =
        juce::Desktop::getInstance().getDisplays().getTotalBounds(true).contains(combo.getScreenBounds());
    if (!menus.empty() && !onScreen)
        std::cout << "[ key standards ] menu position not judged, control is off the display: " << surface << " / "
                  << describe(combo) << "\n";
    if (!menus.empty() && onScreen) {
        const auto control = combo.getScreenBounds().expanded(kMenuReach);
        bool touches = false;
        for (auto* menu : menus)
            touches = touches || menu->getScreenBounds().intersects(control);
        if (!touches)
            f.add(surface, describe(combo), "its menu does not appear next to it");
    }
    deliver(combo, kEscape);
    const bool closed =
        synth::test::waitUntil([&] { return !combo.isPopupActive() && watch.opened().empty(); }, 5000, 5);
    if (!closed)
        f.add(surface, describe(combo), "Escape does not close its menu");
    closeMenus();
    combo.hidePopup();
}

// Return on a button: its click handler runs once. The handler is swapped for a counter, so Save, Open and the like
// never run, and the toggle state is put back.
void checkButtonReturn(Findings& f, const std::string& surface, juce::Button& button) {
    const auto saved = button.onClick;
    const bool toggled = button.getToggleState();
    int clicks = 0;
    button.onClick = [&clicks] { ++clicks; };
    DesktopWatch watch;
    juce::Component::SafePointer<juce::Button> alive(&button);
    const auto delivery = deliver(button, kReturn);
    synth::test::waitUntil([&] { return clicks > 0 || alive == nullptr; }, 200, 5);
    if (alive == nullptr)
        return; // a listener rebuilt the surface and took the button with it: it was activated
    button.onClick = saved;
    button.setToggleState(toggled, juce::dontSendNotification);
    if (clicks != 1)
        f.add(surface, describe(button), clicks == 0 ? "Return does not activate it" : "Return activates it twice",
              std::string("key ") + (delivery.handled ? "handled by " : "not handled; ") +
                  (delivery.handledBy != nullptr ? describe(*delivery.handledBy) : "nobody") + ", started at " +
                  (delivery.origin != nullptr ? describe(*delivery.origin) : "nothing"));
    if (!watch.opened().empty())
        closeMenus();
}

void checkReturn(Findings& f, const std::string& surface, juce::Component& control) {
    auto* combo = dynamic_cast<juce::ComboBox*>(&control);
    auto* button = dynamic_cast<juce::Button*>(&control);
    if ((combo == nullptr && button == nullptr) || !control.isEnabled() || !takeFocus(control))
        return;
    if (combo != nullptr)
        checkComboReturn(f, surface, *combo);
    else
        checkButtonReturn(f, surface, *button);
}

void checkControl(Findings& f, const std::string& surface, juce::Component& control, const AppProbe& app) {
    // A key can rebuild the surface (an undo rebuilds the mixer columns), so the control may be gone after any step.
    juce::Component::SafePointer<juce::Component> alive(&control);
    checkSpace(f, surface, control, app);
    if (alive == nullptr)
        return;
    checkUndo(f, surface, control, app);
    if (alive == nullptr)
        return;
    checkReturn(f, surface, control);
}

// Counts the app commands that fire.
class CommandCounter : public juce::ApplicationCommandManagerListener {
public:
    void applicationCommandInvoked(const juce::ApplicationCommandTarget::InvocationInfo& info) override {
        if (!muted)
            ++counts[info.commandID];
    }
    void applicationCommandListChanged() override {}
    std::map<int, int> counts;
    bool muted = false;
};

class KeyStandardsShell : public KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ != nullptr)
            mc_->getCommandManager().addListener(&commands_);
    }
    void TearDown() override {
        if (mc_ != nullptr)
            mc_->getCommandManager().removeListener(&commands_);
        KeyboardDesktopShell::TearDown();
    }

    AppProbe mainProbe() {
        auto& um = mc_->getUndoManager();
        AppProbe app;
        app.beforeSpace = [this] { commands_.counts.clear(); };
        app.spaceReached = [this] { return commands_.counts[AppCommands::togglePlayback] > 0; };
        app.afterSpace = [this] {
            if (commands_.counts[AppCommands::togglePlayback] == 0)
                return;
            commands_.muted = true; // put the transport back
            mc_->getCommandManager().invokeDirectly(AppCommands::togglePlayback, false);
            synth::test::flushMessageQueue();
            commands_.muted = false;
        };
        app.beforeUndo = [&um] {
            um.getUndoManager().beginNewTransaction();
            um.getUndoManager().perform(new NoopStep());
        };
        app.undoReached = [&um] { return um.canRedo(); };
        return app;
    }

    void checkRegions(Findings& findings, const std::string& suffix) {
        const auto& registry = mc_->getFocusRegionsForTest();
        auto app = mainProbe();
        for (const auto& region : openRegions()) {
            app.undoToApp = region.id != "midiRemote"; // its Cmd+Z undoes the controller edits (shortcuts.md)
            const auto id = region.id;
            const auto surface = (id + suffix).toStdString();
            std::vector<juce::Component::SafePointer<juce::Component>> controls;
            for (auto* c : synth::ui::focusableDescendants(*region.root)) {
                const auto* owner = registry.regionContaining(c);
                if (owner != nullptr && owner->id == id)
                    controls.emplace_back(c);
            }
            findings.walked(surface, controls.size());
            for (auto& control : controls) {
                if (control == nullptr)
                    continue;
                if (!takeFocus(*control)) {
                    findings.unfocusable(surface + " / " + describe(*control));
                    continue;
                }
                checkControl(findings, surface, *control, app);
            }
        }
    }

    void checkScenes(Findings& findings) {
        const auto firstTrack = mc_->getTimelineDoc().getTracks().front().id;
        mc_->getTimelinePanel().selectTracks({firstTrack}, firstTrack);
        mc_->getTimelinePanel().toggleSidePane(true);
        for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer, Tab::MidiRemote}) {
            mc_->setMainViewForTest(view);
            checkRegions(findings, "");
        }
        auto& panel = mc_->getTimelinePanel();
        mc_->setMainViewForTest(Tab::Timeline);
        const auto clip = mc_->getTimelineDoc().addClip(firstTrack, 0.0, 8.0, "Clip");
        panel.openPianoRoll(clip);
        panel.getPianoRoll().toggleScalePanel();
        mc_->resized();
        checkRegions(findings, " [piano roll open]");
        panel.closePianoRoll();
        panel.openDrumMachine(clip);
        mc_->resized();
        checkRegions(findings, " [drum machine open]");
        panel.closeDrumMachine();
        mc_->resized();
    }

    CommandCounter commands_;
};

class KeyStandardsDialogs : public KeyboardReachDialogFixture {};

} // namespace

TEST_F(KeyStandardsShell, SpaceReturnEscapeAndUndoWorkOnEveryControlOfEveryRegion) {
    Findings findings;
    checkScenes(findings);
    findings.expectOnlyKnownGaps();
}

TEST_F(KeyStandardsDialogs, SpaceReturnEscapeAndUndoWorkOnEveryControlOfEveryDialog) {
    Findings findings;
    const auto theme = synth::theme::builtInThemes().front();
    for (const auto& surface : dialogSurfaces()) {
        if (!surface.open)
            continue;
        size_t stopCount = 1;
        // One environment per stop: Escape closes the dialog, and each stop starts with no keys received.
        for (size_t stop = 0; stop < stopCount; ++stop) {
            SweepEnvironment env(theme);
            auto* window = surface.open(env);
            ASSERT_NE(window, nullptr) << surface.name;
            synth::test::flushMessageQueue();
            auto stops = synth::ui::focusableDescendants(*window);
            if (stops.empty())
                stops.push_back(window);
            stopCount = stops.size();
            auto* control = stops[stop];
            findings.walked(surface.name, stop == 0 ? stopCount : 0);
            if (!takeFocus(*control)) {
                findings.unfocusable(surface.name + " / " + describe(*control));
                continue;
            }
            AppProbe app;
            app.expectApp = surface.relaysAppShortcuts;
            app.beforeSpace = [&env] { env.appKeys().clear(); };
            app.spaceReached = [&env] { return !env.appKeys().empty(); };
            app.afterSpace = [] {};
            app.beforeUndo = [&env] { env.appKeys().clear(); };
            app.undoReached = [&env] { return !env.appKeys().empty(); };
            juce::Component::SafePointer<juce::Component> dialog(window);
            checkControl(findings, surface.name, *control, app);
            if (dialog == nullptr || !takeFocus(*control))
                continue;
            if (isTextEditorPart(*control))
                continue; // a text field keeps Escape for its own editing
            const auto escape = deliver(*control, kEscape);
            synth::test::waitUntil([&] { return dialog == nullptr || !dialog->isVisible(); }, 500, 5);
            if (dialog != nullptr && dialog->isVisible())
                findings.add(surface.name, describe(*control), "Escape does not close the dialog", whoTook(escape));
        }
    }
    findings.expectOnlyKnownGaps();
}

// ---------------------------------------------------------------------------------------------------------------------
// Hidden timeline:  a key that acts on the closed timeline says so (bug kind hidden-but-plays). With the timeline
// closed the transport bar is off screen, so Loop, Record and Metronome change state nobody can see, and the
// timeline-only keys (snap grid, track step) do nothing at all: each answers with a toast over the canvas whose action
// opens the timeline. Keys are delivered the way the window does (RealKeyDelivery.h). The walk covers every command of
// the Transport and Timeline categories, so a new row has to be classified here before it ships.

namespace {

class HiddenTimelineToast : public KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ == nullptr)
            return;
        if (mc_->isBottomDockConfiguredVisible())
            mc_->toggleBottomPanelFromShortcut();
        mc_->getAudioEngine().getTransport().setLoop(0.0, 8.0, false); // a loop range, so Loop can switch on
        mc_->resized();
        for (auto* child : mc_->getChildren())
            if (toast_ == nullptr)
                toast_ = dynamic_cast<synth::ui::ToastComponent*>(child);
    }

    synth::ui::ToastComponent& toast() { return *toast_; }

    // The key of an action; an action with no default key (the track step) is given a free chord for the run.
    juce::KeyPress keyFor(const juce::String& actionId) {
        auto& shortcuts = mc_->getShortcutManager();
        auto key = shortcuts.getBinding(actionId);
        if (key.isValid())
            return key;
        for (int i = 0; i < 12; ++i) {
            const juce::KeyPress candidate(juce::KeyPress::F1Key + i,
                                           juce::ModifierKeys(juce::ModifierKeys::ctrlModifier |
                                                              juce::ModifierKeys::altModifier |
                                                              juce::ModifierKeys::shiftModifier),
                                           0);
            if (shortcuts.getConflictingAction(actionId, candidate).isEmpty()) {
                shortcuts.setBinding(actionId, candidate);
                temporaryBindings_.push_back(actionId);
                return candidate;
            }
        }
        return {};
    }

    void releaseTemporaryBindings() {
        for (const auto& actionId : temporaryBindings_)
            mc_->getShortcutManager().setBinding(actionId, juce::KeyPress());
        temporaryBindings_.clear();
    }

    void TearDown() override {
        if (mc_ != nullptr)
            releaseTemporaryBindings();
        KeyboardDesktopShell::TearDown();
    }

    // Presses `key` from the graph canvas and returns what the toast says afterwards, empty when none is shown.
    juce::String pressAndRead(const juce::KeyPress& key) {
        toast().dismissNow();
        // The canvas takes the key when it can; with it out of the main area the window's own root gets it.
        juce::Component& target = takeFocus(mc_->getGraphEditor())
                                      ? static_cast<juce::Component&>(mc_->getGraphEditor())
                                      : static_cast<juce::Component&>(*mc_);
        deliver(target, key);
        synth::test::flushMessageQueue(); // the click, then the toast queued behind it
        toast().finishMotionForTest();
        releaseTemporaryBindings();
        return toast().isToastShown() ? toast().getMessageForTest() : juce::String();
    }

    std::vector<juce::String> temporaryBindings_;
    synth::ui::ToastComponent* toast_ = nullptr;
};

juce::Button& toggleButton(MainComponent& mc, const juce::String& action) {
    auto& bar = mc.getTimelinePanel().getTransportBar();
    if (action == "transportToggleLoop")
        return bar.getLoopButton();
    if (action == "transportRecord")
        return bar.getRecordButton();
    return bar.getMetronomeButton();
}

// What the toggle says now: Loop's light follows the transport on the next poll, so its own state is read there.
bool stateOf(MainComponent& mc, const juce::String& action) {
    if (action == "transportToggleLoop")
        return mc.getAudioEngine().getTransport().getDocumentState().loopEnabled;
    return toggleButton(mc, action).getToggleState();
}

// Every command of the two categories is one of: a toggle of a control on the bar (says "<word> on" or "<word> off"), a
// timeline-only command (says the timeline is closed), or one of the plain transport moves that need no sentence.
const std::map<std::string, std::string> kToggles = {
    {"transportToggleLoop", "Loop"}, {"transportRecord", "Record"}, {"transportToggleMetronome", "Metronome"}};
const std::set<std::string> kPlainTransportMoves = {
    "togglePlayback", "transportPlay", "transportStop", "setSongKey", "transportMetronomeOptions",
    "transportReturnToStart", "transportNudgeBackBeat", "transportNudgeForwardBeat", "transportNudgeBackBar",
    "transportNudgeForwardBar", "transportJumpToLoopStart", "transportJumpToLoopEnd", "transportJumpToNextMarker",
    "transportJumpToPreviousMarker",
    // Each says what it did in its own sentence ("Punch on: bars 3 to 4"); PunchCommandsTest pins the wording.
    "transportTogglePunch", "transportPunchToLoop", "transportPunchToSelection", "transportClearPunch",
    // Opens the timeline itself, like setSongKey.
    "transportEditTempoAtPlayhead", "transportToggleTempoLane",
    // Each says what it did on a closed timeline: TheTapAndCycleKeysSayWhatTheyDidOnAClosedTimeline.
    "transportTapTempo", "transportCycleTimeDisplay"};

bool isTimelineOnly(const std::string& category, const std::string& actionId) {
    return category == "Timeline" || actionId == "selectNextTrack" || actionId == "selectPreviousTrack";
}

} // namespace

TEST_F(HiddenTimelineToast, EveryTransportAndTimelineCommandIsClassifiedAndAnswersOnAClosedTimeline) {
    ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
    int toggles = 0, timelineOnly = 0, plain = 0;
    for (const auto& spec : mc_->getCommandTableForTest()) {
        const std::string category = spec.category != nullptr ? spec.category : "";
        const std::string actionId = spec.actionId != nullptr ? spec.actionId : "";
        if (category != "Transport" && category != "Timeline" && !isTimelineOnly(category, actionId))
            continue;
        SCOPED_TRACE(actionId);
        if (kToggles.count(actionId) != 0) {
            ++toggles;
            const juce::String word = kToggles.at(actionId);
            const auto key = keyFor(actionId);
            ASSERT_TRUE(key.isValid());
            // Two presses: each toast names the state the press left, whichever way it started. (A headless run has
            // no audio thread, so Loop and Record may refuse; the toast then says "off", as the control does.)
            for (int press = 0; press < 2; ++press) {
                const auto message = pressAndRead(key);
                EXPECT_EQ(message, word + (stateOf(*mc_, actionId) ? " on" : " off")) << "press " << press;
                EXPECT_EQ(toast().getActionButton().getButtonText(), "Show timeline");
            }
        } else if (isTimelineOnly(category, actionId)) {
            ++timelineOnly;
            const auto key = keyFor(actionId);
            ASSERT_TRUE(key.isValid());
            // The key acts on the closed timeline and the toast says what it did; a track step with no track to
            // land on says nothing but the status bar's line.
            const auto message = pressAndRead(key);
            EXPECT_FALSE(message.contains("is closed"));
            if (actionId.rfind("snap", 0) == 0)
                EXPECT_TRUE(message.startsWith("Grid: ")) << message;
            else if (mc_->getTimelinePanel().getTrackHeaderCount() > 0)
                EXPECT_TRUE(message.startsWith("Track: ")) << message;
            if (message.isNotEmpty())
                EXPECT_EQ(toast().getActionButton().getButtonText(), "Show timeline");
        } else if (kPlainTransportMoves.count(actionId) != 0) {
            ++plain;
        } else {
            ADD_FAILURE() << "unclassified " << category << " command '" << actionId
                          << "': add it to kToggles (a state on the closed bar says what it did), the timeline-only "
                             "commands, or kPlainTransportMoves (with the reason it needs no sentence)";
        }
    }
    EXPECT_EQ(toggles, 3);
    EXPECT_GE(timelineOnly, 20); // the snap grid values and cycle, and the two track steps
    EXPECT_EQ(plain, (int)kPlainTransportMoves.size());
}

TEST_F(HiddenTimelineToast, TheTapAndCycleKeysSayWhatTheyDidOnAClosedTimeline) {
    EXPECT_EQ(pressAndRead(keyFor("transportCycleTimeDisplay")), "Time display: Minutes and seconds");
    double nowMs = 10000.0;
    mc_->getTimelinePanel().getTransportBar().setTapClockForTest([&nowMs] { return nowMs; });
    EXPECT_EQ(pressAndRead(keyFor("transportTapTempo")), "") << "one tap is no tempo";
    nowMs += 600.0;
    EXPECT_EQ(pressAndRead(keyFor("transportTapTempo")), "Tempo 100.0 BPM");
}

// Regression test for FRO2699: no command waits for the timeline to open before it works (a closed timeline once
// greyed the snap grid rows and the track steps and the key said it was closed).
TEST_F(HiddenTimelineToast, NoCommandIsInactiveOnlyWhileTheTimelineIsClosed) {
    const auto inactiveIds = [this] {
        std::set<std::string> ids;
        for (const auto& spec : mc_->getCommandTableForTest()) {
            juce::ApplicationCommandInfo info(spec.id);
            mc_->getCommandInfo(spec.id, info);
            if ((info.flags & juce::ApplicationCommandInfo::isDisabled) != 0)
                ids.insert(spec.actionId != nullptr ? spec.actionId : std::string("<menu only>"));
        }
        return ids;
    };
    const auto closed = inactiveIds();
    mc_->toggleBottomPanelFromShortcut();
    ASSERT_TRUE(mc_->isBottomDockConfiguredVisible());
    const auto open = inactiveIds();
    std::set<std::string> onlyWhileClosed;
    for (const auto& id : closed)
        if (open.count(id) == 0)
            onlyWhileClosed.insert(id);
    EXPECT_TRUE(onlyWhileClosed.empty()) << "first: " << (onlyWhileClosed.empty() ? "" : *onlyWhileClosed.begin());
}

// Regression test: undoing or redoing a loop switch with the timeline closed changed nothing on screen (the bar is off
// screen), so the undo glide check found only a one-frame focus change. It says what it did, like the key.
TEST_F(HiddenTimelineToast, UndoAndRedoOfALoopSwitchSayWhatTheyDidOnAClosedTimeline) {
    auto& transport = mc_->getAudioEngine().getTransport();
    const auto commit = [this] {
        mc_->pollTransportEditsForTest(1000);
        mc_->pollTransportEditsForTest(1000 + 400);
        mc_->pollTransportEditsForTest(1000 + 800);
    };
    ASSERT_TRUE(transport.setLoop(0.0, 8.0, true));
    commit();
    ASSERT_TRUE(mc_->getUndoManager().canUndo());
    toast().dismissNow();
    mc_->getUndoManager().undo();
    synth::test::flushMessageQueue();
    toast().finishMotionForTest();
    ASSERT_TRUE(toast().isToastShown());
    EXPECT_EQ(toast().getMessageForTest(), "Loop off");
    EXPECT_EQ(toast().getActionButton().getButtonText(), "Show timeline");
    mc_->getUndoManager().redo();
    synth::test::flushMessageQueue();
    toast().finishMotionForTest();
    EXPECT_EQ(toast().getMessageForTest(), "Loop on");

    mc_->toggleBottomPanelFromShortcut();
    ASSERT_TRUE(mc_->isBottomDockConfiguredVisible());
    mc_->resized();
    toast().dismissNow();
    mc_->getUndoManager().undo();
    synth::test::flushMessageQueue();
    EXPECT_FALSE(toast().isToastShown()) << "the open bar already shows the loop";
}

// Regression test for FRO2833: a key the timeline's own handler answers (Snap on/off, follow) toasted without the
// "Show timeline" action while the timeline was closed. Every global surface key is walked with its area closed, with
// each of the dock's last tabs, so a new key has to show the button of its area.
TEST_F(HiddenTimelineToast, EveryGlobalSurfaceKeyOfAClosedAreaShowsOneToastWithThatAreasButton) {
    // Keys that say nothing: a held cursor glide (the readout shows the move) and the AI panel's, which open the panel.
    const std::set<std::string> silent = {"timelineGlideBack", "timelineGlideForward"};
    // P (loop the selection) acts only with a clip selected.
    mc_->simulateAddMidiTrackClick();
    auto& doc = mc_->getTimelineDoc();
    ASSERT_FALSE(doc.getTracks().empty());
    const auto clip = doc.addClip(doc.getTracks().back().id, 0.0, 4.0, "A");
    mc_->getTimelinePanel().getClipLaneArea().setKeyboardClip(clip);
    synth::test::flushMessageQueue();
    for (const Tab lastTab : {Tab::Timeline, Tab::Mixer}) {
        for (const auto& action : synth::taggedSurfaceActions()) {
            const auto scope = synth::shortcutScopeOf(action);
            if (!scope || scope->scope != synth::KeyScope::global || scope->owner == synth::KeyOwner::aiPanel)
                continue;
            SCOPED_TRACE(action.toStdString() +
                         (lastTab == Tab::Mixer ? " (dock last on Mixer)" : " (dock last on Timeline)"));
            mc_->getBottomDock().setActiveTab(lastTab);
            ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
            const auto& roll = mc_->getTimelinePanel().getPianoRoll();
            // The roll answers its own keys only with a clip open in it; an open clip editor keeps some timeline keys.
            if (action.startsWith("pianoRoll"))
                mc_->getTimelinePanel().openPianoRoll(clip);
            else
                mc_->getTimelinePanel().closePianoRoll();
            SCOPED_TRACE(roll.isOpen() ? "roll open" : "roll closed");
            const auto key = keyFor(action);
            ASSERT_TRUE(key.isValid());
            SCOPED_TRACE(key.getTextDescription().toStdString());
            const int before = mc_->toastShownCountForTest();
            const auto message = pressAndRead(key);
            const int shown = mc_->toastShownCountForTest() - before;
            if (silent.count(action.toStdString()) != 0) {
                EXPECT_EQ(shown, 0) << message;
                continue;
            }
            ASSERT_EQ(shown, 1) << message;
            const juce::String label = scope->owner == synth::KeyOwner::mixer          ? "Show mixer"
                                       : scope->owner == synth::KeyOwner::soundBrowser ? "Show Sounds"
                                                                                       : "Show timeline";
            EXPECT_EQ(toast().getActionButton().getButtonText(), label) << message;
        }
    }
}

// Regression test for FRO2833: "Show timeline" opened the dock on whatever tab was last there.
TEST_F(HiddenTimelineToast, ShowTimelineOpensTheTimelineWhenTheDockWasLastOnTheMixer) {
    mc_->getBottomDock().setActiveTab(Tab::Mixer);
    EXPECT_FALSE(pressAndRead(keyFor("timelineSnapToggle")).isEmpty());
    toast().getActionButton().triggerClick();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(mc_->isBottomDockConfiguredVisible());
    EXPECT_EQ(mc_->getBottomDock().getActiveTab(), Tab::Timeline);
}

TEST_F(HiddenTimelineToast, APoppedOutTimelineCountsAsShowing) {
    mc_->getBottomDock().getTimelineHost().setDetached(true);
    ASSERT_TRUE(mc_->getBottomDock().getTimelineHost().isDetached());
    ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
    pressAndRead(keyFor("transportToggleLoop"));
    EXPECT_FALSE(toast().getActionButton().isVisible()) << toast().getMessageForTest();
    pressAndRead(keyFor("timelineSnapToggle"));
    EXPECT_FALSE(toast().getActionButton().isVisible()) << toast().getMessageForTest();
}

TEST_F(HiddenTimelineToast, NothingIsToastedWhileTheTimelineShows) {
    mc_->toggleBottomPanelFromShortcut();
    ASSERT_TRUE(mc_->isBottomDockConfiguredVisible());
    mc_->resized();
    for (const auto& [actionId, word] : kToggles) {
        const auto message = pressAndRead(keyFor(actionId));
        EXPECT_TRUE(message.isEmpty()) << actionId << " toasted '" << message << "' beside the bar that shows it";
        pressAndRead(keyFor(actionId)); // back to where it was (Record stops, so no take is left running)
    }
    for (const auto* actionId : {"snapSetWhole", "snapCycleNext", "selectNextTrack"})
        EXPECT_TRUE(pressAndRead(keyFor(actionId)).isEmpty()) << actionId << " toasted beside the timeline";
}

TEST_F(HiddenTimelineToast, ATimelineInTheMainAreaCountsAsShowing) {
    ASSERT_TRUE(mc_->setMainViewForTest(Tab::Timeline));
    ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
    mc_->resized();
    const auto message = pressAndRead(keyFor("transportToggleLoop"));
    EXPECT_TRUE(message.isEmpty()) << "toasted '" << message << "'";
    EXPECT_TRUE(pressAndRead(keyFor("snapSetWhole")).isEmpty());
    pressAndRead(keyFor("transportToggleLoop")); // restore
}

TEST_F(HiddenTimelineToast, TheShowTimelineActionOpensTheTimeline) {
    const bool loopWas = stateOf(*mc_, "transportToggleLoop");
    EXPECT_EQ(pressAndRead(keyFor("transportToggleLoop")), loopWas ? "Loop off" : "Loop on");
    ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
    toast().getActionButton().triggerClick();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(mc_->isBottomDockConfiguredVisible());
}

// Space against a clip's Play clip loop, through real key presses: one Space never leaves something playing that was
// playing before it, in both clip editors.
namespace {

class SpaceOnAClipLoop : public synth::test::keyboard_sweep::KeyboardDesktopShell {
protected:
    void open(bool drum) {
        drum_ = drum;
        mc_->simulateAddMidiTrackClick();
        auto& doc = mc_->getTimelineDoc();
        const auto clip = doc.addClip(doc.getTracks().back().id, 4.0, 4.0, "Beat 1");
        if (!mc_->isBottomDockConfiguredVisible())
            mc_->toggleBottomPanelFromShortcut();
        transport().prepare(48000.0, 512);
        if (drum)
            panel().openDrumMachine(clip);
        else
            panel().openPianoRoll(clip);
        poll();
    }
    synth::ui::TimelinePanelComponent& panel() { return mc_->getTimelinePanel(); }
    synth::TransportService& transport() { return mc_->getAudioEngine().getTransport(); }
    synth::ui::ClipLoopPreview& loop() {
        return drum_ ? panel().getDrumMachine().getClipLoop() : panel().getPianoRoll().getClipLoop();
    }
    // One audio block, then the panel's transport poll: how the app sees time pass.
    void poll() {
        transport().tick(512);
        panel().updateFromTransport(transport().getPositionSnapshot(), 0.0);
    }
    void settle() {
        synth::test::flushMessageQueue();
        poll();
        poll();
    }
    void space() {
        auto& canvas = mc_->getGraphEditor();
        ASSERT_TRUE(synth::test::real_keys::takeFocus(canvas));
        synth::test::real_keys::deliver(canvas, synth::test::real_keys::kSpace);
        settle();
    }
    void command(juce::CommandID id) {
        ASSERT_TRUE(mc_->getCommandManager().invokeDirectly(id, false));
        settle();
    }
    void playClip() {
        loop().button().onClick();
        settle();
    }
    void mousePlay() {
        panel().getTransportBar().getPlayStopButton().onClick();
        settle();
    }
    bool songPlaying() { return transport().getPositionSnapshot().playing; }
    bool nothingPlaying() {
        return !songPlaying() && !loop().isPlaying() && !loop().isWaitingForSongStop() && !loop().isLoopRunning();
    }
    // The song plays and Play clip has just been pressed: its stop is asked, not yet applied.
    void pressPlayClipOverThePlayingSong() {
        mousePlay();
        ASSERT_TRUE(songPlaying());
        loop().button().onClick();
        ASSERT_TRUE(loop().isWaitingForSongStop());
    }

    bool drum_ = false;
};

// Regression test for FRO2843: with a clip looping, Space started the song instead of stopping what played.
TEST_F(SpaceOnAClipLoop, OneSpaceStopsWhateverPlaysInEveryStateOfBothClipEditors) {
    for (const bool drum : {false, true}) {
        SCOPED_TRACE(drum ? "drum machine" : "piano roll");
        open(drum);
        space();
        EXPECT_TRUE(songPlaying()) << "stopped: Space plays the song";
        space();
        EXPECT_TRUE(nothingPlaying()) << "song playing: Space stops it";

        playClip();
        ASSERT_TRUE(loop().isLoopRunning());
        space();
        EXPECT_TRUE(nothingPlaying()) << "clip looping: Space stops the loop and starts no song";
        loop().stop();
        transport().stop();
        settle();

        pressPlayClipOverThePlayingSong();
        space();
        EXPECT_TRUE(nothingPlaying()) << "waiting for the song to stop: Space drops the loop too";
        loop().stop();
        transport().stop();
        settle();
    }
}

TEST_F(SpaceOnAClipLoop, TheStopCommandEndsAClipLoopAndAWaitingOne) {
    open(false);
    playClip();
    command(AppCommands::transportStop);
    EXPECT_TRUE(nothingPlaying());
    loop().stop();
    pressPlayClipOverThePlayingSong();
    command(AppCommands::transportStop);
    EXPECT_TRUE(nothingPlaying());
}

TEST_F(SpaceOnAClipLoop, AControllersPlayStopEndsAClipLoop) {
    open(true);
    playClip();
    command(AppCommands::getCommandForAction("transportTogglePlayStop"));
    EXPECT_TRUE(nothingPlaying());
}

// The mouse Play button keeps starting the song over a loop; a Space right behind it, before any poll, stops the song.
TEST_F(SpaceOnAClipLoop, ASpaceRightAfterTheMousePlayButtonStopsTheSong) {
    open(false);
    playClip();
    panel().getTransportBar().getPlayStopButton().onClick();
    transport().tick(512);
    ASSERT_TRUE(songPlaying());
    space();
    EXPECT_TRUE(nothingPlaying());
}

} // namespace
