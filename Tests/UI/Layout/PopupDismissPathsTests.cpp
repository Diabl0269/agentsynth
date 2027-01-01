// PopupDismissPathsTests.cpp -- every popup the app animates leaves with a visible fade on every way it can close:
// Escape, a click outside it, and the app being deactivated. Each test closes a real popup by one of those paths and
// reads the frames of the leave: the first frame is not already transparent (the popup did not pop out), a frame in
// between is part way (it faded, and a scaled one shrank), and the fade runs above the app window (the click that
// closes a popup also raises the app window, which buried the fade). The popup kinds stand for the users listed in
// PopupMotionRegistryTests.cpp; a kind that is modal by design (alerts, dialogs) must instead stay open on a click
// outside and on deactivation. docs/layout/animation.md#popup-windows.
#include "../../SilentLookAndFeel.h"
#include "NativeWindowTestGuard.h"
#include "PressProbe.h"
#include "TestMode/AutomationHiding.h"
#include "TestMode/TestModeInput.h"
#include "UI/Graph/ModDot/ModDotPanelFrame.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Layout/NoteLengthMenu/NoteLengthPopup.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <functional>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

using synth::ui::ModDotPanelFrame;
using synth::ui::NoteLengthPopup;
using synth::ui::PopupMotion;

namespace {

bool pumpUntil(const std::function<bool()>& done) {
    const auto deadline = juce::Time::getMillisecondCounter() + 3000;
    while (!done() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    return done();
}

// Runs the message queue until everything already posted has been handled, a few passes deep because a handler can post
// the next step (a fade's end posts the close, the close posts the settle). Earlier tests in the binary leave deferred
// work behind (canvas updates, leaving pictures); without this it runs inside this test's own waits.
void drainMessageQueue() {
    for (int pass = 0; pass < 3; ++pass) {
        bool reached = false;
        juce::MessageManager::callAsync([&reached] { reached = true; });
        while (!reached)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(1);
    }
}

juce::KeyPress escape() { return juce::KeyPress(juce::KeyPress::escapeKey, juce::ModifierKeys(), 0); }

// A press on `target`, as the global mouse listener of a popup sees it.
juce::MouseEvent pressOn(juce::Component& target) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {5.0f, 5.0f},
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &target, &target, juce::Time::getCurrentTime(), {5.0f, 5.0f}, juce::Time::getCurrentTime(),
                            1, false);
}

float scaleOf(juce::Component* body) {
    return body != nullptr && body->isTransformed() ? body->getTransform().getScaleFactor() : 1.0f;
}

struct Frame {
    float alpha;
    float scale;
};

// The app leaving the front, restored on every exit. The fixture holds it in front otherwise: a CI runner's test
// process can lose the foreground at any moment, and a panel would close itself before the path under test ran.
struct AppDeactivated {
    AppDeactivated() { synth::testmode::setAppInFrontForTest(false); }
    ~AppDeactivated() { synth::testmode::setAppInFrontForTest(true); }
};

// Steps a live window's leaving tween and reads each frame. `total` is the tween's length in ms.
std::vector<Frame> stepLeave(juce::Component& window, juce::Component* body, double total) {
    std::vector<Frame> frames;
    for (const double fraction : {0.0, 0.25, 0.5, 0.75, 0.99}) {
        PopupMotion::stepMotionForTest(window, total * fraction);
        frames.push_back({window.getAlpha(), scaleOf(body)});
    }
    return frames;
}

void expectFadedOut(const std::vector<Frame>& frames, bool scaled) {
    ASSERT_GE(frames.size(), 3u);
    EXPECT_GT(frames.front().alpha, 0.5f) << "the leave starts opaque, it does not pop out";
    for (size_t i = 1; i < frames.size(); ++i)
        EXPECT_LE(frames[i].alpha, frames[i - 1].alpha + 1e-4f) << "only fainter, frame " << i;
    const auto& mid = frames[frames.size() / 2];
    EXPECT_GT(mid.alpha, 0.0f) << "part way through it is still there";
    EXPECT_LT(mid.alpha, 1.0f) << "and already fading";
    if (scaled) {
        EXPECT_LT(mid.scale, 1.0f) << "it shrinks back toward where it came from";
        EXPECT_GT(mid.scale, 0.0f);
    }
}

