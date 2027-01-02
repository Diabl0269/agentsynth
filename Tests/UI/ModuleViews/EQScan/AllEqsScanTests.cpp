// AllEqsScanTests.cpp -- the whole-song scan in the All EQs window (docs/layout/visualizers.md
// #scanning-the-whole-song), in the whole app with a scan that answers what the test tells it: which rows get a count,
// the lines at the foot, what a press on the button does, every way the popover closes, and the keys.

#include "../../../TestEnv.h"
#include "../../Graph/CardBody/CardCanvas.h"
#include "../../Layout/RealKeyDelivery.h"
#include "../AllEqs/AllEqsAppRig.h"
#include "AutomationLaunch.h"
#include "FakeEqClashScan.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/ModuleViews/EQScan/EqClashPlacesPopover.h"
#include "UI/ModuleViews/EQScan/EqScanResultLine.h"

namespace {
using namespace synth::ui;
using State = EqClashScan::State;
namespace real_keys = synth::test::real_keys;

const juce::KeyPress kTab(juce::KeyPress::tabKey),
    kBackTab(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0), kUp(juce::KeyPress::upKey),
    kDown(juce::KeyPress::downKey), kLeft(juce::KeyPress::leftKey), kRight(juce::KeyPress::rightKey),
    kReturn(juce::KeyPress::returnKey), kHome(juce::KeyPress::homeKey), kEnd(juce::KeyPress::endKey),
    kEscape(juce::KeyPress::escapeKey);

/** Three tracks, the EQ of the first edited. Track 1 clashes with it in `kPlaces` places, track 2 in one. */
struct ScanRig : synth::test::AllEqsAppRig {
    static constexpr int kPlaces = 11;
    synth::test::FakeEqClashScan* scan = nullptr; // the canvas's
    std::vector<juce::String> strips;             // of the tracks that are not edited
    std::unique_ptr<juce::Component> content;
    std::unique_ptr<juce::CallOutBox> box;

    explicit ScanRig(bool native = false)
        : AllEqsAppRig(native) {
        app->simulateAddAudioTrackClick();
        synth::test::flushMessageQueue();
        auto made = std::make_unique<synth::test::FakeEqClashScan>();
        scan = made.get();
        app->getGraphEditor().getCardKeyboard().setEqClashScan(std::move(made));
        AllEqsHost::takeLastAnnouncementForTest();
        open(0);
        for (const auto& track : list().comparableTracks())
            strips.push_back(track.id);
        EXPECT_EQ(strips.size(), 2u);
        std::vector<synth::ClashPlace> places;
        for (int i = 0; i < kPlaces; ++i)
            places.push_back(scan->place(8 * i + 1, 8 * i + 4));
        scan->add(edited(), strips[0], places);
        scan->add(edited(), strips[1], {scan->place(17, 17)});
        if (!native)
            standInForThePopoverWindow();
    }
    ~ScanRig() {
        synth::ui::test_hooks::popoverLauncherForTest() = {};
        host().close();
        box.reset();
        content.reset();
    }
    void standInForThePopoverWindow() {
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> opened,
                                                                 juce::Rectangle<int> area) {
            box.reset();
            content = std::move(opened);
            box = std::make_unique<juce::CallOutBox>(*content, area, app.get());
            return box.get();
        };
    }

    juce::String edited() { return host().getEditedEq(); }
    AllEqsShell& shell() { return host().getWindow()->getShell(); }
    AllEqsTrackList& list() { return shell().getList(); }
    EqScanButton& button() { return shell().getToolbar().getScanButton(); }
    EqClashCount* count(int i) { return list().findCount(strips[(size_t)i]); }
    EqClashPlacesPopover* places() { return host().getPlacesForTest(); }
    juce::String result() { return list().getScanResult().getText(); }
    juce::String note() { return list().getScanResult().getNote(); }
    juce::String editedName() { return list().getDirectory().rowOfEq(edited())->channel; }

