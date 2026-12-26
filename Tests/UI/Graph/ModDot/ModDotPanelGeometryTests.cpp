// Where the mod dot's panel goes: beside the dot, slid up near the bottom of the screen with the arrow tip level with
// the dot's centre the whole way, one outline for body and arrow, and the frame that follows the panel's growth.
// docs/modules/modulation.md#the-mod-dot-menu.

#include "UI/Graph/ModDot/ModDotPanelFrame.h"
#include "UI/Graph/ModDot/ModDotPanelGeometry.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include <algorithm>
#include <functional>
#include <gtest/gtest.h>
#include <set>
#include <vector>

namespace {

namespace panel = synth::ui::modDotPanel;
using synth::ui::ModDotPanelFrame;

const juce::Rectangle<int> kScreen(0, 0, 800, 600);
const juce::ModifierKeys kPlainMouse(juce::ModifierKeys::leftButtonModifier);

} // namespace

TEST(ModDotPanelGeometry, OpensRightOfTheDotWithTheArrowOnTheDotsCentreLine) {
    const juce::Rectangle<int> dot(100, 200, 12, 12);
    const auto p = panel::place(dot, {280, 120}, kScreen);

    EXPECT_TRUE(p.arrowOnLeft);
    EXPECT_GE(p.panel.getX(), dot.getRight()) << "beside the dot, not over it";
    EXPECT_EQ(p.tipY, dot.getCentreY());
    EXPECT_EQ(p.tipX, dot.getRight() + panel::kGap) << "the tip sits just off the dot";
    EXPECT_EQ(p.panel.getWidth(), 280);
    EXPECT_EQ(p.panel.getHeight(), 120);
}

TEST(ModDotPanelGeometry, NearTheBottomThePanelSlidesUpAndTheTipStaysLevelWithTheDot) {
    const juce::Rectangle<int> dot(100, 520, 12, 12);

    int lastTop = 100000;
    for (const int height : {120, 220, 320, 420}) { // the panel growing, as the list unfolds
        const auto p = panel::place(dot, {280, height}, kScreen);
        EXPECT_LE(p.panel.getBottom(), kScreen.getBottom() - panel::kScreenMargin) << "fully on screen at " << height;
        EXPECT_GE(p.panel.getY(), kScreen.getY());
        EXPECT_EQ(p.tipY, dot.getCentreY()) << "the arrow tip stays level with the dot centre at " << height;
        EXPECT_GE(p.tipY, p.panel.getY());
        EXPECT_LE(p.tipY, p.panel.getBottom());
        EXPECT_LE(p.panel.getY(), lastTop) << "growing never moves the panel down";
        lastTop = p.panel.getY();
    }
}

TEST(ModDotPanelGeometry, FlipsToTheLeftWhenThereIsNoRoomOnTheRight) {
    const juce::Rectangle<int> dot(700, 200, 12, 12);
    const auto p = panel::place(dot, {280, 150}, kScreen);

    EXPECT_FALSE(p.arrowOnLeft);
    EXPECT_LE(p.panel.getRight(), dot.getX());
    EXPECT_EQ(p.tipX, dot.getX() - panel::kGap);
    EXPECT_EQ(p.tipY, dot.getCentreY());
}

TEST(ModDotPanelGeometry, ATallPanelIsCappedToTheScreenAndKeepsItsArrowReachable) {
    const juce::Rectangle<int> dot(100, 590, 12, 12);
    const auto p = panel::place(dot, {280, 5000}, kScreen);

    EXPECT_EQ(p.panel.getHeight(), panel::maxPanelHeight(kScreen));
    EXPECT_TRUE(kScreen.contains(p.panel));
    EXPECT_GE(p.tipY, p.panel.getY());
    EXPECT_LE(p.tipY, p.panel.getBottom());
}