// What a closing popup must show, whichever way it was closed.
struct LiveLeave {
    juce::Component* window = nullptr;
    juce::Component* body = nullptr;
    juce::Component* app = nullptr; // a normal window the popup must stay above while it fades
    double totalMs = 0.0;
    std::function<bool()> closed;
};

void expectLeavesByFading(const LiveLeave& leave, const std::function<void()>& closeIt) {
    closeIt();
    ASSERT_TRUE(PopupMotion::isDismissing(*leave.window)) << "it closed at once instead of fading";
    EXPECT_FALSE(leave.closed()) << "the window is still there while it fades";
    EXPECT_GT(leave.window->getAlpha(), 0.0f) << "the first frame is not already transparent";
    EXPECT_TRUE(PopupMotion::isAboveForTest(*leave.window, *leave.app))
        << "the app window the click raised would bury the fade";
    expectFadedOut(stepLeave(*leave.window, leave.body, leave.totalMs), leave.body != nullptr);
    EXPECT_TRUE(pumpUntil(leave.closed));
}

class PopupDismissPaths : public ::testing::Test {
protected:
    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        juce::MessageManager::getInstance();
        drainMessageQueue();
        synth::ui::setReducedMotionForTest(false);
        synth::testmode::setAppInFrontForTest(true);
        app.setBounds(0, 0, 600, 400);
        app.addToDesktop(0);
        app.setVisible(true);
    }
    void TearDown() override {
        drainMessageQueue(); // a leaving picture or a deferred close still queued must run while the rig's owners exist
        // A rig deleted while its window was shown leaves a fading picture behind. Let it finish here: the next test
        // reads the first live picture and would otherwise find this one, already faded to nothing (seen 1 run in 200).
        pumpUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; });
        synth::testmode::setAppInFrontForTest(std::nullopt);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }

    juce::Component app; // stands for the main window: a normal top-level window
};

// ---- the mod dot panel (also the port panel) ----------------------------------------------------------------------

struct PanelRig {
    juce::Component anchor;
    std::unique_ptr<ModDotPanelFrame> frame;
    int closed = 0;
    PanelRig() {
        auto content = std::make_unique<juce::Component>();
        content->setSize(280, 100);
        frame = std::make_unique<ModDotPanelFrame>(std::move(content), anchor, juce::Rectangle<int>(100, 200, 12, 12),
                                                   juce::Rectangle<int>(0, 0, 800, 600));
        frame->onClosed = [this] { ++closed; };
        frame->showOnDesktop();
    }
    bool introDone() const { return frame->getAlpha() >= 0.999f && !frame->body().isTransformed(); }
    LiveLeave leave(juce::Component& app) {
        return {frame.get(), &frame->body(), &app, ModDotPanelFrame::kOutMs, [this] { return closed == 1; }};
    }
};

#if JUCE_MAC
// Regression test for FRO1159: the press outside a popup raises the app window before the app hears of the press, so a
// popup that only rose when its close began vanished for the first frames, came back, then faded.
TEST_F(PopupDismissPaths, ThePanelStaysAboveTheWindowItOpenedOverWhenThatWindowIsRaised) {
    juce::DocumentWindow main("Main", juce::Colours::white, 0, true);
    main.setBounds(0, 0, 600, 400);
    main.setVisible(true);
    main.toFront(true);
    ASSERT_TRUE(pumpUntil([&] { return juce::TopLevelWindow::getActiveTopLevelWindow() == &main; }));
    PanelRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    main.toFront(false);
    EXPECT_TRUE(PopupMotion::isAboveForTest(*rig.frame, main));
    rig.frame->keyPressed(escape());
    EXPECT_TRUE(pumpUntil([&] { return rig.closed == 1; }));
}
#endif

TEST_F(PopupDismissPaths, TheModDotPanelShrinksIntoItsDotOnEscape) {
    PanelRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectLeavesByFading(rig.leave(app), [&] { rig.frame->keyPressed(escape()); });
}

