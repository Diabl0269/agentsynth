// VisibleEditorKeySweepTests.cpp -- guard for the bug kind "a key that clashes with nothing works only while one panel
// has focus", for the keys of the clip editors (KeyScope::visibleEditor in ShortcutScope.cpp): each one runs on the
// open editor from every keyboard focus region of a real MainComponent while that editor is on screen, moves the
// keyboard into it, and changes nothing while it is hidden. Keys go through the window as the operating system delivers
// them (RealKeyDelivery.h). GlobalKeySweepTests.cpp is the same guard for the global keys.
//
// A region may keep a chord for itself (Shift+Up on a volume control). Such a pair is listed in kFocusedAreaWins with
// its reason, and the list may only shrink: a pair that runs after all fails too.
#include "../../TestWait.h"
#include "../PianoRoll/PianoRollTestHelpers.h"
#include "AudioEngine/AudioEngine.h"
#include "KeyboardReachFixture.h"
#include "KeyboardSweepShell.h"
#include "Music/MusicalScale.h"
#include "RealKeyDelivery.h"
#include "ShortcutManager/ShortcutScope.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/PianoRoll/Fixes/QuantiseAmountPanel.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollComponent.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollFixes.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollGrooveState.h"
#include "UI/PianoRoll/PreviewSoundRow.h"
#include "UI/PianoRoll/SoundPreview.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorSelection.h"
#include "UI/Timeline/TimelineClipLaneArea/NormalizeLevelPanel.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneProcess.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <gtest/gtest.h>
#include <map>

using namespace synth::test::keyboard_sweep;
using namespace synth::test::real_keys;
using Tab = synth::ui::BottomDockComponent::Tab;
using synth::KeyOwner;

