// GlobalKeySweepTests.cpp -- guard for the bug kind "a key that clashes with nothing works only while one panel has
// focus": every global surface action of the shortcut table (ShortcutScope.cpp) runs from every keyboard focus region
// of a real MainComponent, with its CURRENT binding pressed the way the operating system delivers it
// (RealKeyDelivery.h: the window's peer, key listeners then keyPressed up the parents).
//
// Per scene (each main view, then a piano roll open on a clip, with the AI panel and the Sounds view open):
//  - each region, from the control a region's keys land on first, presses every global action whose owner shows; the
//    action must run (a probe per action reads its effect, then puts the state back);
//  - every focusable control presses the tool key and the Snap key: the action runs, or the control uses the key (a
//    text field types it, a knob opens its type-in, a menu opens). A control that takes the key and does nothing with
//    it swallows it;
//  - every text field types a tool digit and the tool stays as it was.
// A failure is "<scene/region> / <control>: <what>"; a known one goes in kKnownGaps, which may only shrink. A global
// action with no probe here fails, so a new one is swept before it ships. The static half (every action has a scope,
// no chord clash on either platform) is Tests/App/ShortcutManager/ShortcutScopeTests.cpp.
#include "../../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "KeyboardReachFixture.h"
#include "KeyboardSweepShell.h"
#include "Mixer/MasterLoudness.h"
#include "RealKeyDelivery.h"
#include "ShortcutManager/ShortcutScope.h"
#include "Transport/TransportNudge.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/PianoRoll/VelocityLane/PianoRollVelocityLane.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <cmath>
#include <gtest/gtest.h>
#include <map>

using namespace synth::test::keyboard_sweep;
using namespace synth::test::real_keys;
using Tab = synth::ui::BottomDockComponent::Tab;
using synth::ui::EditTool;

namespace {

const std::vector<KnownGap> kKnownGaps = {};

class Findings : public SweepFindings {
public:
    Findings()
        : SweepFindings("global keys", kKnownGaps) {}
};

bool isTextField(juce::Component& c) {
    return dynamic_cast<juce::TextEditor*>(&c) != nullptr ||
           c.findParentComponentOfClass<juce::TextEditor>() != nullptr;
}

// What a global action does, as a test can see it. `open`: the owner shows, so the action is judged; `before` sets a
// state the action changes, `ran` reads the change, `after` puts things back.
struct Probe {
    std::function<bool()> open;
    std::function<void()> before;
    std::function<bool()> ran;
    std::function<void()> after = [] {};
};

// The first showing button titled `title` under `root`, or null.
juce::Button* showingButtonTitled(juce::Component& root, const juce::String& title) {
    for (auto* child : root.getChildren()) {
        if (!child->isShowing())
            continue;
        if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getTitle() == title)
            return button;
        if (auto* found = showingButtonTitled(*child, title))
            return found;
    }
    return nullptr;
}

// The first button titled `title` under `root`, showing or not (a closed mixer still has its toolbar).
juce::Button* anyButtonTitled(juce::Component& root, const juce::String& title) {
    for (auto* child : root.getChildren()) {
        if (auto* button = dynamic_cast<juce::Button*>(child); button != nullptr && button->getTitle() == title)
            return button;
        if (auto* found = anyButtonTitled(*child, title))
            return found;
    }
    return nullptr;
}

class GlobalKeySweep : public KeyboardDesktopShell {
protected:
    synth::ui::TimelinePanelComponent& panel() { return mc_->getTimelinePanel(); }
    synth::TransportService& transport() { return mc_->getAudioEngine().getTransport(); }
    void settleTransport() {
        transport().tick(64); // no audio thread here: apply the posted locate and publish the snapshot
        synth::test::flushMessageQueue();
    }

    // The key of `actionId` as the keyboard sends it: a printable key carries its character, as a real one does.
    juce::KeyPress keyOf(const juce::String& actionId) {
        const auto binding = mc_->getShortcutManager().getBinding(actionId);
        const auto mods = binding.getModifiers();
        juce::juce_wchar text = 0;
        const int code = binding.getKeyCode();
        if (!mods.isCommandDown() && !mods.isCtrlDown() && !mods.isAltDown() && code >= 32 && code <= 126)
            text = mods.isShiftDown() ? 0
                                      : (juce::juce_wchar)juce::CharacterFunctions::toLowerCase((juce::juce_wchar)code);
        return juce::KeyPress(code, mods, text);
    }

    Probe toolProbe(EditTool tool) {
        return {[this] { return mc_->getBottomDock().isTimelineShowing(); },
                [this, tool] { panel().setActiveTool(tool == EditTool::Select ? EditTool::Draw : EditTool::Select); },
                [this, tool] { return panel().getActiveTool() == tool; }};
    }
    Probe shapeProbe(synth::ui::DrawShape shape) {
        return {[this] { return mc_->getBottomDock().isTimelineShowing(); },
                [this] { panel().setActiveTool(EditTool::Select); },
                [this, shape] { return panel().getActiveTool() == EditTool::Draw && panel().getDrawShape() == shape; }};
    }
    Probe flipProbe(std::function<bool()> showing, std::function<bool()> read, std::function<void(bool)> write) {
        auto was = std::make_shared<bool>(false);
        return {std::move(showing), [read, was] { *was = read(); }, [read, was] { return read() != *was; },
                [write, was] { write(*was); }};
    }