    static void press(juce::Button& pressed) {
        pressed.triggerClick();
        synth::test::flushMessageQueue();
    }
    void finish() {
        press(button());
        ASSERT_EQ(scan->state(), State::Scanning);
        scan->change(State::Done);
    }
    void openPlaces(int i) {
        ASSERT_NE(count(i), nullptr);
        press(*count(i));
        ASSERT_NE(places(), nullptr);
        ASSERT_TRUE(count(i)->isOpen());
    }
    /** Closed, or on its way out. */
    bool placesClosed() {
        return places() == nullptr || (box != nullptr && (PopupMotion::isDismissing(*box) || !box->isVisible()));
    }
};
} // namespace

// ---- The counts ----

TEST(AllEqsScan, AFinishedScanCountsOnTheTracksThatClashAndNowhereElse) {
    ScanRig rig;
    for (const auto& key : rig.list().listedKeys())
        EXPECT_FALSE(rig.list().findRow(key)->showsCount()) << "before the first scan";
    rig.finish();
    std::map<juce::String, juce::String> shown;
    for (const auto& key : rig.list().listedKeys())
        if (auto* row = rig.list().findRow(key); row->showsCount())
            shown[key] = row->getCount().getButtonText();
    EXPECT_EQ(shown, (std::map<juce::String, juce::String>{{rig.strips[0], "11"}, {rig.strips[1], "1"}}));
    EXPECT_FALSE(rig.list().getPlayingRow().showsCount());
    const auto name = rig.list().findRow(rig.strips[1])->getLook().row.channel;
    EXPECT_EQ(rig.count(1)->getTooltip(), "1 place in the song where " + name + " clashes with " + rig.editedName());
}

// Even when the scan has places for them: the count speaks for one track.
TEST(AllEqsScan, AFolderAndABusGetNoCount) {
    using Kind = EqDirectoryRow::Kind;
    ScanRig rig;
    auto& doc = rig.app->getTimelineDoc();
    const auto& tracks = doc.getTracks();
    ASSERT_TRUE(doc.groupTracks({tracks[1].id, tracks[2].id}, "Drums", 0xff808080).isValid());
    auto& graph = rig.app->getAudioEngine().getGraph();
    juce::AudioProcessorGraph::NodeID strip;
    for (const auto* node : graph.getNodes())
        if (node->properties["uuid"].toString() == rig.strips[0])
            strip = node->nodeID;
    const auto bus = graph.addNode(synth::AIStateMapper::createModule("Channel Strip"));
    synth::AIStateMapper::ensureNodeUuid(bus.get());
    ASSERT_GE(synth::addSend(graph, strip, bus->nodeID), 0);
    synth::test::flushMessageQueue();
    rig.list().refresh();
    for (const auto& row : rig.list().getDirectory().rows)
        for (const auto& id : {row.key, row.strip})
            if (id.isNotEmpty())
                rig.scan->add(rig.edited(), id, {rig.scan->place(5, 8)});
    rig.finish();

    std::map<Kind, int> listed, counted;
    for (const auto& key : rig.list().listedKeys()) {
        const auto* row = rig.list().findRow(key);
        ++listed[row->getLook().row.kind];
        counted[row->getLook().row.kind] += row->showsCount() ? 1 : 0;
    }
    EXPECT_GE(listed[Kind::Folder], 1);
    EXPECT_GE(listed[Kind::Bus], 1);
    EXPECT_EQ(counted[Kind::Folder], 0);
    EXPECT_EQ(counted[Kind::Bus], 0);
    EXPECT_EQ(counted[Kind::Track], 2) << "the two tracks in the folder";
    EXPECT_EQ(rig.result(), "2 tracks clash with " + rig.editedName());
}

TEST(AllEqsScan, ATrackThatNoLongerClashesLosesItsCount) {
    ScanRig rig;
    rig.finish();
    rig.scan->places[{rig.edited(), rig.strips[1]}].clear();
    rig.scan->change(State::Scanning);
    rig.scan->change(State::Done);
    EXPECT_NE(rig.count(0), nullptr);
    EXPECT_EQ(rig.count(1), nullptr);
    EXPECT_EQ(rig.result(), "1 track clashes with " + rig.editedName());
}