namespace {

struct AreaWins {
    const char* landing; // "<region id> / <control>" as the sweep prints it
    const char* action;
};

const std::vector<AreaWins> kFocusedAreaWins = {
    // Shift+Up and Shift+Down extend the track selection from a focused row.
    {"track header / TimelineTrackHeaderComponent 'Audio #'", "timelineClipGainUp"},
    {"track header / TimelineTrackHeaderComponent 'Audio #'", "timelineClipGainDown"},
    {"track header / TimelineTrackHeaderComponent 'Track #'", "timelineClipGainUp"},
    {"track header / TimelineTrackHeaderComponent 'Track #'", "timelineClipGainDown"},
    // Cmd+Up goes to the mixer's own top bar.
    {"mixer / MixerPanelComponent 'Mixer'", "timelineClipPitchUp"},
};

synth::ui::ToastComponent* findToast(MainComponent& mc) {
    for (auto* child : mc.getChildren())
        if (auto* toast = dynamic_cast<synth::ui::ToastComponent*>(child))
            return toast;
    return nullptr;
}

juce::TextEditor* showingTextField(juce::Component& root) {
    for (auto* child : root.getChildren()) {
        if (auto* field = dynamic_cast<juce::TextEditor*>(child);
            field != nullptr && field->isShowing() && field->isEnabled() && !field->isReadOnly())
            return field;
        if (auto* found = showingTextField(*child))
            return found;
    }
    return nullptr;
}

class VisibleEditorKeySweep : public KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ == nullptr)
            return;
        auto& shortcuts = mc_->getShortcutManager();
        int spare = 0;
        for (const auto& action : actions()) {
            saved_[action] = shortcuts.getBinding(action);
            if (!saved_[action].isValid()) // the unbound verbs get chords nothing else has
                shortcuts.setBinding(action, juce::KeyPress('1' + spare++, kSpareMods, 0));
            const auto bound = keyOf(action);
            if (!saved_[action].isValid())
                EXPECT_EQ(shortcuts.getActionsForKeyPress(bound).size(), 1) << action;
            EXPECT_EQ(synth::visibleEditorActionsForKey(shortcuts, bound), juce::StringArray(action))
                << action << " shares its chord inside the scope";
        }
        EXPECT_GE(spare, 6) << "the unbound verbs";
        auto& doc = mc_->getTimelineDoc();
        for (const auto& track : doc.getTracks())
            (track.kind == synth::TrackKind::Midi ? midiTrack_ : audioTrack_) = track.id;
        auto& process = panel().getClipLaneArea().clipProcess();
        process.onReversePart = [this](const auto&, const auto&) { ++partJobs_; };
        process.onNormalizePart = [this](const auto&, const auto&) { ++partJobs_; };
        mc_->showBottomDockTab(Tab::Timeline);
        // The dock slides open; until it lands the editor is a few pixels tall and its header has no chip to click.
        ASSERT_TRUE(synth::test::waitUntil([this] { return !mc_->isPanelSlideAnimatingForTest(); }));
        mc_->resized();
    }
    void TearDown() override {
        if (mc_ != nullptr)
            for (const auto& [action, key] : saved_)
                mc_->getShortcutManager().setBinding(action, key);
        KeyboardDesktopShell::TearDown();
    }

    static juce::StringArray actions(KeyOwner owner = KeyOwner::none) {
        juce::StringArray out;
        for (const auto& action : synth::taggedSurfaceActions())
            if (const auto scope = synth::shortcutScopeOf(action);
                scope->scope == synth::KeyScope::visibleEditor && (owner == KeyOwner::none || scope->owner == owner))
                out.add(action);
        return out;
    }

    synth::ui::TimelinePanelComponent& panel() { return mc_->getTimelinePanel(); }
    synth::ui::PianoRollComponent& roll() { return panel().getPianoRoll(); }
    juce::Component& editor(KeyOwner owner) {
        return owner == KeyOwner::pianoRoll ? static_cast<juce::Component&>(roll()) : panel().getAudioClipEditor();
    }
    juce::KeyPress keyOf(const juce::String& action) { return asTyped(mc_->getShortcutManager().getBinding(action)); }

    // A fresh clip open in its editor, with something in it for every key of that editor to change.
    void openFresh(KeyOwner owner) {
        auto& doc = mc_->getTimelineDoc();
        if (clip_.isValid()) {
            panel().closePianoRoll();
            panel().closeAudioClipEditor();
            for (const auto trackId : {midiTrack_, audioTrack_})
                while (!doc.getTrack(trackId)->clips.empty())
                    doc.removeClip(doc.getTrack(trackId)->clips.front().id);
        }
        const bool midi = owner == KeyOwner::pianoRoll;
        clip_ = doc.addClip(midi ? midiTrack_ : audioTrack_, 0.0, 8.0, "Clip");
        if (midi) {
            // Off the grid, out of the key, doubled and overlapping.
            for (const auto& [start, pitch, length] : {std::tuple{0.1, 61, 0.3}, std::tuple{0.1, 61, 0.3},
                                                       std::tuple{0.2, 61, 0.3}, std::tuple{2.6, 64, 0.3}}) {
                synth::MidiNote note;
                note.startBeat = start;
                note.pitch = pitch;
                note.lengthBeats = length;
                doc.addNote(clip_, note);
            }
            doc.setClipScale(clip_, synth::makeScaleFromMask(0, 0x0AB5, "Major"), true);
            panel().openPianoRoll(clip_);
        } else {
            doc.setClipAsset(clip_, "Audio/tone.wav", 0.0);
            doc.setClipFades(clip_, 2.0, 2.0);
            panel().openAudioClipEditor(clip_);
            panel().getAudioClipEditor().selection().extendFrom(2.0, 4.0);
        }
        panel().setSnapValue(synth::ui::TimelineViewState::Snap::Quarter);
        partJobs_ = 0;
        mc_->resized();
        synth::test::flushMessageQueue();
        ASSERT_TRUE(midi ? roll().isOpen() : panel().getAudioClipEditor().isOpen());
    }

    // JUCE closes a menu by itself in a process that is not in front, as on the Windows CI machine.
    static bool menusStayOpen() {
#if JUCE_WINDOWS
        return juce::Process::isForegroundProcess();
#else
        return true;
#endif
    }

    // Everything the keys can change, as text.
    juce::String content() {
        juce::String out;
        out << "jobs " << partJobs_;
        for (const auto& track : mc_->getTimelineDoc().getTracks())
            for (const auto& clip : track.clips) {
                out << " | " << clip.startBeat << "+" << clip.lengthBeats << " gain " << clip.gainDb << " fades "
                    << clip.fadeInBeats << "," << clip.fadeOutBeats << " curves " << clip.fadeInCurve << ","
                    << clip.fadeOutCurve << " pitch " << clip.pitchSemitones;
                for (const auto& n : clip.notes)
                    out << " (" << n.startBeat << "," << n.pitch << "," << n.lengthBeats << "," << n.velocity << ")";
            }
        return out;
    }

    synth::ui::GroovePanel* groovePanel() {
        const auto* state = roll().getGrooveStateForTest();
        return state != nullptr ? state->panel() : nullptr;
    }
    void closeGroovePanel() {
        auto* panel = groovePanel();
        if (panel == nullptr)
            return;
        panel->cancel();
        synth::test::waitUntil([this] { return groovePanel() == nullptr && roll().hasKeyboardFocus(true); });
    }
    bool songPlays() {
        juce::AudioBuffer<float> buffer(2, 512);
        juce::MidiBuffer midi;
        mc_->getAudioEngine().processHostBlock(buffer, midi); // the engine takes the transport's command in its block
        return mc_->getAudioEngine().getTransport().getPositionSnapshot().playing;
    }
    std::vector<double> publishedStarts() {
        std::vector<double> starts;
        for (const auto& note : mc_->getAudioEngine().getTimelineSnapshots().beginAudioBlock().notes)
            starts.push_back(note.startBeat);
        return starts;
    }

    static synth::ui::NormalizeLevelPanel* normalizePanelIn(juce::Component& root) {
        if (auto* found = dynamic_cast<synth::ui::NormalizeLevelPanel*>(&root))
            return found;
        for (auto* child : root.getChildren())
            if (auto* found = normalizePanelIn(*child))
                return found;
        return nullptr;
    }
    // The open "Normalize to..." panel: its box sits in the window or, with none, on the desktop.
    synth::ui::NormalizeLevelPanel* normalizePanel() {
        if (auto* found = normalizePanelIn(*mc_->getTopLevelComponent()))
            return found;
        auto& desktop = juce::Desktop::getInstance();
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* found = normalizePanelIn(*desktop.getComponent(i)))
                return found;
        return nullptr;
    }
    // Escape on the "Normalize to..." panel: whether one was open, with the keyboard back in the editor afterwards.
    bool closeNormalizePanel() {
        auto* level = normalizePanel();
        if (level == nullptr)
            return false;
        EXPECT_TRUE(synth::test::waitUntil([&] { return level->fieldForTest().hasKeyboardFocus(false); }));
        deliver(level->fieldForTest(), juce::KeyPress(juce::KeyPress::escapeKey));
        EXPECT_TRUE(synth::test::waitUntil(
            [this] { return normalizePanel() == nullptr && panel().getAudioClipEditor().hasKeyboardFocus(true); }));
        return true;
    }

    // Presses `action` from `from`: whether it changed the clip or opened a menu or panel, leaving neither open.
    bool runs(juce::Component& from, const juce::String& action, Delivery& delivery) {
        const auto before = content();
        const DesktopWatch watch;
        delivery = deliver(from, keyOf(action));
        const bool opensMenu = action == "pianoRollMidiFunctions";
        const bool menu = !watch.opened().empty() || (opensMenu && delivery.handled && !menusStayOpen());
        closeMenus();
        closeGroovePanel();
        const bool level = closeNormalizePanel();
        return menu || level || content() != before;
    }

    // Where the keys of each region land first, the track headers and the ruler, all outside the open editor.
    std::vector<std::pair<std::string, juce::Component*>> landings(KeyOwner owner) {
        std::vector<std::pair<std::string, juce::Component*>> found;
        const auto& registry = mc_->getFocusRegionsForTest();
        for (const auto& region : openRegions()) {
            auto* landing = region.root->getWantsKeyboardFocus() ? region.root : nullptr;
            for (auto* c : synth::ui::focusableDescendants(*region.root))
                if (const auto* own = registry.regionContaining(c); landing == nullptr && own != nullptr &&
                                                                    own->id == region.id &&
                                                                    dynamic_cast<juce::TextEditor*>(c) == nullptr)
                    landing = c;
            if (landing != nullptr && landing != &editor(owner) && !editor(owner).isParentOf(landing))
                found.emplace_back(region.id.toStdString(), landing);
        }
        for (int i = 0; i < panel().getTrackHeaderCount(); ++i)
            found.emplace_back("track header", panel().getTrackHeaderAt(i));
        found.emplace_back("timeline panel", &panel());
        return found;
    }

    // Collapses the dock and waits for its slide to end: until then the editor is still on screen.
    void collapseDock() {
        mc_->toggleBottomPanelFromShortcut();
        ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
        ASSERT_TRUE(synth::test::waitUntil([this] { return !mc_->getBottomDock().isTimelineShowing(); }));
    }

    void sweep(Tab mainView, KeyOwner owner) {
        mc_->setMainViewForTest(mainView);
        if (mainView != Tab::Timeline)
            mc_->showBottomDockTab(Tab::Timeline);
        openFresh(owner);
        ASSERT_TRUE(mc_->getBottomDock().isTimelineShowing());
        size_t from = 0;
        const auto count = landings(owner).size();
        for (; from < count; ++from)
            for (const auto& action : actions(owner)) {
                openFresh(owner);
                const auto places = landings(owner); // the regions rebuild as clips come and go
                ASSERT_LT(from, places.size());
                const auto& [region, control] = places[from];
                if (mainView != Tab::Timeline) // opening every region left another dock tab in front
                    mc_->showBottomDockTab(Tab::Timeline);
                mc_->resized();
                synth::test::flushMessageQueue();
                ASSERT_TRUE(mc_->getBottomDock().isTimelineShowing());
                if (!control->isShowing())
                    break; // a dock tab the editor covers
                const auto name = region + " / " + describe(*control);
                if (!takeFocus(*control)) {
                    unfocusable_.insert(name);
                    break;
                }
                Delivery delivery;
                const bool ran = runs(*control, action, delivery);
                const bool areaWins =
                    std::any_of(kFocusedAreaWins.begin(), kFocusedAreaWins.end(),
                                [&](const AreaWins& w) { return name == w.landing && action == w.action; });
                EXPECT_NE(ran, areaWins) << name << ": " << action << " in main view " << (int)mainView << ", taken by "
                                         << (delivery.handledBy != nullptr ? describe(*delivery.handledBy) : "nothing");
                if (ran) {
                    EXPECT_TRUE(editor(owner).hasKeyboardFocus(true)) << name << ": " << action << " left focus behind";
                    pressedFrom_.insert(name);
                }
            }
    }

    // A region skipped in one main view must have run its keys in another.
    void expectEveryRegionRan() {
        for (const std::string region : {"toolbar", "library", "canvas", "canvasToolbar", "aiPanel", "mixer",
                                         "midiRemote", "dockTabs", "track header", "timeline panel"})
            EXPECT_TRUE(std::any_of(pressedFrom_.begin(), pressedFrom_.end(),
                                    [&](const auto& name) { return name.rfind(region + " / ", 0) == 0; }))
                << "no key ran from " << region;
    }

    static constexpr int kSpareMods =
        juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
    std::map<juce::String, juce::KeyPress> saved_;
    std::set<std::string> pressedFrom_, unfocusable_;
    synth::TrackId midiTrack_, audioTrack_;
    synth::ClipId clip_;
    int partJobs_ = 0;
};

} // namespace