TEST(ModDotPanelGeometry, TheOutlineIsOneClosedPathThatTakesInTheArrow) {
    const juce::Rectangle<int> dot(100, 200, 12, 12);
    for (const auto& d : {dot, juce::Rectangle<int>(700, 200, 12, 12)}) {
        const auto p = panel::place(d, {280, 150}, kScreen);
        const auto path = panel::outline(p);
        const auto bounds = path.getBounds();

        const float tipEdge = p.arrowOnLeft ? bounds.getX() : bounds.getRight();
        EXPECT_FLOAT_EQ(tipEdge, (float)p.tipX) << "the arrow is part of the same path";
        EXPECT_TRUE(path.contains((float)p.panel.getCentreX(), (float)p.panel.getCentreY()));
        const float nearTip = p.arrowOnLeft ? (float)p.tipX + 2.0f : (float)p.tipX - 2.0f;
        EXPECT_TRUE(path.contains(nearTip, (float)p.tipY)) << "inside the arrow";
        EXPECT_FALSE(path.contains(nearTip, (float)p.tipY - 12.0f)) << "and nothing wider than the arrow";

        int subPaths = 0;
        for (juce::Path::Iterator it(path); it.next();)
            subPaths += it.elementType == juce::Path::Iterator::startNewSubPath ? 1 : 0;
        EXPECT_EQ(subPaths, 1);
    }
}

TEST(ModDotPanelFrameTest, FollowsThePanelsGrowthKeepingTheArrowLevelWithTheDotAndOnScreen) {
    juce::Component screen;
    screen.setBounds(kScreen);
    juce::Component anchor;
    const juce::Rectangle<int> dot(100, 500, 12, 12);
    auto content = std::make_unique<juce::Component>();
    auto* contentPtr = content.get();
    contentPtr->setSize(280, 120);
    ModDotPanelFrame frame(std::move(content), anchor, dot, kScreen);
    screen.addAndMakeVisible(frame);

    int lastTop = frame.getY();
    for (const int height : {200, 300, 400}) {
        contentPtr->setSize(280, height);
        EXPECT_TRUE(kScreen.contains(frame.getBounds().reduced(ModDotPanelFrame::kShadow - panel::kScreenMargin)))
            << "the window follows on screen at " << height;
        EXPECT_EQ(frame.getY() + frame.placement().tipY, dot.getCentreY())
            << "arrow tip level with the dot at " << height;
        EXPECT_LE(frame.getY(), lastTop);
        lastTop = frame.getY();
        EXPECT_EQ(contentPtr->getHeight(), height);
        EXPECT_EQ(frame.getY() + contentPtr->getY(), frame.getY() + ModDotPanelFrame::kShadow);
    }
}

// The window swallows presses in its margin, so it must end short of the dot on whichever side the panel opens, or a
// second press on the dot would close the panel and open it again.
TEST(ModDotPanelFrameTest, TheShadowMarginNeverCoversTheDotOnEitherSide) {
    juce::Component screen;
    screen.setBounds(kScreen);
    juce::Component anchor;
    std::set<bool> sides;
    for (const int x : {100, kScreen.getRight() - 60}) {
        const juce::Rectangle<int> dot(x, 200, 12, 12);
        auto content = std::make_unique<juce::Component>();
        content->setSize(280, 200);
        ModDotPanelFrame frame(std::move(content), anchor, dot, kScreen);
        screen.addAndMakeVisible(frame);
        EXPECT_FALSE(frame.getBounds().intersects(dot)) << "dot at " << x;
        sides.insert(frame.placement().arrowOnLeft);
    }
    EXPECT_EQ(sides.size(), 2u) << "both sides were tried";
}