TEST(AllEqsScan, AnotherEqHasCountsOfItsOwnFromTheSameScan) {
    ScanRig rig;
    rig.finish();
    const auto other = rig.list().findRow(rig.strips[1])->getLook().row.eq();
    const auto first = rig.list().getDirectory().rowOfEq(rig.edited())->strip;
    rig.scan->add(other, first, {rig.scan->place(1, 2), rig.scan->place(5, 6)});
    rig.host().showEq(other);
    synth::test::flushMessageQueue();
    ASSERT_EQ(rig.edited(), other);
    ASSERT_NE(rig.list().findCount(first), nullptr);
    EXPECT_EQ(rig.list().findCount(first)->getButtonText(), "2");
    EXPECT_EQ(rig.count(0), nullptr);
    EXPECT_EQ(rig.count(1), nullptr) << "the edited one has none";
    EXPECT_EQ(rig.result(), "1 track clashes with " + rig.editedName());
    EXPECT_EQ(rig.scan->starts, 1);
}

TEST(AllEqsScan, AnEditLeavesTheCountsAsOldOnes) {
    ScanRig rig;
    rig.finish();
    rig.scan->change(State::Stale);
    ASSERT_NE(rig.count(0), nullptr);
    EXPECT_TRUE(rig.count(0)->getLook().stale);
    EXPECT_EQ(rig.button().getButtonText(), "Scan again");
    EXPECT_TRUE(rig.button().getToggleState());
    EXPECT_EQ(rig.result(), "The song changed since the scan");
    rig.press(rig.button());
    EXPECT_TRUE(rig.count(0)->getLook().stale) << "still the older result while the new scan runs";
    rig.scan->change(State::Done);
    EXPECT_FALSE(rig.count(0)->getLook().stale);
}

// ---- The words and the screen reader ----

TEST(AllEqsScan, TheResultIsWrittenAndSaidOnce) {
    struct Case {
        const char* what;
        std::function<void(ScanRig&)> prepare;
        std::function<juce::String(const juce::String&)> says;
        const char* note;
    };
    const Case cases[] = {
        {"clashes", [](ScanRig&) {}, [](const auto& name) { return "2 tracks clash with " + name; }, ""},
        {"none",
         [](ScanRig& rig) {
             for (auto& [key, places] : rig.scan->places)
                 places.clear();
         },
         [](const auto& name) { return "Nothing clashes with " + name; }, ""},
        {"silent", [](ScanRig& rig) { rig.scan->silent.insert(rig.edited()); },
         [](const auto& name) { return name + " is silent in the song"; }, ""},
        {"solo", [](ScanRig& rig) { rig.scan->shownNote = "Solo is on: only soloed tracks were scanned"; },
         [](const auto& name) { return "2 tracks clash with " + name; }, "Solo is on: only soloed tracks were scanned"},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.what);
        ScanRig rig;
        c.prepare(rig);
        rig.finish();
        const auto wanted = c.says(rig.editedName());
        EXPECT_EQ(rig.result(), wanted);
        EXPECT_EQ(rig.note(), c.note);
        const juce::String note(c.note);
        EXPECT_EQ(AllEqsHost::takeLastAnnouncementForTest(), note.isEmpty() ? wanted : wanted + ". " + note);
        rig.scan->change(State::Stale);
        rig.scan->change(State::Done);
        EXPECT_EQ(AllEqsHost::takeLastAnnouncementForTest(), juce::String()) << "an undo back is no new result";
    }
}