// Regression test for FRO3428: Q, Shift+Q and the other keys of the piano roll acted only with the keyboard inside it.
TEST_F(VisibleEditorKeySweep, EveryPianoRollKeyRunsFromEveryRegionAndMovesTheKeyboardToTheRoll) {
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer})
        sweep(view, KeyOwner::pianoRoll);
    for (const auto& name : unfocusable_)
        std::cout << "could not take focus: " << name << "\n";
    expectEveryRegionRan();
}

TEST_F(VisibleEditorKeySweep, EveryAudioClipEditorKeyRunsFromEveryRegionAndMovesTheKeyboardToTheEditor) {
    for (const Tab view : {Tab::Canvas, Tab::Timeline, Tab::Mixer})
        sweep(view, KeyOwner::audioClipEditor);
    expectEveryRegionRan();
}

// Closed, behind a collapsed dock, or behind another dock tab: the key is let go, silently, and nothing moves.
TEST_F(VisibleEditorKeySweep, WithTheEditorHiddenEveryKeyIsLetGoAndChangesNothing) {
    auto* toast = findToast(*mc_);
    ASSERT_NE(toast, nullptr);
    mc_->setMainViewForTest(Tab::Canvas);
    enum Hidden { Closed, Collapsed, OtherTab };
    for (const auto owner : {KeyOwner::pianoRoll, KeyOwner::audioClipEditor})
        for (const auto hidden : {Closed, Collapsed, OtherTab}) {
            mc_->showBottomDockTab(Tab::Timeline);
            openFresh(owner);
            // The lanes answer the audio keys too: a selected clip must not be edited from the canvas.
            panel().getClipSelection().setSelection({clip_});
            if (hidden == Closed) {
                panel().closePianoRoll();
                panel().closeAudioClipEditor();
            } else if (hidden == Collapsed) {
                collapseDock();
            } else {
                mc_->getBottomDock().setActiveTab(Tab::Mixer);
            }
            mc_->resized();
            ASSERT_EQ(mc_->getBottomDock().isTimelineShowing(), hidden == Closed);
            ASSERT_TRUE(takeFocus(mc_->getGraphEditor()));
            for (const auto& action : actions(owner)) {
                toast->dismissNow();
                Delivery delivery;
                EXPECT_FALSE(runs(mc_->getGraphEditor(), action, delivery)) << action << ", hidden way " << hidden;
                EXPECT_FALSE(delivery.handled) << action << " was swallowed, hidden way " << hidden;
                EXPECT_FALSE(toast->isToastShown()) << action << ", hidden way " << hidden;
                EXPECT_TRUE(mc_->getGraphEditor().hasKeyboardFocus(true)) << action << " moved the keyboard";
            }
        }
}