TEST_F(PopupDismissPaths, TheModDotPanelShrinksIntoItsDotOnAClickOutside) {
    PanelRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectLeavesByFading(rig.leave(app), [&] {
        app.toFront(true); // the press that lands on the app window raises it first
        static_cast<juce::MouseListener&>(*rig.frame).mouseDown(pressOn(app));
    });
}

// A press in a popup window's transparent margin (outside the panel and its shadow's shape) through the window's peer:
// the popup closes and the press lands on the window under it.
void expectMarginPressClosesAndLands(juce::Component& app, juce::Component& window,
                                     const std::function<bool()>& closed) {
    const synth::test::IgnoreWindowOrder order;
    synth::test::PressProbe beneath;
    beneath.setBounds(app.getLocalBounds());
    app.addAndMakeVisible(beneath);
    beneath.toBack();
    const juce::Point<int> margin(2, 2);
    ASSERT_EQ(window.getComponentAt(margin), &window) << "the margin is the window's own, not a child's";
    const auto screen = window.localPointToGlobal(margin);
    juce::String error;
    ASSERT_TRUE(synth::testmode::click(window, margin, synth::testmode::Button::left, 1, {}, error))
        << error.toStdString();
    EXPECT_TRUE(pumpUntil(closed)) << "a press in the margin left the popup open";
    EXPECT_TRUE(pumpUntil([&] { return beneath.downs == 1; })) << "the press did not land under the popup";
    EXPECT_EQ(beneath.ups, 1) << "it landed as a whole click";
    EXPECT_EQ(beneath.lastDown, screen) << "where it was aimed";
}

// Regression test for FRO2299: the panel window's shadow margin took no press, so the window swallowed it.
TEST_F(PopupDismissPaths, AModDotPanelClosesOnAPressInItsMarginAndThePressLands) {
    PanelRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectMarginPressClosesAndLands(app, *rig.frame, [&] { return rig.closed == 1; });
}

TEST_F(PopupDismissPaths, TheModDotPanelShrinksIntoItsDotWhenTheAppIsDeactivated) {
    PanelRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectLeavesByFading(rig.leave(app), [&] {
        const AppDeactivated deactivated;
        ASSERT_TRUE(pumpUntil([&] { return rig.frame->isClosing(); })) << "the panel stayed open";
    });
}

// ---- the note length popup ----------------------------------------------------------------------------------------

struct NoteLengthRig {
    juce::Component anchor;
    std::unique_ptr<NoteLengthPopup> popup;
    int closed = 0;
    NoteLengthRig() {
        anchor.setBounds(100, 100, 80, 22);
        NoteLengthPopup::Options options;
        options.choices = juce::StringArray{"1/8", "1/4", "1/2"};
        options.current = "1/4";
        options.title = "Test note length";
        popup = std::make_unique<NoteLengthPopup>(anchor, options);
        popup->onClosed = [this] { ++closed; };
        popup->showOnDesktop();
    }
    bool introDone() const { return popup->getAlpha() >= 0.999f; }
    LiveLeave leave(juce::Component& app) {
        // The popup's leave is the shared 110 ms (it sets no duration of its own).
        return {popup.get(), nullptr, &app, synth::ui::popup_motion::kOutMs, [this] { return closed == 1; }};
    }
};

TEST_F(PopupDismissPaths, TheNoteLengthPopupFadesOnEscape) {
    NoteLengthRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectLeavesByFading(rig.leave(app), [&] { rig.popup->keyPressed(escape()); });
}

TEST_F(PopupDismissPaths, TheNoteLengthPopupFadesOnAClickOutside) {
    NoteLengthRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectLeavesByFading(rig.leave(app), [&] {
        app.toFront(true);
        rig.popup->mouseDown(pressOn(app));
    });
}

// Regression test for FRO2299: the note-length popup's shadow margin counted as the popup, so a press there kept it
// open.
TEST_F(PopupDismissPaths, TheNoteLengthPopupClosesOnAPressInItsMarginAndThePressLands) {
    NoteLengthRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectMarginPressClosesAndLands(app, *rig.popup, [&] { return rig.closed == 1; });
}