TEST(AllEqsScan, AStoppedScanAnnouncesNothing) {
    ScanRig rig;
    rig.finish();
    AllEqsHost::takeLastAnnouncementForTest();
    rig.press(rig.button());
    ASSERT_EQ(rig.scan->state(), State::Scanning);
    rig.press(rig.button());
    EXPECT_EQ(rig.scan->cancels, 1);
    EXPECT_EQ(rig.scan->state(), State::Done) << "the older result again";
    EXPECT_EQ(rig.count(0)->getButtonText(), "11");
    EXPECT_EQ(AllEqsHost::takeLastAnnouncementForTest(), juce::String());
}

TEST(AllEqsScan, ARefusedPressSaysWhyUntilItNoLongerHolds) {
    ScanRig rig;
    rig.scan->eqs.clear(); // never scanned
    rig.scan->refusal = "Stop recording to scan the song";
    rig.press(rig.button());
    EXPECT_EQ(rig.scan->starts, 0);
    EXPECT_EQ(rig.result(), "Stop recording to scan the song");
    EXPECT_EQ(AllEqsHost::takeLastAnnouncementForTest(), "Stop recording to scan the song");
    rig.scan->refusal.clear();
    rig.scan->sendSynchronousChangeMessage();
    EXPECT_EQ(rig.result(), juce::String());
    EXPECT_EQ(rig.button().getTooltip(), "Scan the song for clashes");
}

TEST(AllEqsScan, AnEqAddedAfterTheScanAsksForAnother) {
    ScanRig rig;
    rig.finish();
    rig.scan->eqs.erase(rig.edited());
    rig.scan->eqs.insert("another");
    rig.scan->sendSynchronousChangeMessage();
    EXPECT_EQ(rig.result(), "Scan again to check " + rig.editedName());
    EXPECT_EQ(rig.count(0), nullptr);
}

// ---- The button in the window ----

TEST(AllEqsScan, WithNoScanToOfferThereIsNoButton) {
    AllEqsHost::setCreatesNativeWindowsForTest(false);
    {
        cardbody_test::CardCanvas canvas; // no app around it
        const auto eq = canvas.add(synth::AIStateMapper::createModule("Parametric EQ"), 0, 0);
        canvas.editor.updateComponents();
        canvas.card(eq)->openEqWindow();
        synth::test::flushMessageQueue();
        auto* window = canvas.editor.getCardKeyboard().getAllEqs().getWindow();
        ASSERT_NE(window, nullptr);
        EXPECT_FALSE(window->getShell().getToolbar().getScanButton().isVisible());
    }
    AllEqsHost::setCreatesNativeWindowsForTest(true);
}

TEST(AllEqsScan, TheToolbarStandsStillThroughAScan) {
    ScanRig rig;
    const auto bounds = rig.button().getBounds();
    const auto spectrum = rig.shell().getToolbar().getSpectrumToggle().getBounds();
    const auto still = [&] {
        EXPECT_EQ(rig.button().getBounds(), bounds);
        EXPECT_EQ(rig.shell().getToolbar().getSpectrumToggle().getBounds(), spectrum);
    };
    rig.press(rig.button());
    for (const double progress : {0.0, 0.09, 0.5, 1.0}) {
        rig.scan->shownProgress = progress;
        rig.scan->sendSynchronousChangeMessage();
        EXPECT_EQ(rig.button().getButtonText(), juce::String(juce::roundToInt(progress * 100)) + "%");
        still();
    }
    rig.scan->change(State::Done);
    still();
    rig.scan->change(State::Stale);
    still();
}