    // The loudness reset: two seconds of a counted tone first, so there is a number to lose.
    Probe loudnessResetProbe(std::function<bool()> showing) {
        auto& loudness = mc_->getAudioEngine().getMasterLoudness();
        return {std::move(showing),
                [&loudness] {
                    std::vector<float> tone(96000);
                    for (size_t i = 0; i < tone.size(); ++i)
                        tone[i] = (i / 24) % 2 == 0 ? 0.2f : -0.2f;
                    loudness.process(tone.data(), tone.data(), (int)tone.size(), 48000.0, true);
                    ASSERT_TRUE(std::isfinite(loudness.read().integrated));
                },
                [&loudness] { return !std::isfinite(loudness.read().integrated); }};
    }

    std::map<juce::String, Probe> probes() {
        std::map<juce::String, Probe> p;
        const auto timelineShows = [this] { return mc_->getBottomDock().isTimelineShowing(); };
        for (auto tool : synth::ui::kAllEditTools)
            p["timelineTool" + juce::String(synth::ui::editToolName(tool))] = toolProbe(tool);
        const std::pair<const char*, synth::ui::DrawShape> shapes[] = {
            {"timelineShapeFree", synth::ui::DrawShape::Free},
            {"timelineShapeLine", synth::ui::DrawShape::Line},
            {"timelineShapeSine", synth::ui::DrawShape::Sine},
            {"timelineShapeTriangle", synth::ui::DrawShape::Triangle},
            {"timelineShapeSaw", synth::ui::DrawShape::Saw},
            {"timelineShapeSquare", synth::ui::DrawShape::Square},
            {"timelineShapeNoise", synth::ui::DrawShape::Noise}};
        for (const auto& [id, shape] : shapes)
            p[id] = shapeProbe(shape);
        p["timelineSnapToggle"] = flipProbe(
            timelineShows, [this] { return panel().getViewState().snapEnabled; },
            [this](bool on) {
                if (panel().getViewState().snapEnabled != on)
                    panel().keyPressed(juce::KeyPress('j'));
            });
        p["timelineFollowPlayheadToggle"] = flipProbe(
            timelineShows, [this] { return panel().isFollowPlayheadEnabled(); },
            [this](bool on) { panel().setFollowPlayheadEnabled(on); });
        p["timelineFollowModeCycle"] = flipProbe(
            timelineShows, [this] { return panel().getFollowMode() == synth::ui::FollowMode::Page; },
            [this](bool page) {
                panel().setFollowMode(page ? synth::ui::FollowMode::Page : synth::ui::FollowMode::Smooth);
            });
        // Locators at bars 2 and 4 (beats 4 and 12), the cursor between them.
        const auto locate = [this](double beat) {
            transport().setLoop(4.0, 12.0, false);
            transport().locateBeat(beat);
            settleTransport();
        };
        const auto cursorAt = [this](double beat) {
            settleTransport();
            return std::abs(transport().getPositionSnapshot().ppq - beat) < 1.0e-6;
        };
        p["timelineJumpToLocator1"] = {timelineShows, [locate] { locate(8.0); }, [cursorAt] { return cursorAt(4.0); }};
        p["timelineJumpToLocator2"] = {timelineShows, [locate] { locate(8.0); }, [cursorAt] { return cursorAt(12.0); }};
        const auto glided = [this](bool forward) {
            return synth::test::waitUntil(
                [this, forward] {
                    settleTransport();
                    const double ppq = transport().getPositionSnapshot().ppq;
                    return forward ? ppq > 8.0 + 1.0e-6 : ppq < 8.0 - 1.0e-6;
                },
                4000, 10); // a cold first glide on a loaded Windows runner needs more than a second
        };
        // A tap glides a step and then settles; the next press waits for the settle, or it starts from where it got to.
        const auto settled = [this] {
            auto last = std::make_shared<double>(-1.0);
            synth::test::waitUntil(
                [this, last] {
                    settleTransport();
                    const double ppq = transport().getPositionSnapshot().ppq;
                    const bool still = std::abs(ppq - *last) < 1.0e-9;
                    *last = ppq;
                    return still;
                },
                2000, 50);
        };
        p["timelineGlideBack"] = {timelineShows, [locate] { locate(8.0); }, [glided] { return glided(false); },
                                  settled};
        p["timelineGlideForward"] = {timelineShows, [locate] { locate(8.0); }, [glided] { return glided(true); },
                                     settled};
        // P loops the selected clip's span.
        p["timelineLoopSelection"] = {timelineShows,
                                      [this] {
                                          transport().setLoop(20.0, 24.0, false);
                                          panel().getClipSelection().setSelection({clip_});
                                      },
                                      [this] {
                                          const auto& doc = transport().getDocumentState();
                                          return doc.loopStartBeat == 0.0 && doc.loopEndBeat == 8.0;
                                      },
                                      [this] { panel().getClipSelection().clear(); }};
        auto sections = std::make_shared<size_t>(0);
        // An open clip editor covers the lanes the section would land on, so the key is the editor's then.
        p["timelineMakeSection"] = {
            [this, timelineShows] { return timelineShows() && !panel().clipEditorOpen(); },
            [this, sections] {
                transport().setLoop(32.0, 40.0, true); // the key makes a section from the loop while it is on
                settleTransport();
                *sections = mc_->getTimelineDoc().getSections().size();
            },
            [this, sections] { return mc_->getTimelineDoc().getSections().size() > *sections; },
            [this, sections] {
                takeFocus(mc_->getGraphEditor()); // leaves the new section's name field
                synth::test::flushMessageQueue();
                while (mc_->getTimelineDoc().getSections().size() > *sections && mc_->getUndoManager().canUndo())
                    mc_->getUndoManager().undo();
            }};
        const auto rollOpen = [this, timelineShows] { return timelineShows() && panel().getPianoRoll().isOpen(); };
        p["pianoRollToggleScaleFilter"] = flipProbe(
            rollOpen, [this] { return panel().getPianoRoll().isScaleFilterOn(); },
            [this](bool on) {
                if (panel().getPianoRoll().isScaleFilterOn() != on)
                    panel().getPianoRoll().keyPressed(keyOf("pianoRollToggleScaleFilter"));
            });
        p["pianoRollToggleVelocityLane"] = flipProbe(
            rollOpen, [this] { return panel().getPianoRoll().isVelocityLaneVisible(); },
            [this](bool on) {
                if (panel().getPianoRoll().isVelocityLaneVisible() != on)
                    panel().getPianoRoll().keyPressed(keyOf("pianoRollToggleVelocityLane"));
            });
        const auto velocityShows = [this] { return !panel().getPianoRoll().getVelocityLane().showsController(); };
        p["pianoRollNextLane"] = flipProbe(rollOpen, velocityShows, [this, velocityShows](bool on) {
            for (int i = 0; i < 4 && velocityShows() != on; ++i)
                panel().getPianoRoll().keyPressed(keyOf("pianoRollNextLane"));
        });
        const auto mixerShows = [this] { return mc_->getBottomDock().isMixerShowing(); };
        // The mixer's section toggles read back through its toolbar buttons ("Inserts", "Sends", "EQ"), lit while the
        // section shows; clicking one flips the section back. (Read through the window, so this file reaches no mixer
        // header.)
        for (const auto& [id, title] : {std::pair{"mixerToggleInserts", "Inserts"},
                                        std::pair{"mixerToggleSends", "Sends"}, std::pair{"mixerToggleEq", "EQ"}}) {
            const juce::String name(title);
            const auto button = [this, name] {
                auto* showing = showingButtonTitled(*mc_, name);
                return showing != nullptr ? showing : anyButtonTitled(*mc_, name);
            };
            p[id] = flipProbe(
                mixerShows, [button] { return button() != nullptr && button()->getToggleState(); },
                [button](bool shown) {
                    if (auto* b = button(); b != nullptr && b->getToggleState() != shown)
                        b->triggerClick();
                    synth::test::flushMessageQueue(); // a click is delivered on the message loop
                });
        }
        p["mixerResetLoudness"] = loudnessResetProbe(mixerShows);
        // The AI panel's keys click their title-bar buttons; the clicks are counted, so no chat is cleared or exported.
        auto& bar = mc_->getAiChatComponent().getTitleBar();
        for (const auto& [id, button] : {std::pair<const char*, juce::Button*>{"aiNewChat", &bar.newChatButton()},
                                         {"aiHistory", &bar.historyButton()},
                                         {"aiExportChat", &bar.exportButton()}}) {
            auto clicks = std::make_shared<int>(0);
            auto saved = std::make_shared<std::function<void()>>();
            auto wasEnabled = std::make_shared<bool>(true);
            p[id] = {[this] { return mc_->isAiPanelConfiguredVisible(); },
                     [button, clicks, saved, wasEnabled] {
                         *clicks = 0;
                         *saved = button->onClick;
                         *wasEnabled = button->isEnabled();
                         button->setEnabled(true);
                         button->onClick = [clicks] { ++*clicks; };
                     },
                     [clicks] { return *clicks == 1; },
                     [button, saved, wasEnabled] {
                         button->onClick = *saved;
                         button->setEnabled(*wasEnabled);
                     }};
        }
        // The ask-about-selection key has no button: it counts its asks (and puts the keys in the request field).
        auto asks = std::make_shared<int>(0);
        p["aiAskAboutSelection"] = {
            [this] { return mc_->isAiPanelConfiguredVisible(); },
            [this, asks] { *asks = mc_->getAiChatComponent().selectionForTesting().askCount(); },
            [this, asks] { return mc_->getAiChatComponent().selectionForTesting().askCount() == *asks + 1; }};
        // The Point key has no button either: it runs the chat's toggle hook, counted here in its place.
        auto pointKeys = std::make_shared<int>(0);
        auto savedToggle = std::make_shared<std::function<void()>>();
        p["aiPoint"] = {
            [this] { return mc_->isAiPanelConfiguredVisible(); },
            [this, pointKeys, savedToggle] {
                *pointKeys = 0;
                auto& hooks = mc_->getAiChatComponent().selectionForTesting().points;
                *savedToggle = hooks.toggle;
                hooks.toggle = [pointKeys] { ++*pointKeys; };
            },
            [pointKeys] { return *pointKeys == 1; },
            [this, savedToggle] { mc_->getAiChatComponent().selectionForTesting().points.toggle = *savedToggle; }};
        auto toggles = std::make_shared<int>(0);
        const auto previewToggles = [this] {
            juce::DynamicObject state;
            mc_->getLibrarySidebarForTest().getSounds().addTestModeState(state);
            return (int)state.getProperty("previewToggles");
        };
        p["soundPreviewToggle"] = {
            [this] {
                return mc_->isLibraryConfiguredVisible() &&
                       mc_->getLibrarySidebarForTest().getView() == synth::ui::SidebarView::Sounds;
            },
            [toggles, previewToggles] { *toggles = previewToggles(); },
            [toggles, previewToggles] { return previewToggles() > *toggles; },
            [this, toggles, previewToggles] {
                if (previewToggles() % 2 == 1) // an odd count left a preview playing: stop it
                    mc_->getLibrarySidebarForTest().getSounds().keyPressed(keyOf("soundPreviewToggle"));
            }};
        return p;
    }