TEST_F(PopupDismissPaths, TheNoteLengthPopupFadesWhenTheAppIsDeactivated) {
    NoteLengthRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.introDone(); }));
    expectLeavesByFading(rig.leave(app), [&] {
        const AppDeactivated deactivated;
        ASSERT_TRUE(pumpUntil([&] { return rig.popup->isClosing(); })) << "the popup stayed open";
    });
}

// ---- call-outs ----------------------------------------------------------------------------------------------------

// A call-out box on the desktop with a content component, attached as the app's look and feel attaches every one.
struct CallOutRig {
    juce::Component content;
    std::unique_ptr<juce::CallOutBox> box;
    CallOutRig() {
        content.setSize(120, 60);
        box = std::make_unique<juce::CallOutBox>(content, juce::Rectangle<int>(200, 200, 20, 20), nullptr);
        PopupMotion::attach(*box);
        box->setVisible(true);
    }
    // JUCE ignores a click-away in a call-out's first 200 ms.
    bool settled() const { return box->getAlpha() >= 0.999f; }
};

// Reads the leaving picture frame by frame: JUCE hides its own click-away and deactivate closes at once, so the fade is
// a picture of the window that the app puts in its place.
void expectGhostFades() {
    ASSERT_TRUE(pumpUntil([] { return PopupMotion::getNumLeavingGhosts() > 0; })) << "the call-out just vanished";
    auto ghosts = PopupMotion::getLeavingGhostsForTest();
    ASSERT_FALSE(ghosts.empty());
    // The pump above can run a frame or two of the fade on a visible display, so "opaque" is only roughly so here.
    EXPECT_GT(ghosts.front()->getAlpha(), 0.5f) << "the picture starts opaque";
    EXPECT_TRUE(ghosts.front()->isAlwaysOnTop()) << "above the app window the click raised";
    PopupMotion::stepLeavingGhostsForTest(40.0);
    ASSERT_FALSE(PopupMotion::getLeavingGhostsForTest().empty());
    const float mid = PopupMotion::getLeavingGhostsForTest().front()->getAlpha();
    EXPECT_GT(mid, 0.0f);
    EXPECT_LT(mid, 1.0f);
    EXPECT_TRUE(pumpUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; }));
}

TEST_F(PopupDismissPaths, ACallOutFadesOnEscapeThroughItsLiveWindow) {
    CallOutRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.settled(); }));
    bool gone = false;
    struct Watch : juce::ComponentListener {
        bool* flag;
        void componentVisibilityChanged(juce::Component& c) override { *flag = !c.isVisible(); }
    } watch;
    watch.flag = &gone;
    rig.box->addComponentListener(&watch);
    ASSERT_TRUE(synth::ui::closeHostingWindow(rig.content));
    ASSERT_TRUE(PopupMotion::isDismissing(*rig.box));
    EXPECT_FALSE(gone);
    EXPECT_GT(rig.box->getAlpha(), 0.0f);
    EXPECT_TRUE(PopupMotion::isAboveForTest(*rig.box, app));
    expectFadedOut(stepLeave(*rig.box, nullptr, synth::ui::popup_motion::kOutMs), false);
    pumpUntil([&] { return gone; });
    rig.box->removeComponentListener(&watch);
}

TEST_F(PopupDismissPaths, ACallOutFadesOnAClickOutsideAndWhenTheAppIsDeactivated) {
    // JUCE closes a call-out on both through inputAttemptWhenModal: a press elsewhere, and the app resigning key.
    for (const char* path : {"click outside", "app deactivated"}) {
        SCOPED_TRACE(path);
        CallOutRig rig;
        ASSERT_TRUE(pumpUntil([&] { return rig.settled(); }));
        const auto opened = juce::Time::getMillisecondCounter();
        pumpUntil([&] { return juce::Time::getMillisecondCounter() > opened + 250; }); // JUCE ignores the first 200 ms
        app.toFront(true);
        rig.box->inputAttemptWhenModal();
        expectGhostFades();
    }
}