TEST(AllEqsScan, NothingInTheWindowOverlapsAtAnyWidth) {
    ScanRig rig;
    rig.scan->shownNote = "Solo is on: only soloed tracks were scanned";
    rig.finish();
    auto& toolbar = rig.shell().getToolbar();
    for (const int width : {AllEqsShell::kMinWidth, 499, 500, 640, 1200}) {
        SCOPED_TRACE(width);
        rig.shell().setSize(width, AllEqsShell::kMinHeight);
        const juce::Component* const order[] = {&toolbar.getListButton(), &toolbar.getSpectrumToggle(), &rig.button(),
                                                toolbar.findChildWithID("eqSuggest")};
        for (int i = 0; i < 4; ++i) {
            ASSERT_NE(order[i], nullptr);
            EXPECT_TRUE(toolbar.getLocalBounds().contains(order[i]->getBounds())) << i;
            if (i > 0) {
                EXPECT_GE(order[i]->getX(), order[i - 1]->getRight()) << i;
            }
        }
        EXPECT_EQ(rig.button().getWidth(),
                  toolbar.getWidth() < 500 ? EqScanButton::compactWidth() : EqScanButton::idealWidth());
    }
    auto& list = rig.list();
    auto& line = list.getScanResult();
    EXPECT_EQ(line.getBottom(), list.getHeight());
    EXPECT_EQ(list.getRowsArea().getBottom(), line.getY());
    auto* row = list.findRow(rig.strips[0]);
    EXPECT_GE(row->getCount().getX(), row->getTickBox().getRight());
    EXPECT_LE(row->getCount().getRight(), row->getWidth());
}

TEST(AllEqsScan, APressWithTheListHiddenOpensIt) {
    ScanRig rig;
    rig.shell().getListPane().setOpen(false);
    rig.press(rig.button());
    EXPECT_TRUE(rig.shell().getListPane().isShown());
    EXPECT_EQ(rig.scan->starts, 1);
    rig.shell().getListPane().setOpen(false);
    rig.press(rig.button());
    EXPECT_FALSE(rig.shell().getListPane().isShown()) << "stopping needs no list";
    EXPECT_EQ(rig.scan->cancels, 1);
}

TEST(AllEqsScan, SuggestWaitsUntilTheScanEnds) {
    ScanRig rig;
    auto* suggest = dynamic_cast<juce::Button*>(rig.shell().getToolbar().findChildWithID("eqSuggest"));
    ASSERT_NE(suggest, nullptr);
    const auto before = suggest->getTooltip();
    rig.press(rig.button());
    EXPECT_EQ(suggest->getTooltip(), "The song is being scanned. Wait until that ends, or stop it.");
    rig.scan->change(State::Done);
    EXPECT_EQ(suggest->getTooltip(), before);
}

TEST(AllEqsScan, ClosingTheWindowStopsTheScan) {
    ScanRig rig;
    rig.press(rig.button());
    rig.host().getWindow()->closeButtonPressed();
    synth::test::flushMessageQueue();
    EXPECT_NE(rig.scan->state(), State::Scanning);
    rig.open(0);
    EXPECT_EQ(rig.count(0)->getButtonText(), "11") << "a new window shows the result there is";
}

// ---- The popover in the window ----

TEST(AllEqsScan, ACountOpensItsPlacesAndClosesThem) {
    ScanRig rig;
    rig.finish();
    rig.openPlaces(0);
    EXPECT_EQ(rig.places()->getRows().size(), (size_t)ScanRig::kPlaces);
    EXPECT_EQ(rig.places()->getView().edited, rig.editedName());
    EXPECT_FALSE(rig.places()->getView().current.has_value()) << "nobody has jumped yet";
    rig.press(*rig.count(0));
    EXPECT_TRUE(rig.placesClosed());
    EXPECT_FALSE(rig.count(0)->isOpen());
}

TEST(AllEqsScan, ARowGoesThereAndIsPlayingHereUntilTheLoopMoves) {
    ScanRig rig;
    rig.finish();
    rig.openPlaces(0);
    rig.press(*rig.places()->getRows()[3]);
    ASSERT_TRUE(rig.scan->at.has_value());
    EXPECT_EQ(rig.scan->at->firstBar, 25);
    EXPECT_EQ(rig.places()->getView().current, 3);
    EXPECT_FALSE(rig.placesClosed()) << "it stays for the next one";
    rig.scan->at.reset();
    rig.scan->sendSynchronousChangeMessage();
    EXPECT_FALSE(rig.places()->getView().current.has_value());
}