    // Presses `actionId` from `control`; true when it ran. `delivery` says who took the key.
    bool press(juce::Component& control, const juce::String& actionId, Probe& probe, Delivery& delivery) {
        probe.before();
        if (!takeFocus(control))
            return false;
        delivery = deliver(control, keyOf(actionId));
        const bool ran = probe.ran();
        probe.after();
        return ran;
    }

    // Whether the control used the key itself: focus moved into a text field (a knob's type-in), or a window opened.
    // Puts it back with Escape.
    static bool usedTheKey(juce::Component& control, const DesktopWatch& watch) {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        const bool typeIn = focused != nullptr && focused != &control && isTextField(*focused);
        const bool opened = !watch.opened().empty();
        if (typeIn)
            deliver(*focused, kEscape);
        if (opened)
            closeMenus();
        return typeIn || opened;
    }

    void sweepScene(Findings& findings, const std::string& scene) {
        auto table = probes();
        const auto& registry = mc_->getFocusRegionsForTest();
        for (const auto& region : openRegions()) {
            const auto surface = scene + "/" + region.id.toStdString();
            std::vector<juce::Component::SafePointer<juce::Component>> controls;
            for (auto* c : synth::ui::focusableDescendants(*region.root))
                if (const auto* owner = registry.regionContaining(c); owner != nullptr && owner->id == region.id)
                    controls.emplace_back(c);
            findings.walked(surface, controls.size());
            sweepRegionLanding(findings, surface, *region.root, controls, table);
            for (auto& control : controls)
                if (control != nullptr)
                    sweepControl(findings, surface, *control, table);
        }
    }