// The window takes every press (a native window swallows a press its components decline); the panel and its arrow are
// the body's, and the margin is left to the frame, which closes the panel on it (PopupDismissPathsTests).
TEST(ModDotPanelFrameTest, ThePanelAndItsArrowAreTheBodysAndTheMarginIsTheFrames) {
    juce::Component screen;
    screen.setBounds(kScreen);
    juce::Component anchor;
    auto content = std::make_unique<juce::Component>();
    content->setSize(280, 200);
    ModDotPanelFrame frame(std::move(content), anchor, juce::Rectangle<int>(100, 200, 12, 12), kScreen);
    screen.addAndMakeVisible(frame);

    const auto& p = frame.placement();
    auto* inPanel = frame.getComponentAt(p.panel.getCentreX(), p.panel.getCentreY());
    EXPECT_TRUE(inPanel == &frame.body() || frame.body().isParentOf(inPanel))
        << "the panel is the body's (its content)";
    EXPECT_EQ(frame.getComponentAt(p.tipX + 2, p.tipY), &frame.body()) << "the arrow is part of the shape";
    EXPECT_EQ(frame.getComponentAt(1, 1), &frame) << "the shadow margin is the frame's, not nobody's";
}

TEST(ModDotPanelFrameTest, ClosingReportsOnceItIsGone) {
    juce::Component anchor;
    auto content = std::make_unique<juce::Component>();
    content->setSize(280, 100);
    ModDotPanelFrame frame(std::move(content), anchor, juce::Rectangle<int>(100, 200, 12, 12), kScreen);
    int closed = 0;
    frame.onClosed = [&] { ++closed; };

    frame.close();
    frame.close();

    EXPECT_EQ(closed, 1) << "a second close while closing does nothing";
    EXPECT_TRUE(frame.isClosing());
}