TEST(AllEqsScan, EveryChangeUnderThePopoverClosesIt) {
    const std::pair<const char*, std::function<void(ScanRig&)>> triggers[] = {
        {"the list hides", [](ScanRig& rig) { rig.shell().getListPane().setOpen(false); }},
        {"another EQ is edited", [](ScanRig& rig) { rig.host().showEq(rig.uuid(1)); }},
        {"a new scan starts", [](ScanRig& rig) { rig.scan->start(); }},
        {"the track is deleted",
         [](ScanRig& rig) { rig.app->deleteTrackForTest(rig.app->getTimelineDoc().getTracks()[1].id); }},
        {"its places are gone", [](ScanRig& rig) { rig.scan->closeForAnotherProject(); }},
        {"the window closes", [](ScanRig& rig) { rig.host().getWindow()->closeButtonPressed(); }},
        {"the window is deleted", [](ScanRig& rig) { rig.host().close(); }},
    };
    for (const bool whileItFadesIn : {false, true}) {
        for (const auto& [name, happens] : triggers) {
            SCOPED_TRACE(juce::String(name) + (whileItFadesIn ? ", mid-animation" : ""));
            PopupMotion::setAnimateOffScreenForTest(whileItFadesIn);
            FadeVisibility::setAnimateOffScreenForTest(whileItFadesIn);
            ScanRig rig;
            rig.finish();
            rig.openPlaces(0);
            happens(rig);
            synth::test::flushMessageQueue();
            EXPECT_TRUE(rig.placesClosed());
            if (rig.host().getWindow() != nullptr && rig.count(0) != nullptr) {
                EXPECT_FALSE(rig.count(0)->isOpen());
            }
            PopupMotion::setAnimateOffScreenForTest(false);
            FadeVisibility::setAnimateOffScreenForTest(false);
        }
    }
}

TEST(AllEqsScan, AnEditKeepsThePopoverAndMarksItsPlacesOld) {
    ScanRig rig;
    rig.finish();
    rig.openPlaces(0);
    rig.scan->change(State::Stale);
    EXPECT_FALSE(rig.placesClosed());
    EXPECT_TRUE(rig.places()->getView().stale);
    EXPECT_TRUE(rig.places()->getFootNote().startsWith("The song changed"));
}

// ---- The keys, through the windows they are pressed in ----

class AllEqsScanKeys : public NeedsDisplayTest {
protected:
    void SetUp() override {
        NeedsDisplayTest::SetUp();
        if (IsSkipped())
            return;
        synth::test::setEnv(synth::kNoAudioDeviceEnvVar, "1"); // the transport runs on a silent device's thread
        rig = std::make_unique<ScanRig>(/*native*/ true);
        rig->app->getAudioEngine().resumeDeviceCallback();
        rig->finish();
        if (!real_keys::takeFocus(rig->list().getRowsArea()))
            GTEST_SKIP() << "this session gives test windows no keyboard focus";
        press(kHome);
        for (int guard = 0; guard < 10 && rig->list().getCursor() != rig->strips[0]; ++guard)
            press(kDown);
        ASSERT_EQ(rig->list().getCursor(), rig->strips[0]);
    }
    void TearDown() override {
        rig.reset();
        synth::test::clearEnv(synth::kNoAudioDeviceEnvVar);
    }

    static juce::Component* focused() { return juce::Component::getCurrentlyFocusedComponent(); }
    bool press(const juce::KeyPress& key) { return real_keys::deliver(rig->list().getRowsArea(), key).handled; }
    void openWithTheKeys() {
        press(kTab);
        ASSERT_EQ(focused(), rig->count(0));
        press(kReturn);
        ASSERT_NE(rig->places(), nullptr);
        ASSERT_TRUE(synth::test::waitUntil([&] { return focused() == rig->places()->getRows()[0]; }));
    }

    std::unique_ptr<ScanRig> rig;
};