    // Every global action from where the region's keys land first (its first non-text stop, or its root).
    void sweepRegionLanding(Findings& findings, const std::string& surface, juce::Component& root,
                            const std::vector<juce::Component::SafePointer<juce::Component>>& controls,
                            std::map<juce::String, Probe>& table) {
        juce::Component* landing = root.getWantsKeyboardFocus() ? &root : nullptr;
        for (auto& c : controls)
            if (landing == nullptr && c != nullptr && !isTextField(*c))
                landing = c.getComponent();
        if (landing == nullptr || !takeFocus(*landing)) {
            findings.unfocusable(surface + " / region landing");
            return;
        }
        for (const auto& action : synth::taggedSurfaceActions()) {
            const auto scope = synth::shortcutScopeOf(action);
            if (scope->scope != synth::KeyScope::global)
                continue;
            const auto it = table.find(action);
            if (it == table.end()) {
                ADD_FAILURE() << "global action '" << action << "' has no probe: add one in GlobalKeySweepTests.cpp";
                continue;
            }
            if (!it->second.open())
                continue; // its owner is not on screen in this scene
            ++judged_[action];
            juce::Component::SafePointer<juce::Component> alive(landing);
            DesktopWatch watch;
            Delivery delivery;
            const bool ran = press(*landing, action, it->second, delivery);
            if (alive == nullptr)
                return;
            if (!ran && !usedTheKey(*landing, watch))
                findings.add(surface, describe(*landing), action.toStdString() + " does nothing",
                             delivery.handledBy != nullptr ? "taken by " + describe(*delivery.handledBy)
                                                           : "not handled");
        }
    }