namespace {

struct AnimateOffScreenGuard {
    AnimateOffScreenGuard() { synth::ui::PopupMotion::setAnimateOffScreenForTest(true); }
    ~AnimateOffScreenGuard() { synth::ui::PopupMotion::setAnimateOffScreenForTest(false); }
};

bool pumpUntil(const std::function<bool()>& done) {
    const auto deadline = juce::Time::getMillisecondCounter() + 2000;
    while (!done() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    return done();
}

struct MotionFrame {
    juce::Component anchor;
    std::unique_ptr<ModDotPanelFrame> frame;
    int closed = 0;
    float alphaAtClose = -1.0f; // the window's alpha at the moment onClosed ran
    MotionFrame() {
        auto content = std::make_unique<juce::Component>();
        content->setSize(280, 100);
        frame = std::make_unique<ModDotPanelFrame>(std::move(content), anchor, juce::Rectangle<int>(100, 200, 12, 12),
                                                   kScreen);
        frame->onClosed = [this] {
            alphaAtClose = frame->getAlpha();
            ++closed;
        };
        synth::ui::PopupMotion::attach(*frame, frame->motionStyle());
        frame->setVisible(true);
    }
};

// Reads the fade's alpha between pumps and checks it only goes down. It stops reading once onClosed has run: a turn
// later the frame puts its alpha back to 1.0 (a window that lives on after a vetoed close is whole), and a loaded
// runner delivers that turn inside the same pump slice as the close, so a read after it sees 1.0, which is the
// restore and not a re-show. alphaAtClose is the fade's own last value.
struct FadeReads {
    float last = 1.0f;
    bool monotonic = true;
    void sample(const MotionFrame& m) {
        if (m.closed != 0)
            return;
        const float alpha = m.frame->getAlpha();
        monotonic = monotonic && alpha <= last;
        last = alpha;
    }
};

} // namespace

TEST(ModDotPanelFrameTest, MotionGrowsOutOfTheDotWithASoftOvershoot) {
    juce::Component anchor;
    auto content = std::make_unique<juce::Component>();
    content->setSize(280, 100);
    ModDotPanelFrame frame(std::move(content), anchor, juce::Rectangle<int>(100, 200, 12, 12), kScreen);
    const auto style = frame.motionStyle();
    EXPECT_TRUE(style.overshoot);
    EXPECT_FLOAT_EQ(style.inStartScale, 0.4f);
    EXPECT_FLOAT_EQ(style.outEndScale, 0.04f) << "it leaves by shrinking into the dot, not to half size";
    EXPECT_DOUBLE_EQ(style.inMs, 200.0);
    EXPECT_DOUBLE_EQ(style.outMs, 140.0);
    EXPECT_FLOAT_EQ(style.inSlidePx, 0.0f) << "the scale moves the panel; the window itself stays put";
    ASSERT_TRUE(style.anchor != nullptr);
    EXPECT_EQ(style.anchor(), juce::Point<int>(106, 206)) << "the dot's centre, not the pointer";
    ASSERT_TRUE(style.body != nullptr);
    EXPECT_EQ(style.body(), &frame.body());
    ASSERT_TRUE(style.bodyPivot != nullptr);
    EXPECT_EQ(style.bodyPivot(), (juce::Point<int>(106, 206) - frame.getPosition()).toFloat())
        << "scales about the dot's centre in the frame's own coordinates";
}

TEST(ModDotPanelFrameTest, EverythingTheWindowDrawsLivesInOneBodyThatFillsTheFrame) {
    juce::Component anchor;
    auto content = std::make_unique<juce::Component>();
    auto* contentPtr = content.get();
    contentPtr->setSize(280, 100);
    ModDotPanelFrame frame(std::move(content), anchor, juce::Rectangle<int>(100, 200, 12, 12), kScreen);
    EXPECT_EQ(frame.body().getBounds(), frame.getLocalBounds());
    EXPECT_TRUE(frame.body().isParentOf(contentPtr)) << "the panel scales with its outline";
    contentPtr->setSize(280, 300);
    EXPECT_EQ(frame.body().getBounds(), frame.getLocalBounds()) << "the body follows the frame's growth";
    const auto& p = frame.placement();
    EXPECT_TRUE(frame.body().hitTest(p.tipX + 2, p.tipY));
    EXPECT_FALSE(frame.body().hitTest(1, 1));
    EXPECT_FALSE(frame.body().isTransformed()) << "at rest nothing is scaled";
}

TEST(ModDotPanelFrameTest, TheLeavingShrinkEndsWithTheBodyBackAtFullSize) {
    AnimateOffScreenGuard seam;
    MotionFrame m;
    m.frame->close();
    ASSERT_TRUE(pumpUntil([&] { return m.closed == 1; }));
    pumpUntil([] { return false; });
    EXPECT_FALSE(m.frame->body().isTransformed()) << "a panel that lives on after a vetoed close is whole";
}

TEST(ModDotPanelFrameTest, EscapeFadesTheLiveWindowOutThenClosesAndTheDotStaysReachable) {
    AnimateOffScreenGuard seam;
    MotionFrame m;
    EXPECT_TRUE(m.frame->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_TRUE(m.frame->isClosing());
    EXPECT_EQ(m.closed, 0) << "the window is still there while it fades";
    EXPECT_TRUE(synth::ui::PopupMotion::isDismissing(*m.frame));
    bool frameClicks = true, frameChildClicks = true, anchorClicks = false, anchorChildClicks = false;
    m.frame->getInterceptsMouseClicks(frameClicks, frameChildClicks);
    m.anchor.getInterceptsMouseClicks(anchorClicks, anchorChildClicks);
    EXPECT_FALSE(frameClicks) << "a fading panel takes no clicks";
    EXPECT_TRUE(anchorClicks) << "the dot keeps taking clicks";
    ASSERT_TRUE(pumpUntil([&] { return m.closed == 1; }));
    EXPECT_FALSE(m.frame->isVisible());
}

TEST(ModDotPanelFrameTest, ClickingTheDotAgainMidFadeCutsTheFadeShortAndClosesOnce) {
    AnimateOffScreenGuard seam;
    MotionFrame m;
    m.frame->close();
    ASSERT_TRUE(m.frame->isClosing());
    m.frame->finishClosingNow();
    EXPECT_FALSE(m.frame->isVisible());
    ASSERT_TRUE(pumpUntil([&] { return m.closed >= 1; }));
    pumpUntil([] { return false; }); // let any second close show up
    EXPECT_EQ(m.closed, 1);
}

TEST(ModDotPanelFrameTest, ClosesAtOnceWhenNoWindowIsOnScreen) {
    MotionFrame m; // no animate-off-screen seam: the headless contract
    m.frame->close();
    EXPECT_EQ(m.closed, 1) << "final state is there before close() returns";
}

// A press on an empty canvas (another top-level component) closes the panel through ONE fade: the window stays shown,
// only gets more transparent, and nothing re-shows or pictures it again.
TEST(ModDotPanelFrameTest, ClickingEmptyCanvasFadesOutExactlyOnceWithoutAReshow) {
    AnimateOffScreenGuard seam;
    MotionFrame m;
    juce::Component canvas;
    canvas.setBounds(0, 0, 400, 300);
    int shown = 0;
    struct Watch : juce::ComponentListener {
        int* count;
        void componentVisibilityChanged(juce::Component& c) override {
            if (c.isVisible())
                ++*count;
        }
    } watch;
    watch.count = &shown;
    m.frame->addComponentListener(&watch);
    const juce::MouseEvent press(juce::Desktop::getInstance().getMainMouseSource(), {50, 50}, kPlainMouse, 0.0f, 0.0f,
                                 0.0f, 0.0f, 0.0f, &canvas, &canvas, juce::Time::getCurrentTime(), {50, 50},
                                 juce::Time::getCurrentTime(), 1, false);
    static_cast<juce::MouseListener&>(*m.frame).mouseDown(press);
    static_cast<juce::MouseListener&>(*m.frame).mouseDown(press); // a second press while fading changes nothing

    EXPECT_TRUE(m.frame->isClosing());
    EXPECT_TRUE(synth::ui::PopupMotion::isDismissing(*m.frame));
    FadeReads reads;
    ASSERT_TRUE(pumpUntil([&] {
        reads.sample(m);
        return m.closed >= 1;
    }));
    EXPECT_LE(m.alphaAtClose, reads.last) << "the fade ends no higher than it was";
    EXPECT_TRUE(reads.monotonic) << "the alpha only goes down";
    EXPECT_EQ(shown, 0) << "nothing re-shows the window";
    EXPECT_EQ(synth::ui::PopupMotion::getNumLeavingGhosts(), 0) << "no second, leaving picture on top of the fade";
    pumpUntil([] { return false; });
    EXPECT_EQ(m.closed, 1);
    m.frame->removeComponentListener(&watch);
}

// The frame puts its alpha back to 1.0 a turn after onClosed (a close can be vetoed). On a loaded runner the
// fade's end, the close and that restore all land inside one pump slice, so a read after the slice sees 1.0. The old
// read (every poll, to within 2e-3) took that for a re-show and flaked; FadeReads stops at the close. Here the loaded
// ordering is made certain: the test clock ends the fade and one pump delivers every queued turn before any read.
TEST(ModDotPanelFrameTest, ARestoreToWholeAfterTheCloseIsNotAReShowInTheFadeReads) {
    AnimateOffScreenGuard seam;
    MotionFrame m;
    m.frame->close();
    ASSERT_TRUE(synth::ui::PopupMotion::isDismissing(*m.frame));
    synth::ui::PopupMotion::stepMotionForTest(*m.frame, 0.0);
    synth::ui::PopupMotion::stepMotionForTest(*m.frame, m.frame->motionStyle().outMs * 2.0);
    EXPECT_FLOAT_EQ(m.frame->getAlpha(), 0.0f) << "the fade ended";
    ASSERT_TRUE(pumpUntil([&] { return m.closed == 1 && m.frame->getAlpha() >= 1.0f; }));
    EXPECT_FLOAT_EQ(m.alphaAtClose, 0.0f) << "onClosed ran with the fade finished";

    // What a poll landing after the slice reads: the restore, 1.0 after 0.0.
    const float lastRead = 0.0f;
    EXPECT_GT(m.frame->getAlpha(), lastRead + 2e-3f) << "the old read called this a re-show";
    FadeReads reads;
    reads.last = lastRead;
    reads.sample(m);
    EXPECT_TRUE(reads.monotonic) << "reads stop once the close has run";
}

// Regression test for FRO793: the panel grew out of its dot but on close it left at almost full size, fading, and
// never reached the dot. Stepping the leaving tween shows it shrinking, steadily, down onto the dot while it fades.
TEST(ModDotPanelFrameTest, ClosingShrinksThePanelFrameByFrameBackIntoItsDot) {
    AnimateOffScreenGuard seam;
    synth::ui::setReducedMotionForTest(false);
    MotionFrame m;
    ASSERT_TRUE(pumpUntil([&] { return m.frame->getAlpha() >= 0.999f && !m.frame->body().isTransformed(); }));

    m.frame->close();
    ASSERT_TRUE(m.frame->isClosing());
    const double total = m.frame->motionStyle().outMs;
    std::vector<float> scales, alphas;
    for (const double fraction : {0.0, 0.25, 0.5, 0.75, 0.99}) {
        synth::ui::PopupMotion::stepMotionForTest(*m.frame, total * fraction);
        scales.push_back(m.frame->body().isTransformed() ? m.frame->body().getTransform().getScaleFactor() : 1.0f);
        alphas.push_back(m.frame->getAlpha());
    }
    synth::ui::setReducedMotionForTest(std::nullopt);

    for (size_t i = 1; i < scales.size(); ++i) {
        EXPECT_LT(scales[i], scales[i - 1] + 1e-4f) << "it only gets smaller, frame " << i;
        EXPECT_LT(alphas[i], alphas[i - 1] + 1e-4f) << "and only fainter, frame " << i;
    }
    EXPECT_FLOAT_EQ(scales.front(), 1.0f) << "it starts at full size";
    EXPECT_GT(scales[2], 0.5f) << "halfway out it is strictly between full size and the dot";
    EXPECT_LT(scales[2], 1.0f);
    EXPECT_GT(alphas[2], 0.0f);
    EXPECT_LT(alphas[2], 1.0f);
    EXPECT_LT(scales.back(), 0.1f) << "on the last frame it is down on the dot, not at half size";
    pumpUntil([&] { return m.closed >= 1; });
}

TEST(ModDotPanelFrameTest, APressInAQuestionTheListRaisedLeavesItOpen) {
    juce::Component screen;
    screen.setBounds(kScreen);
    juce::Component anchor, elsewhere;
    auto content = std::make_unique<juce::Component>();
    content->setSize(280, 120);
    ModDotPanelFrame frame(std::move(content), anchor, {100, 300, 12, 12}, kScreen);
    screen.addAndMakeVisible(frame);
    bool closed = false;
    frame.onClosed = [&closed] { closed = true; };
    const auto pressOn = [&frame](juce::Component& target) {
        const juce::Point<float> at(4.0f, 4.0f);
        const auto now = juce::Time::getCurrentTime();
        static_cast<juce::Component&>(frame).mouseDown(juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(), at, kPlainMouse, juce::MouseInputSource::defaultPressure,
            0.0f, 0.0f, 0.0f, 0.0f, &target, &target, now, at, now, 1, false));
    };

    juce::Component question, button;
    question.addAndMakeVisible(button);
    question.addToDesktop(0);
    question.setVisible(true);
    question.enterModalState(false);
    pressOn(button);
    EXPECT_FALSE(frame.isClosing()) << "answering the question keeps the list";
    question.exitModalState(0);

    pressOn(elsewhere);
    EXPECT_TRUE(frame.isClosing() || closed) << "a press anywhere else still closes it";
}