// The dock collapses with the keyboard inside the roll: the keys that follow must not reach the hidden notes.
TEST_F(VisibleEditorKeySweep, CollapsingTheDockWithTheKeyboardInTheRollStopsItsKeys) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->showBottomDockTab(Tab::Timeline);
    openFresh(KeyOwner::pianoRoll);
    ASSERT_TRUE(takeFocus(roll()));
    collapseDock();
    for (const auto& action : actions(KeyOwner::pianoRoll)) {
        Delivery delivery;
        EXPECT_FALSE(runs(*mc_, action, delivery)) << action;
    }
}

// Regression test for FRO3428: Shift+Q from a track header. The Groove panel opens with the keyboard on its mode, and
// every control is reached and worked from there.
TEST_F(VisibleEditorKeySweep, ShiftQFromATrackHeaderOpensTheGroovePanelAndTheKeyboardWorksAllOfIt) {
    openFresh(KeyOwner::pianoRoll);
    auto* header = panel().getTrackHeaderAt(0);
    ASSERT_NE(header, nullptr);
    ASSERT_TRUE(takeFocus(*header));
    const auto before = content();
    const auto starts = publishedStarts();
    deliver(*header, keyOf("pianoRollQuantiseGroove"));
    auto* groove = groovePanel();
    ASSERT_NE(groove, nullptr);
    ASSERT_TRUE(synth::test::waitUntil([&] { return groove->modeSwitchForTest().hasKeyboardFocus(true); }));
    EXPECT_NE(publishedStarts(), starts) << "heard from the moment it opens";
    EXPECT_EQ(content(), before) << "and only heard";

    using synth::ui::GrooveMode;
    const auto focused = [] { return juce::Component::getCurrentlyFocusedComponent(); };
    const auto press = [&](int code) {
        ASSERT_NE(focused(), nullptr);
        deliver(*focused(), juce::KeyPress(code));
    };
    const auto spacePlaysAndStops = [&](juce::Component& from) {
        ASSERT_TRUE(takeFocus(from));
        for (const bool want : {true, false}) {
            deliver(from, kSpace);
            EXPECT_TRUE(synth::test::waitUntil([&] { return songPlays() == want; }, 2000)) << want;
        }
    };
    press(juce::KeyPress::rightKey);
    EXPECT_EQ(groove->choice().mode, GrooveMode::Drift);
    press(juce::KeyPress::rightKey);
    EXPECT_EQ(groove->choice().mode, GrooveMode::Drift) << "Clip feel has no other clip to copy";
    press(juce::KeyPress::leftKey);
    EXPECT_EQ(groove->choice().mode, GrooveMode::Swing);

    press(juce::KeyPress::tabKey);
    EXPECT_TRUE(groove->amountSliderForTest().hasKeyboardFocus(false));
    const int amount = groove->choice().amount();
    press(juce::KeyPress::upKey);
    EXPECT_GT(groove->choice().amount(), amount);
    press(juce::KeyPress::tabKey);
    EXPECT_TRUE(groove->amountSliderForTest().hasKeyboardFocus(true)) << "its number, to type one";
    press(juce::KeyPress::tabKey);
    EXPECT_TRUE(groove->soundRowForTest().switchButton().hasKeyboardFocus(true));
    press(juce::KeyPress::tabKey);
    EXPECT_TRUE(groove->cancelButtonForTest().hasKeyboardFocus(true));
    press(juce::KeyPress::tabKey);
    EXPECT_TRUE(groove->applyButtonForTest().hasKeyboardFocus(true));

    for (juce::Component* from : std::initializer_list<juce::Component*>{
             &groove->modeSwitchForTest(), &groove->amountSliderForTest(), &groove->soundRowForTest().switchButton(),
             &groove->applyButtonForTest()})
        spacePlaysAndStops(*from);
    EXPECT_TRUE(groove->soundRowForTest().isOn());
    EXPECT_EQ(content(), before);

    ASSERT_TRUE(takeFocus(groove->amountSliderForTest()));
    press(juce::KeyPress::escapeKey);
    EXPECT_EQ(publishedStarts(), starts) << "Escape puts the sound back at once, not when the panel has faded";
    ASSERT_TRUE(synth::test::waitUntil([&] { return groovePanel() == nullptr; }));
    EXPECT_EQ(content(), before);
    EXPECT_TRUE(synth::test::waitUntil([&] { return roll().hasKeyboardFocus(true); }));

    deliver(roll(), keyOf("pianoRollQuantiseGroove"));
    groove = groovePanel();
    ASSERT_NE(groove, nullptr);
    ASSERT_TRUE(takeFocus(groove->amountSliderForTest()));
    press(juce::KeyPress::returnKey);
    EXPECT_NE(content(), before) << "Return applies";
    EXPECT_FALSE(roll().getFixes().sound().isOpen());
}