    // The tool key and the Snap key on one control: they run, the control uses them, or a text field types them.
    void sweepControl(Findings& findings, const std::string& surface, juce::Component& control,
                      std::map<juce::String, Probe>& table) {
        if (!table["timelineToolRange"].open() || !takeFocus(control))
            return;
        if (isTextField(control)) {
            auto* field = dynamic_cast<juce::TextEditor*>(&control);
            if (field == nullptr || field->isReadOnly())
                return;
            ++textFields_;
            const auto text = field->getText();
            panel().setActiveTool(EditTool::Select);
            deliver(control, keyOf("timelineToolRange"));
            if (panel().getActiveTool() != EditTool::Select)
                findings.add(surface, describe(control), "a digit typed into the text field changed the tool");
            if (!field->getText().contains(juce::String::charToString(keyOf("timelineToolRange").getTextCharacter())))
                findings.add(surface, describe(control), "a digit is not typed into the text field");
            field->setText(text, juce::dontSendNotification);
            return;
        }
        for (const char* action : {"timelineToolRange", "timelineSnapToggle"}) {
            juce::Component::SafePointer<juce::Component> alive(&control);
            DesktopWatch watch;
            Delivery delivery;
            const bool ran = press(control, action, table[action], delivery);
            if (alive == nullptr)
                return;
            if (ran || usedTheKey(control, watch))
                continue;
            findings.add(surface, describe(control),
                         std::string(action) + (delivery.handled ? " swallowed" : " does nothing"),
                         delivery.handledBy != nullptr ? "taken by " + describe(*delivery.handledBy) : "not handled");
        }
    }

    void openEverything() {
        clip_ = mc_->getTimelineDoc().addClip(mc_->getTimelineDoc().getTracks().front().id, 0.0, 8.0, "Clip");
        mc_->showBottomDockTab(Tab::Timeline);
        if (!mc_->isAiPanelConfiguredVisible())
            mc_->simulateToggleAiPanelClick();
        if (!mc_->isLibraryConfiguredVisible())
            mc_->simulateToggleLibraryClick();
        mc_->getLibrarySidebarForTest().setView(synth::ui::SidebarView::Sounds, false);
        mc_->resized();
        ASSERT_TRUE(mc_->getBottomDock().isTimelineShowing());
        ASSERT_TRUE(mc_->isAiPanelConfiguredVisible());
        ASSERT_TRUE(mc_->isLibraryConfiguredVisible());
    }

    synth::ClipId clip_;
    synth::TransportNudgeState nudge_;
    int textFields_ = 0;
    std::map<juce::String, int> judged_; // per global action, how many regions it was pressed from
};

synth::ui::ToastComponent* findToast(MainComponent& mc) {
    for (auto* child : mc.getChildren())
        if (auto* toast = dynamic_cast<synth::ui::ToastComponent*>(child))
            return toast;
    return nullptr;
}

} // namespace

TEST_F(GlobalKeySweep, EveryGlobalKeyRunsFromEveryRegionAndNoControlSwallowsTheToolOrSnapKey) {
    Findings findings;
    openEverything();
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer, Tab::MidiRemote}) {
        mc_->setMainViewForTest(view);
        if (view != Tab::Timeline)
            mc_->showBottomDockTab(Tab::Timeline); // the dock shows the timeline under every other main view
        mc_->resized();
        sweepScene(findings, "main " + std::to_string((int)view));
    }
    mc_->setMainViewForTest(Tab::Timeline);
    panel().openPianoRoll(clip_);
    mc_->resized();
    sweepScene(findings, "piano roll open");
    panel().closePianoRoll();
    EXPECT_GE(textFields_, 1) << "the sweep typed into no text field: has the region walk changed?";
    for (const auto& action : synth::taggedSurfaceActions())
        if (synth::shortcutScopeOf(action)->scope == synth::KeyScope::global)
            EXPECT_GT(judged_[action], 0)
                << "global action '" << action << "' was never pressed: its owner showed in no scene of the sweep";
    findings.expectOnlyKnownGaps();
}

// The ticket's own case, from the canvas: 2 picks Range and the strip's Range button lights; a rebind moves the key.
TEST_F(GlobalKeySweep, TheToolKeyFromTheCanvasPicksTheToolAndFollowsARebind) {
    openEverything();
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->showBottomDockTab(Tab::Timeline);
    mc_->resized();
    ASSERT_TRUE(mc_->getBottomDock().isTimelineShowing());
    ASSERT_TRUE(takeFocus(mc_->getGraphEditor()));
    panel().setActiveTool(EditTool::Select);
    deliver(mc_->getGraphEditor(), juce::KeyPress('2', juce::ModifierKeys(), '2'));
    EXPECT_EQ(panel().getActiveTool(), EditTool::Range);
    EXPECT_TRUE(panel().getToolButton(EditTool::Range)->getToggleState()) << "the Range button lights";

    auto& shortcuts = mc_->getShortcutManager();
    const auto saved = shortcuts.getBinding("timelineToolRange");
    shortcuts.setBinding("timelineToolRange", juce::KeyPress('g', juce::ModifierKeys(), 0));
    panel().setActiveTool(EditTool::Select);
    deliver(mc_->getGraphEditor(), juce::KeyPress('2', juce::ModifierKeys(), '2'));
    EXPECT_EQ(panel().getActiveTool(), EditTool::Select) << "the old key does nothing after a rebind";
    deliver(mc_->getGraphEditor(), juce::KeyPress('g', juce::ModifierKeys(), 'g'));
    EXPECT_EQ(panel().getActiveTool(), EditTool::Range) << "the new key picks the tool";
    shortcuts.setBinding("timelineToolRange", saved);
    panel().setActiveTool(EditTool::Select);
}