struct KeyAlert : juce::AlertWindow {
    using juce::AlertWindow::AlertWindow;
    using juce::AlertWindow::keyPressed;
};

// ---- alert prompts and dialogs ------------------------------------------------------------------------------------

// Owns a modal alert for the length of a test. The alert deletes itself in its modal callback (the library's pattern),
// so the test holds only a SafePointer and a flag the callback shares with it, never a raw pointer or a reference to a
// local: a failed ASSERT that returns early cannot leave either dangling, and the guard closes and deletes an alert
// that is still up before the queue is drained.
struct ModalAlertRig {
    std::shared_ptr<bool> answered = std::make_shared<bool>(false);
    juce::Component::SafePointer<KeyAlert> alert;
    ModalAlertRig() {
        auto* raw = new KeyAlert("Prompt", "Name:", juce::AlertWindow::NoIcon);
        alert = raw;
        raw->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        raw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        PopupMotion::attach(*raw);
        raw->enterModalState(true, juce::ModalCallbackFunction::create([flag = answered, safe = alert](int) {
                                 std::unique_ptr<juce::AlertWindow> owned(safe.getComponent());
                                 *flag = true;
                             }));
    }
    ~ModalAlertRig() {
        if (alert != nullptr)
            alert->exitModalState(0); // its callback, queued by this, deletes the alert
        drainMessageQueue();
        if (alert != nullptr) // never reached its callback: delete it here rather than leak a window
            delete alert.getComponent();
    }
};

TEST_F(PopupDismissPaths, AnAlertPromptFadesOnEscapeAndStaysOpenOnAClickOutsideOrDeactivation) {
    ModalAlertRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.alert != nullptr && rig.alert->getAlpha() >= 0.999f; }));

    {
        const AppDeactivated deactivated;
        app.toFront(true);
        rig.alert->inputAttemptWhenModal(); // a press outside a modal prompt, or the app resigning key
        // Nothing to wait for: the prompt must not react. Give the queue a few turns to show it did not.
        drainMessageQueue();
        EXPECT_FALSE(*rig.answered) << "a modal prompt does not close on a click outside or on deactivation";
        ASSERT_NE(rig.alert.getComponent(), nullptr);
        EXPECT_TRUE(rig.alert->isVisible());
    }

    rig.alert->keyPressed(escape());
    expectGhostFades();
    EXPECT_TRUE(pumpUntil([&] { return *rig.answered; }));
}

TEST_F(PopupDismissPaths, APromptThatAsksForTextOpensInItsFieldThenTabsToTheButtons) {
    juce::AlertWindow alert("Prompt", "Name this:", juce::AlertWindow::NoIcon);
    alert.addTextEditor("name", "Suggested", "Name:");
    alert.addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    alert.addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    PopupMotion::attach(alert);
    juce::KeyboardFocusTraverser order;
    auto* field = alert.getTextEditor("name");
    EXPECT_EQ(order.getDefaultComponent(&alert), field);
    EXPECT_EQ(order.getNextComponent(field), alert.getButton(0));
    EXPECT_EQ(order.getNextComponent(alert.getButton(0)), alert.getButton(1));
}

// A window deleted while it is still shown leaves a picture of itself. That picture is a native window of its own, and
// opening one inside the dying window's destructor makes Windows send messages to its half-destroyed peer (an access
// violation that hit the alert test now and then), so the picture must open only after the deletion has returned.
TEST_F(PopupDismissPaths, AWindowDeletedWhileShownOpensItsLeavingPictureOnlyAfterItIsGone) {
    ModalAlertRig rig;
    ASSERT_TRUE(pumpUntil([&] { return rig.alert != nullptr && rig.alert->getAlpha() >= 0.999f; }));
    ASSERT_EQ(PopupMotion::getNumLeavingGhosts(), 0) << "an earlier test left a picture behind";
    delete rig.alert.getComponent();
    EXPECT_EQ(PopupMotion::getNumLeavingGhosts(), 0) << "the picture opened inside the window's destructor";
    EXPECT_TRUE(pumpUntil([] { return PopupMotion::getNumLeavingGhosts() > 0; })) << "the window just vanished";
    EXPECT_TRUE(pumpUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; }));
}