// The Quantise amount panel, its sibling: the keyboard lands on the slider and goes back to the roll.
TEST_F(VisibleEditorKeySweep, TheQuantiseAmountPanelOpensOnItsSliderAndGivesTheKeyboardBack) {
    openFresh(KeyOwner::pianoRoll);
    ASSERT_TRUE(takeFocus(roll()));
    auto& fixes = roll().getFixes();
    const auto panelOf = [&] { return dynamic_cast<synth::ui::QuantiseAmountPanel*>(fixes.amountPanel()); };
    ASSERT_TRUE(fixes.showAmountPanel());
    ASSERT_NE(panelOf(), nullptr);
    EXPECT_TRUE(synth::test::waitUntil([&] { return panelOf()->amountSliderForTest().hasKeyboardFocus(false); }));
    panelOf()->cancel();
    ASSERT_TRUE(synth::test::waitUntil([&] { return panelOf() == nullptr; }));
    EXPECT_TRUE(synth::test::waitUntil([&] { return roll().hasKeyboardFocus(true); }));
}

// Whatever takes the clip away takes the change being tried out with it: closing the clip, a new project, an undo.
TEST_F(VisibleEditorKeySweep, TheGroovePanelsSoundEndsWithItsClip) {
    const auto trying = [&] { return roll().getFixes().sound().isHeard(); };
    const auto openPanel = [&] {
        openFresh(KeyOwner::pianoRoll);
        const auto starts = publishedStarts();
        EXPECT_TRUE(roll().showGroovePanel());
        EXPECT_TRUE(trying());
        EXPECT_NE(publishedStarts(), starts);
        return starts;
    };
    auto starts = openPanel();
    panel().closePianoRoll();
    EXPECT_FALSE(trying());
    EXPECT_EQ(publishedStarts(), starts);

    starts = openPanel();
    const auto other = mc_->getTimelineDoc().addClip(midiTrack_, 16.0, 4.0, "Other");
    panel().openPianoRoll(other);
    EXPECT_FALSE(trying());
    EXPECT_EQ(publishedStarts(), starts);

    openPanel();
    mc_->getTimelineDoc().fromVar(synth::TimelineDoc().toVar()); // another project's timeline
    roll().refreshFromDoc();
    EXPECT_FALSE(trying());
    mc_->getAudioEngine().publishTimeline(mc_->getTimelineDoc());
    EXPECT_TRUE(publishedStarts().empty());
    EXPECT_TRUE(synth::test::waitUntil([&] { return groovePanel() == nullptr; })) << "the panel closes with its clip";
}