TEST_F(AllEqsScanKeys, TabGoesOnToTheCursorRowsCountOnly) {
    press(kTab);
    EXPECT_EQ(focused(), rig->count(0));
    press(kBackTab);
    EXPECT_EQ(focused(), &rig->list().getRowsArea());
    EXPECT_FALSE(rig->count(1)->getWantsKeyboardFocus());
    press(kDown);
    EXPECT_FALSE(rig->count(0)->getWantsKeyboardFocus());
    press(kTab);
    EXPECT_EQ(focused(), rig->count(1));
}

TEST_F(AllEqsScanKeys, TheListsKeysWorkFromACount) {
    const auto tick = [&] { return rig->list().findRow(rig->strips[0])->getLook().tick; };
    press(kTab);
    press(kRight);
    EXPECT_EQ(tick(), EQCompareModel::Tick::On);
    EXPECT_EQ(focused(), rig->count(0));
    press(kLeft);
    EXPECT_EQ(tick(), EQCompareModel::Tick::Off);
    press(kDown);
    EXPECT_EQ(rig->list().getCursor(), rig->strips[1]);
    EXPECT_EQ(focused(), &rig->list().getRowsArea());
}

TEST_F(AllEqsScanKeys, ThePopoverIsWalkedSteppedAndLeftWithTheKeys) {
    openWithTheKeys();
    const auto row = [&](int i) { return rig->places()->getRows()[(size_t)i]; };
    press(kDown);
    EXPECT_EQ(focused(), row(1));
    press(kEnd);
    EXPECT_EQ(focused(), row(ScanRig::kPlaces - 1));
    EXPECT_GT(rig->places()->getViewport().getViewPositionY(), 0) << "in view";
    press(kHome);
    press(kUp);
    EXPECT_EQ(focused(), row(0));
    EXPECT_FALSE(rig->scan->at.has_value()) << "walking goes nowhere";
    press(kDown);
    press(kReturn);
    ASSERT_TRUE(rig->scan->at.has_value());
    EXPECT_EQ(rig->scan->at->firstBar, 9);
    press(kRight);
    EXPECT_EQ(rig->scan->at->firstBar, 17);
    EXPECT_EQ(focused(), row(2));
    press(kLeft);
    EXPECT_EQ(rig->scan->at->firstBar, 9);

    auto* count = rig->count(0);
    press(kEscape);
    EXPECT_TRUE(synth::test::waitUntil([&] { return rig->places() == nullptr && focused() == count; }));
    EXPECT_NE(rig->host().getWindow(), nullptr) << "Escape closed the popover alone";
    press(kEscape);
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig->host().getWindow(), nullptr) << "and the next one the window";
}

TEST_F(AllEqsScanKeys, SpacePlaysAndStopsFromTheButtonTheCountAndThePopover) {
    auto& transport = rig->app->getAudioEngine().getTransport();
    const auto toggles = [&](const char* where) {
        SCOPED_TRACE(where);
        const int starts = rig->scan->starts;
        const auto* open = rig->places();
        for (const bool on : {true, false}) {
            EXPECT_TRUE(press(real_keys::kSpace));
            EXPECT_TRUE(synth::test::waitUntil([&] { return transport.getPositionSnapshot().playing == on; }));
        }
        EXPECT_EQ(rig->scan->starts, starts);
        EXPECT_EQ(rig->places(), open);
    };
    ASSERT_TRUE(real_keys::takeFocus(rig->button()));
    toggles("button");
    ASSERT_TRUE(real_keys::takeFocus(rig->list().getRowsArea()));
    openWithTheKeys();
    toggles("popover");
    press(kEscape);
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig->places() == nullptr && focused() == rig->count(0); }));
    toggles("count");
}

TEST_F(AllEqsScanKeys, TheKeysAreNeverLostWithTheCountTheyWereOn) {
    press(kTab);
    ASSERT_EQ(focused(), rig->count(0));
    rig->scan->places[{rig->edited(), rig->strips[0]}].clear();
    rig->scan->change(State::Scanning);
    rig->scan->change(State::Done);
    EXPECT_EQ(rig->count(0), nullptr);
    EXPECT_EQ(focused(), &rig->list().getRowsArea());
}