TEST_F(PopupDismissPaths, ADialogFadesOnEscapeAndStaysOpenOnAClickOutsideOrDeactivation) {
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(new juce::Component());
    options.content->setSize(200, 100);
    options.dialogTitle = "Dialog";
    options.useNativeTitleBar = false;
    options.resizable = false;
    auto* dialog = PopupMotion::launchDialog(options);
    ASSERT_NE(dialog, nullptr);
    juce::Component::SafePointer<juce::DialogWindow> safe(dialog);
    ASSERT_TRUE(pumpUntil([&] { return dialog->getAlpha() >= 0.999f; }));

    {
        const AppDeactivated deactivated;
        app.toFront(true);
        dialog->inputAttemptWhenModal();
        pumpUntil([&] { return PopupMotion::isDismissing(*dialog); });
        EXPECT_FALSE(PopupMotion::isDismissing(*dialog)) << "a dialog does not close on a click outside";
        EXPECT_TRUE(dialog->isVisible());
    }

    ASSERT_TRUE(PopupMotion::offerKeyToDialogForTest(*dialog, escape()));
    ASSERT_TRUE(PopupMotion::isDismissing(*dialog)) << "the dialog closed at once";
    EXPECT_GT(dialog->getAlpha(), 0.0f);
    EXPECT_TRUE(PopupMotion::isAboveForTest(*dialog, app));
    expectFadedOut(stepLeave(*dialog, nullptr, synth::ui::popup_motion::kOutMs), false);
    pumpUntil([&] { return safe == nullptr || !safe->isVisible(); });
    synth::ui::deleteOpenModalDialogs();
    // A fading dialog has left the modal list, and no frame may have reached it on a machine with no display refresh.
    delete safe.getComponent();
}

} // namespace

// ---- pickers: a real ModMatrixPicker in the box launchPopover opens ------------------------------------------------
// A picker grows out of the row that opened it and shrinks back into it; the box's own background, arrow and shadow
// scale with it, so the list never shrinks inside a full-size box. A popover whose content does not grow keeps the
// rise.

namespace {

struct AnimationModeGuard {
    explicit AnimationModeGuard(synth::ui::AnimationMode mode) { synth::ui::setAnimationMode(mode); }
    ~AnimationModeGuard() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }
};

struct PickerRig {
    PickerRig() {
        std::vector<synth::ui::ModMatrixPicker::Item> items;
        for (int i = 0; i < 20; ++i) {
            synth::ui::ModMatrixPicker::Item item;
            item.id = i + 1;
            item.category = i < 10 ? "First" : "Second";
            item.text = "Row " + juce::String(i);
            items.push_back(item);
        }
        auto content = std::make_unique<synth::ui::ModMatrixPicker>("test", std::move(items), 0, [](int) {});
        picker = content.get();
        box = synth::ui::launchPopover(std::move(content), area, nullptr);
        safeBox = box;
    }
    float contentScale() const { return scaleOf(picker); }
    bool gone() const { return safeBox == nullptr; }

    ~PickerRig() {
        if (safeBox != nullptr)
            safeBox->exitModalState(0); // a failed assertion must not leave the modal box behind
    }

    // How much of the box's own painting (background, arrow, shadow: the content is hidden) is there: the pixels the
    // box painted offscreen as a window shows it.
    int boxPaintedPixels() const {
        juce::Image image(juce::Image::ARGB, box->getWidth(), box->getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        picker->setVisible(false);
        box->paintEntireComponent(g, true);
        picker->setVisible(true);
        int painted = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                painted += image.getPixelAt(x, y).getAlpha() > 0 ? 1 : 0;
        return painted;
    }

    const juce::Rectangle<int> area{200, 200, 60, 22};
    synth::ui::ModMatrixPicker* picker = nullptr;
    juce::CallOutBox* box = nullptr;
    juce::Component::SafePointer<juce::CallOutBox> safeBox;
};

} // namespace