// Every row of the MIDI functions menu runs an edit: Return right after the key takes the first one that can run.
TEST_F(VisibleEditorKeySweep, ShiftFFromATrackHeaderLightsTheFirstFunction) {
    if (!menusStayOpen())
        GTEST_SKIP() << "menus close by themselves here";
    openFresh(KeyOwner::pianoRoll);
    auto* header = panel().getTrackHeaderAt(0);
    ASSERT_TRUE(takeFocus(*header));
    const auto before = content();
    deliver(*header, keyOf("pianoRollMidiFunctions"));
    deliver(*header, kReturn);
    EXPECT_TRUE(synth::test::waitUntil([&] { return content() != before; }));
    closeMenus();
}

TEST_F(VisibleEditorKeySweep, ATextFieldStillTypesTheLetter) {
    openFresh(KeyOwner::pianoRoll);
    if (!mc_->isAiPanelConfiguredVisible())
        mc_->simulateToggleAiPanelClick();
    mc_->resized();
    auto* field = showingTextField(*mc_);
    ASSERT_NE(field, nullptr);
    ASSERT_TRUE(takeFocus(*field));
    field->clear();
    const auto before = content();
    deliver(*field, keyOf("pianoRollQuantise"));
    EXPECT_EQ(field->getText(), "q");
    EXPECT_EQ(content(), before);
    EXPECT_TRUE(field->hasKeyboardFocus(true));
}