// Regression test for FRO2699: a tool key with the timeline off screen, the dock closed or showing another tab, picks
// the tool, and a toast names it with a button that shows the timeline.
TEST_F(GlobalKeySweep, TheToolKeyWithTheTimelineOffScreenPicksTheToolAndToastsItsName) {
    auto* toast = findToast(*mc_);
    ASSERT_NE(toast, nullptr);
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->getBottomDock().setActiveTab(Tab::Mixer);
    mc_->resized();
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1 && mc_->isBottomDockConfiguredVisible())
            mc_->toggleBottomPanelFromShortcut(); // now the dock is closed altogether
        mc_->resized();
        ASSERT_FALSE(mc_->getBottomDock().isTimelineShowing()) << "pass " << pass;
        panel().setActiveTool(EditTool::Select);
        toast->dismissNow();
        juce::Component& target = takeFocus(mc_->getGraphEditor())
                                      ? static_cast<juce::Component&>(mc_->getGraphEditor())
                                      : static_cast<juce::Component&>(*mc_);
        deliver(target, juce::KeyPress('2', juce::ModifierKeys(), '2'));
        toast->finishMotionForTest();
        EXPECT_EQ(panel().getActiveTool(), EditTool::Range) << "pass " << pass;
        ASSERT_TRUE(toast->isToastShown()) << "pass " << pass;
        EXPECT_EQ(toast->getMessageForTest(), "Tool: Range");
        EXPECT_EQ(toast->getActionButton().getButtonText(), "Show timeline");
    }
    toast->getActionButton().triggerClick();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(mc_->getBottomDock().isTimelineShowing());
}

// The guard for "one sweep: every non-conflicting shortcut acts with its area closed". Every global action of every
// owner, with its owner off screen: the probe ran, and no toast says anything is closed.
TEST_F(GlobalKeySweep, EveryGlobalKeyActsWithItsAreaClosed) {
    openEverything();
    auto* toast = findToast(*mc_);
    ASSERT_NE(toast, nullptr);
    mc_->setMainViewForTest(Tab::Canvas);
    if (mc_->isBottomDockConfiguredVisible())
        mc_->toggleBottomPanelFromShortcut();
    if (mc_->isAiPanelConfiguredVisible())
        mc_->simulateToggleAiPanelClick();
    if (mc_->isLibraryConfiguredVisible())
        mc_->simulateToggleLibraryClick();
    mc_->resized();
    ASSERT_FALSE(mc_->getBottomDock().isTimelineShowing());
    ASSERT_FALSE(mc_->getBottomDock().isMixerShowing());
    ASSERT_FALSE(mc_->isAiPanelConfiguredVisible());
    ASSERT_FALSE(mc_->isLibraryConfiguredVisible());
    auto table = probes();
    int swept = 0;
    for (const auto& action : synth::taggedSurfaceActions()) {
        const auto scope = synth::shortcutScopeOf(action);
        if (scope->scope != synth::KeyScope::global)
            continue;
        auto it = table.find(action);
        ASSERT_NE(it, table.end()) << action << " has no probe";
        Probe& probe = it->second;
        // The piano roll's keys need a clip open; an open editor covers the lanes a section would land on.
        if (scope->owner == synth::KeyOwner::pianoRoll && !panel().getPianoRoll().isOpen())
            panel().openPianoRoll(clip_);
        if (scope->owner == synth::KeyOwner::timeline && panel().clipEditorOpen())
            panel().closePianoRoll();
        nudge_ = {}; // a glide key builds on the last request while the snapshot is unchanged: start each from nothing
        panel().setTransportNudgeState(&nudge_);
        toast->dismissNow();
        probe.before();
        deliver(*mc_, keyOf(action));
        synth::test::flushMessageQueue();
        toast->finishMotionForTest();
        EXPECT_TRUE(probe.ran()) << action << " does nothing with its area closed";
        if (toast->isToastShown())
            EXPECT_FALSE(toast->getMessageForTest().containsIgnoreCase("closed")) << action;
        else
            EXPECT_TRUE(scope->owner == synth::KeyOwner::aiPanel || action.startsWith("timelineGlide"))
                << action << " said nothing about what it did";
        if (probe.after)
            probe.after();
        ++swept;
    }
    EXPECT_GE(swept, 30);
}