TEST_F(PopupDismissPaths, APickerGrowsOutOfWhatOpenedItAndItsBoxBackgroundGrowsWithIt) {
    PickerRig rig;
    ASSERT_NE(rig.box, nullptr);
    ASSERT_TRUE(rig.picker->growsFromOpener());

    PopupMotion::stepMotionForTest(*rig.box, 0.0);
    EXPECT_LT(rig.contentScale(), 1.0f) << "the list starts small";
    EXPECT_LT(rig.box->getAlpha(), 1.0f);
    const int smallPainted = rig.boxPaintedPixels();

    float previous = rig.contentScale();
    for (const double fraction : {0.25, 0.5, 0.75}) {
        PopupMotion::stepMotionForTest(*rig.box, synth::ui::popup_motion::kGrowInMs * fraction);
        EXPECT_GE(rig.contentScale(), previous - 1e-4f) << "it only grows";
        previous = rig.contentScale();
    }
    ASSERT_TRUE(pumpUntil([&] { return rig.box->getAlpha() >= 0.999f && !rig.picker->isTransformed(); }));
    EXPECT_EQ(rig.contentScale(), 1.0f);
    EXPECT_TRUE(rig.box->getLocalBounds().contains(rig.picker->getBounds()))
        << "the settled box holds the whole list, not the 40% it started at";
    const int wholePainted = rig.boxPaintedPixels();
    ASSERT_GT(wholePainted, 0) << "the box paints a background of its own";
    EXPECT_LT(smallPainted, wholePainted / 2)
        << "the box background is scaled with the content (0.4 x 0.4 of the area)";

    rig.box->keyPressed(escape());
}

TEST_F(PopupDismissPaths, APickerShrinksBackIntoItsOpenerOnEscapeAndLeavesOnce) {
    PickerRig rig;
    ASSERT_NE(rig.box, nullptr);
    ASSERT_TRUE(pumpUntil([&] { return rig.box->getAlpha() >= 0.999f && !rig.picker->isTransformed(); }));
    const auto settledBounds = rig.box->getBounds();

    ASSERT_TRUE(rig.box->keyPressed(escape()));
    ASSERT_TRUE(PopupMotion::isDismissing(*rig.box));
    EXPECT_EQ(PopupMotion::getNumLeavingGhosts(), 0) << "the live window fades, no picture on top of it";
    std::vector<Frame> frames;
    for (const double fraction : {0.0, 0.25, 0.5, 0.75, 0.99}) {
        PopupMotion::stepMotionForTest(*rig.box, synth::ui::popup_motion::kGrowOutMs * fraction);
        frames.push_back({rig.box->getAlpha(), rig.contentScale()});
        EXPECT_EQ(rig.box->getBounds(), settledBounds) << "the window itself does not move or resize";
    }
    EXPECT_GT(frames.front().alpha, 0.9f);
    for (size_t i = 1; i < frames.size(); ++i) {
        EXPECT_LE(frames[i].alpha, frames[i - 1].alpha + 1e-4f) << "only fainter, frame " << i;
        EXPECT_LE(frames[i].scale, frames[i - 1].scale + 1e-4f) << "only smaller, frame " << i;
    }
    EXPECT_LT(frames.back().scale, 0.5f);
    EXPECT_LT(frames.back().alpha, 0.5f);

    rig.box->keyPressed(escape()); // a second Escape while it leaves does nothing
    EXPECT_TRUE(pumpUntil([&] { return rig.gone(); }));
    EXPECT_EQ(PopupMotion::getNumLeavingGhosts(), 0) << "one Escape, one leave";
}