// A tool window passes the key on only while the editor is on screen; hidden, it stays unhandled in that window.
TEST_F(VisibleEditorKeySweep, AToolWindowRelaysTheKeyOnlyWhileTheEditorIsOnScreen) {
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->showBottomDockTab(Tab::Timeline);
    openFresh(KeyOwner::pianoRoll);
    ASSERT_TRUE(takeFocus(mc_->getGraphEditor()));
    auto relay = synth::ui::makeAppShortcutRelay(&mc_->getGraphEditor());
    const auto q = keyOf("pianoRollQuantise");
    auto before = content();
    EXPECT_TRUE(relay(q));
    synth::test::flushMessageQueue();
    EXPECT_NE(content(), before);
    EXPECT_FALSE(relay(keyOf("timelineClipPitchUp"))) << "the audio editor is not the one open";

    openFresh(KeyOwner::pianoRoll);
    collapseDock();
    before = content();
    EXPECT_FALSE(relay(q)) << "the window would swallow a key nobody acts on";
    synth::test::flushMessageQueue();
    EXPECT_EQ(content(), before);
}

// The timeline in a window of its own counts as on screen, whatever the dock shows.
TEST_F(VisibleEditorKeySweep, TheKeyReachesTheRollInADetachedTimelineWindow) {
    const synth::test::PersistedKeysGuard keep(juce::StringArray{"detachedPanelBothPlaces"});
    mc_->setMainViewForTest(Tab::Canvas);
    mc_->showBottomDockTab(Tab::Timeline);
    openFresh(KeyOwner::pianoRoll);
    auto* detach = mc_->getBottomDock().getDetachIcon(Tab::Timeline);
    ASSERT_NE(detach, nullptr);
    detach->onClick();
    synth::test::flushMessageQueue();
    ASSERT_TRUE(mc_->getBottomDock().getTimelineHost().isDetached());
    ASSERT_TRUE(roll().isOpen());
    const auto before = content();
    EXPECT_TRUE(mc_->keyPressed(keyOf("pianoRollQuantise")));
    EXPECT_NE(content(), before);
    mc_->getBottomDock().getTimelineHost().getDetachedWindowForTest()->closeButtonPressed();
    synth::test::flushMessageQueue();
}