// Regression test for FRO2836: Sends was panel-only while Inserts and EQ worked from anywhere; the three mixer
// section toggles are one family: one scope, one owner.
TEST_F(GlobalKeySweep, TheMixerSectionKeysShareOneScopeAndOwner) {
    for (const auto* id : {"mixerToggleInserts", "mixerToggleSends", "mixerToggleEq"}) {
        const auto scope = synth::shortcutScopeOf(id);
        ASSERT_TRUE(scope.has_value()) << id;
        EXPECT_EQ(scope->scope, synth::KeyScope::global) << id;
        EXPECT_EQ(scope->owner, synth::KeyOwner::mixer) << id;
    }
}

// On the Mac Sends shares Ctrl+S with the piano roll's Scale panel: with the roll focused the key is the roll's, from
// anywhere else it is the Sends key.
#if JUCE_MAC
TEST_F(GlobalKeySweep, CtrlSWithThePianoRollFocusedStillTogglesTheScalePanelAndElsewhereTheSends) {
    openEverything();
    mc_->setMainViewForTest(Tab::Timeline);
    panel().openPianoRoll(clip_);
    mc_->resized();
    auto& roll = panel().getPianoRoll();
    const auto ctrlS = keyOf("mixerToggleSends");
    ASSERT_EQ(ctrlS, keyOf("pianoRollToggleScalePanel"));
    const bool scaleBefore = roll.isScalePanelTargetVisibleForTest();
    EXPECT_TRUE(roll.keyPressed(ctrlS));
    EXPECT_NE(roll.isScalePanelTargetVisibleForTest(), scaleBefore);
    EXPECT_TRUE(roll.keyPressed(ctrlS));
    EXPECT_EQ(roll.isScalePanelTargetVisibleForTest(), scaleBefore);
    panel().closePianoRoll();
}
#endif

// A closed area's toast names the state the key left, not the action's menu name.
TEST_F(GlobalKeySweep, TheToastOfAClosedAreaSaysTheStateTheKeyLeft) {
    openEverything();
    auto* toast = findToast(*mc_);
    ASSERT_NE(toast, nullptr);
    mc_->setMainViewForTest(Tab::Canvas);
    if (mc_->isBottomDockConfiguredVisible())
        mc_->toggleBottomPanelFromShortcut();
    if (mc_->isAiPanelConfiguredVisible())
        mc_->simulateToggleAiPanelClick(); // its text field would take Ctrl+V as a paste
    if (mc_->isLibraryConfiguredVisible())
        mc_->simulateToggleLibraryClick();
    mc_->resized();
    const auto press = [&](const juce::String& action) {
        toast->dismissNow();
        deliver(*mc_, keyOf(action));
        synth::test::flushMessageQueue();
        toast->finishMotionForTest();
        return toast->isToastShown() ? toast->getMessageForTest() : juce::String();
    };
    for (const auto& [action, word] : {std::pair<const char*, const char*>{"mixerToggleInserts", "Inserts"},
                                       {"mixerToggleSends", "Sends"},
                                       {"mixerToggleEq", "EQ"}}) {
        const auto first = press(action);
        EXPECT_TRUE(first == juce::String(word) + " shown" || first == juce::String(word) + " hidden") << first;
        EXPECT_EQ(toast->getActionButton().getButtonText(), "Show mixer");
        const auto second = press(action);
        EXPECT_NE(second, first) << action << ": the word flips on a second press";
        EXPECT_TRUE(second.startsWith(word)) << second;
    }
    for (const auto& [action, said] : {std::pair<const char*, const char*>{"timelineToolRange", "Tool: Range"},
                                       {"timelineToolDraw", "Tool: Draw"},
                                       {"timelineJumpToLocator1", "Cursor: locator 1"},
                                       {"timelineJumpToLocator2", "Cursor: locator 2"}}) {
        transport().setLoop(4.0, 8.0, false); // both locators set, so a jump has somewhere to go
        settleTransport();
        EXPECT_EQ(press(action), said);
        EXPECT_EQ(toast->getActionButton().getButtonText(), "Show timeline");
    }
    panel().openPianoRoll(clip_);
    const auto lane = press("pianoRollToggleVelocityLane");
    EXPECT_TRUE(lane == "Velocity lane on" || lane == "Velocity lane off") << lane;
    EXPECT_NE(press("pianoRollToggleVelocityLane"), lane);
    panel().closePianoRoll();

    // Sounds preview with the Sounds view closed and nothing selected says so, never nothing.
    ASSERT_FALSE(mc_->isLibraryConfiguredVisible());
    EXPECT_EQ(press("soundPreviewToggle"), "No sound selected");
    EXPECT_EQ(toast->getActionButton().getButtonText(), "Show Sounds");
    toast->getActionButton().triggerClick();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(mc_->isLibraryConfiguredVisible());
    EXPECT_EQ(mc_->getLibrarySidebarForTest().getView(), synth::ui::SidebarView::Sounds);
}