TEST_F(PopupDismissPaths, APickerOnlyFadesUnderReduceMotionAndAppearsAtOnceWhenAnimationsAreOff) {
    {
        synth::ui::setReducedMotionForTest(true);
        PickerRig rig;
        ASSERT_NE(rig.box, nullptr);
        PopupMotion::stepMotionForTest(*rig.box, 0.0);
        EXPECT_LT(rig.box->getAlpha(), 1.0f) << "a fade";
        EXPECT_EQ(rig.contentScale(), 1.0f) << "and no scale";
        rig.box->keyPressed(escape());
        PopupMotion::stepMotionForTest(*rig.box, 40.0);
        EXPECT_LT(rig.box->getAlpha(), 1.0f);
        EXPECT_EQ(rig.contentScale(), 1.0f);
        EXPECT_TRUE(pumpUntil([&] { return rig.gone(); }));
    }
    synth::ui::setReducedMotionForTest(std::nullopt);
    {
        const AnimationModeGuard off(synth::ui::AnimationMode::off);
        PickerRig rig;
        ASSERT_NE(rig.box, nullptr);
        EXPECT_EQ(rig.box->getAlpha(), 1.0f) << "there at once";
        EXPECT_EQ(rig.contentScale(), 1.0f);
        rig.box->keyPressed(escape());
        EXPECT_TRUE(pumpUntil([&] { return rig.gone(); }));
    }
}

TEST_F(PopupDismissPaths, APopoverWhoseContentDoesNotGrowKeepsTheRise) {
    auto content = std::make_unique<juce::Component>();
    content->setSize(120, 60);
    auto* raw = content.get();
    auto* box = synth::ui::launchPopover(std::move(content), juce::Rectangle<int>(200, 200, 60, 22), nullptr);
    ASSERT_NE(box, nullptr);
    juce::Component::SafePointer<juce::CallOutBox> safe(box);
    PopupMotion::stepMotionForTest(*box, 0.0);
    const auto risen = box->getPosition();
    EXPECT_FALSE(raw->isTransformed()) << "nothing scales";
    EXPECT_LT(box->getAlpha(), 1.0f);
    ASSERT_TRUE(pumpUntil([&] { return box->getAlpha() >= 0.999f; }));
    EXPECT_NE(box->getPosition(), risen) << "the box rises into place";
    box->keyPressed(escape());
    EXPECT_TRUE(pumpUntil([&] { return safe == nullptr; }));
}

// ---- the suite never beeps -------------------------------------------------------------------------------------
// A press outside a modal prompt makes JUCE play the system beep, and the tests above do that on purpose.

TEST(AlertSoundSilence, TheDesktopDefaultSwallowsTheBeepOfAPressOutsideAModalPrompt) {
    auto& silent = synth::tests::SilentAlertSoundsListener::instance();
    ASSERT_EQ(&juce::LookAndFeel::getDefaultLookAndFeel(), &silent) << "a test left an audible default look and feel";
    const int before = silent.suppressed;
    juce::Component anything;
    anything.getLookAndFeel().playAlertSound(); // what inputAttemptWhenModal() calls
    EXPECT_EQ(silent.suppressed, before + 1);
}

TEST(AlertSoundSilence, TheAppLookAndFeelIsMutedByTheAutomationFlag) {
    EXPECT_TRUE(synth::testmode::alertSoundsAreMuted());
    synth::theme::AppLookAndFeel appLaf;
    appLaf.playAlertSound(); // would beep without the flag
}

// ---- one test's fonts never reach the next ---------------------------------------------------------------------
// A test that makes the app's look the desktop default fills JUCE's typeface cache with the app's fonts. The next test
// starts with the plain ones, so the pixels it paints do not depend on which tests ran before it.
TEST(DefaultLookIsolation, TheNextTestDoesNotInheritTheAppsFonts) {
    const auto monoFace = [] {
        const juce::Font font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::plain));
        return font.getTypefacePtr()->getName();
    };
    const auto plain = monoFace();
    juce::Typeface::clearTypefaceCache();
    {
        synth::theme::AppLookAndFeel appLaf;
        juce::LookAndFeel::setDefaultLookAndFeel(&appLaf);
        ASSERT_NE(monoFace(), plain) << "the app picks its own mono font";
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    synth::tests::SilentAlertSoundsListener nextTest;
    nextTest.OnTestStart(*::testing::UnitTest::GetInstance()->current_test_info());
    EXPECT_EQ(monoFace(), plain);
}