// The drum machine has none of these keys: with it open they are let go, never sent to the closed roll.
TEST_F(VisibleEditorKeySweep, WithTheDrumMachineShowingTheKeysAreLetGo) {
    openFresh(KeyOwner::pianoRoll);
    panel().closePianoRoll();
    panel().openDrumMachine(clip_);
    mc_->resized();
    ASSERT_TRUE(panel().clipEditorOpen());
    auto* header = panel().getTrackHeaderAt(0);
    for (const auto& action : actions(KeyOwner::pianoRoll)) {
        ASSERT_TRUE(takeFocus(*header));
        Delivery delivery;
        EXPECT_FALSE(runs(*header, action, delivery)) << action;
        EXPECT_FALSE(delivery.handled) << action;
    }
    panel().closeDrumMachine();
}

// A key with nothing to act on says why inside the editor, from a header as from the editor itself.
TEST_F(VisibleEditorKeySweep, AKeyWithNothingToActOnSaysWhy) {
    openFresh(KeyOwner::pianoRoll);
    auto* header = panel().getTrackHeaderAt(0);
    const auto said = [&](const juce::String& action) {
        takeFocus(*header);
        const auto before = content();
        const auto delivery = deliver(*header, keyOf(action));
        EXPECT_TRUE(delivery.handled) << action;
        EXPECT_EQ(content(), before) << action;
        return roll().getFixes().noteText();
    };
    mc_->getTimelineDoc().setClipScale(clip_, std::nullopt, false);
    EXPECT_TRUE(said("pianoRollQuantisePitches").contains("No key set"));
    panel().setSnapValue(synth::ui::TimelineViewState::Snap::Off);
    for (const char* action : {"pianoRollQuantise", "pianoRollQuantiseLength", "pianoRollQuantiseGroove"})
        EXPECT_TRUE(said(action).contains("The grid is off")) << action;
    panel().setSnapValue(synth::ui::TimelineViewState::Snap::Quarter);

    auto& doc = mc_->getTimelineDoc();
    const auto notes = doc.getClip(clip_)->notes;
    for (const auto& note : notes)
        doc.removeNote(note.id);
    for (const auto& action : actions(KeyOwner::pianoRoll))
        EXPECT_TRUE(said(action).contains("No notes")) << action;

    openFresh(KeyOwner::audioClipEditor);
    panel().getAudioClipEditor().selection().clear();
    auto* toast = findToast(*mc_);
    ASSERT_NE(toast, nullptr);
    for (const char* action :
         {"timelineClipReverse", "timelineClipNormalize", "timelineClipNormalizeTo", "timelineClipKeepSelection"}) {
        toast->dismissNow();
        takeFocus(*header);
        deliver(*header, keyOf(action));
        toast->finishMotionForTest();
        EXPECT_TRUE(toast->isToastShown() && toast->getMessageForTest() == "Select a part of the audio first")
            << action;
    }
}