// Regression test for FRO2730: Cmd+Right with the timeline closed steps the cursor one grid step per press and leaves
// no glide held, so opening the timeline later does not start with a key stuck down.
TEST_F(GlobalKeySweep, CmdRightWithTheTimelineClosedStepsTheCursorOncePerPressAndHoldsNothing) {
    mc_->setMainViewForTest(Tab::Canvas);
    if (mc_->isBottomDockConfiguredVisible())
        mc_->toggleBottomPanelFromShortcut();
    mc_->resized();
    ASSERT_FALSE(mc_->getBottomDock().isTimelineShowing());
    panel().setSnapValue(synth::ui::TimelineViewState::Snap::Sixteenth); // a known grid: 0.25 beat steps
    transport().locateBeat(8.0);
    settleTransport();
    const auto at = [this] {
        settleTransport();
        return transport().getPositionSnapshot().ppq;
    };
    ASSERT_NEAR(at(), 8.0, 1.0e-6);
    ASSERT_TRUE(takeFocus(mc_->getGraphEditor())); // a known focus, not whatever an earlier test left
    deliver(*mc_, keyOf("timelineGlideForward"));
    const double first = at();
    EXPECT_GT(first, 8.0 + 1.0e-6) << "one press moves the cursor";
    EXPECT_FALSE(panel().getCursorGlide().isHeld());
    deliver(*mc_, keyOf("timelineGlideForward"));
    const double second = at();
    EXPECT_NEAR(second - first, first - 8.0, 1.0e-6) << "a second press steps again, by the same grid step";
    EXPECT_FALSE(panel().getCursorGlide().isHeld());
    EXPECT_FALSE(panel().getCursorGlide().isAnimating());
    deliver(*mc_, keyOf("timelineGlideBack"));
    EXPECT_NEAR(at(), first, 1.0e-6);
}

// Regression test for FRO2730: a Cmd+Right that reaches the timeline panel itself (focus left inside it) while the
// timeline is off screen taps one grid step and holds nothing, as when the main window forwards the key.
TEST_F(GlobalKeySweep, CmdRightReachingAnOffScreenTimelinePanelDirectlyTapsAndHoldsNothing) {
    mc_->setMainViewForTest(Tab::Canvas);
    if (mc_->isBottomDockConfiguredVisible())
        mc_->toggleBottomPanelFromShortcut();
    mc_->resized();
    ASSERT_FALSE(mc_->getBottomDock().isTimelineShowing());
    transport().locateBeat(8.0);
    settleTransport();
    panel().keyPressed(keyOf("timelineGlideForward"));
    synth::test::flushMessageQueue();
    settleTransport();
    const double first = transport().getPositionSnapshot().ppq;
    EXPECT_GT(first, 8.0 + 1.0e-6);
    EXPECT_FALSE(panel().getCursorGlide().isHeld());
    EXPECT_FALSE(panel().getCursorGlide().isAnimating());
    panel().keyPressed(keyOf("timelineGlideForward"));
    synth::test::flushMessageQueue();
    settleTransport();
    EXPECT_NEAR(transport().getPositionSnapshot().ppq - first, first - 8.0, 1.0e-6);
    EXPECT_FALSE(panel().getCursorGlide().isHeld());
}

// Option+1 with no locators set says so, never nothing.
TEST_F(GlobalKeySweep, ALocatorJumpWithNoLocatorsAndTheTimelineClosedSaysSo) {
    auto* toast = findToast(*mc_);
    ASSERT_NE(toast, nullptr);
    mc_->setMainViewForTest(Tab::Canvas);
    if (mc_->isBottomDockConfiguredVisible())
        mc_->toggleBottomPanelFromShortcut();
    mc_->resized();
    ASSERT_FALSE(mc_->getBottomDock().isTimelineShowing());
    transport().setLoop(0.0, 0.0, false);
    settleTransport();
    toast->dismissNow();
    deliver(*mc_, keyOf("timelineJumpToLocator1"));
    toast->finishMotionForTest();
    ASSERT_TRUE(toast->isToastShown());
    EXPECT_EQ(toast->getMessageForTest(), "No loop locators set");
}

// A tool window hands a global key to the app (makeAppShortcutRelay), so 2 there picks the timeline tool too.
TEST_F(GlobalKeySweep, AToolWindowRelaysTheToolKeyToTheTimeline) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->showBottomDockTab(Tab::Timeline);
    mc_->resized();
    ASSERT_TRUE(mc_->getBottomDock().isTimelineShowing());
    const auto& shortcuts = mc_->getShortcutManager();
    const juce::KeyPress two('2', juce::ModifierKeys(), '2');
    EXPECT_TRUE(synth::ui::isWindowForwardableShortcut(shortcuts, two));
    EXPECT_FALSE(synth::ui::isWindowForwardableShortcut(shortcuts, juce::KeyPress('m', juce::ModifierKeys(), 'm')))
        << "Mute Focused Track acts on a focused row: not relayed";
    panel().setActiveTool(EditTool::Select);
    auto relay = synth::ui::makeAppShortcutRelay(&mc_->getGraphEditor());
    EXPECT_TRUE(relay(two));
    synth::test::flushMessageQueue();
    EXPECT_EQ(panel().getActiveTool(), EditTool::Range);
    panel().setActiveTool(EditTool::Select);
}
