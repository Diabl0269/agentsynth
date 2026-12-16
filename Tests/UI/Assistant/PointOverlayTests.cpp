// PointOverlayTests.cpp
// Point mode's surface over the work area, driven by real mouse events and keys sent to the components the pointer
// would reach: a drag gives a box, a click gives a point, Esc leaves, Tab and Return pick with the keys, the outlines
// stay after the mode is left and follow their parts, and outside the mode the overlay takes no click.

#include "../../TestWait.h"
#include "../Layout/FadeVisibilityTestGuard.h"
#include "UI/Assistant/PointOverlay.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::PointOverlay;

juce::MouseEvent eventOn(juce::Component& target, juce::Point<int> local, juce::Point<int> down, bool dragged) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), local.toFloat(),
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &target, &target, juce::Time::getCurrentTime(), down.toFloat(),
                            juce::Time::getCurrentTime(), 1, dragged);
}

struct Rig {
    Rig() {
        host.setSize(900, 600);
        host.setVisible(true);
        PointOverlay::Callbacks callbacks;
        callbacks.workArea = [this] { return work; };
        callbacks.pick = [this](juce::Rectangle<int> box, std::optional<juce::Point<int>> click) {
            boxes.push_back(box);
            clicks.push_back(click);
            return result;
        };
        callbacks.candidates = [this](juce::Component*) { return parts; };
        callbacks.pickCandidate = [this](const PointOverlay::Candidate& c) {
            picked.push_back(c.name);
            return PointOverlay::PickResult::added;
        };
        callbacks.candidateLit = [this](const PointOverlay::Candidate* c) {
            lit.push_back(c != nullptr ? c->name : juce::String());
        };
        callbacks.outlineArea = [this](int number) { return areas[number]; };
        callbacks.outlineHover = [this](int number) { hovered.push_back(number); };
        callbacks.activeChanged = [this](bool on) { changes.push_back(on); };
        overlay = std::make_unique<PointOverlay>(host, std::move(callbacks));
        host.addAndMakeVisible(below);
        below.setBounds(0, 0, 900, 600);
        below.onClick = [this] { ++belowClicks; };
    }

    // A press at `from`, a drag to `to`, a release: to the component the pointer reaches in the host.
    void drag(juce::Point<int> from, juce::Point<int> to) {
        auto* hit = host.getComponentAt(from);
        ASSERT_NE(hit, nullptr);
        const auto down = hit->getLocalPoint(&host, from);
        hit->mouseDown(eventOn(*hit, down, down, false));
        hit->mouseDrag(eventOn(*hit, hit->getLocalPoint(&host, to), down, true));
        hit->mouseUp(eventOn(*hit, hit->getLocalPoint(&host, to), down, true));
    }
    void click(juce::Point<int> at) {
        auto* hit = host.getComponentAt(at);
        ASSERT_NE(hit, nullptr);
        const auto local = hit->getLocalPoint(&host, at);
        hit->mouseDown(eventOn(*hit, local, local, false));
        hit->mouseUp(eventOn(*hit, local, local, false));
    }
    static juce::KeyPress key(int code, bool shift = false) {
        return juce::KeyPress(code,
                              shift ? juce::ModifierKeys(juce::ModifierKeys::shiftModifier) : juce::ModifierKeys(), 0);
    }

    juce::Component host;
    juce::TextButton below;
    juce::Rectangle<int> work{0, 0, 700, 600};
    std::unique_ptr<PointOverlay> overlay;
    PointOverlay::PickResult result = PointOverlay::PickResult::added;
    std::vector<juce::Rectangle<int>> boxes;
    std::vector<std::optional<juce::Point<int>>> clicks;
    std::vector<PointOverlay::Candidate> parts;
    std::vector<juce::String> picked, lit;
    std::vector<int> hovered;
    std::vector<bool> changes;
    std::map<int, juce::Rectangle<int>> areas;
    int belowClicks = 0;
};

} // namespace

TEST(PointOverlay, ADragOverTheWorkAreaPicksTheBoxAndAClickPicksAPoint) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->start();
    ASSERT_TRUE(rig.overlay->isActive());
    EXPECT_EQ(rig.changes, std::vector<bool>({true}));
    EXPECT_EQ(rig.overlay->getBounds(), rig.work) << "it covers the work area, not the AI panel's side";

    rig.drag({100, 100}, {300, 250});
    ASSERT_EQ(rig.boxes.size(), 1u);
    EXPECT_EQ(rig.boxes[0], juce::Rectangle<int>(100, 100, 200, 150));
    EXPECT_FALSE(rig.clicks[0].has_value()) << "a drag is a box";
    EXPECT_FALSE(rig.overlay->isDragging()) << "the dashed box is gone once it is released";

    rig.click({400, 300});
    ASSERT_EQ(rig.boxes.size(), 2u);
    ASSERT_TRUE(rig.clicks[1].has_value()) << "under 4 px of travel is a click";
    EXPECT_EQ(*rig.clicks[1], juce::Point<int>(400, 300));
    EXPECT_EQ(rig.belowClicks, 0) << "the press never reached what is beneath";
}

TEST(PointOverlay, ABoxDraggedPastTheWorkAreaIsCutToIt) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->start();
    rig.drag({600, 500}, {699, 599});
    ASSERT_EQ(rig.boxes.size(), 1u);
    EXPECT_TRUE(rig.work.contains(rig.boxes[0]));
}

TEST(PointOverlay, ANothingOrFullAnswerSaysSoOnTheHintAndANormalOneDoesNot) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->start();
    const auto resting = rig.overlay->hint();
    EXPECT_TRUE(resting.contains("drag a box over anything")) << resting;
    EXPECT_TRUE(resting.contains("Esc leaves"));

    rig.result = PointOverlay::PickResult::nothing;
    rig.drag({100, 100}, {200, 200});
    EXPECT_EQ(rig.overlay->hint(), "Nothing there to point at");
    rig.result = PointOverlay::PickResult::full;
    rig.drag({100, 100}, {200, 200});
    EXPECT_EQ(rig.overlay->hint(), "Up to three per message") << "a fourth box replaces nothing";
    rig.result = PointOverlay::PickResult::added;
    rig.drag({100, 100}, {200, 200});
    EXPECT_EQ(rig.overlay->hint(), resting);
}

TEST(PointOverlay, EscapeLeavesAndTheOutlinesStay) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.areas[1] = {50, 50, 100, 80};
    rig.overlay->addOutline(1, rig.areas[1]);
    rig.overlay->start();
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::escapeKey)))
        << "Esc is used up, never reaches the app";
    EXPECT_FALSE(rig.overlay->isActive());
    EXPECT_EQ(rig.changes, std::vector<bool>({true, false}));
    EXPECT_EQ(rig.overlay->outlineCount(), 1) << "the outline stays while its chip is in the field";
    EXPECT_TRUE(rig.overlay->isVisible()) << "and so does the surface that draws it";
    EXPECT_FALSE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::escapeKey)))
        << "outside the mode Esc is nobody's here";
}

TEST(PointOverlay, TheKeyTogglesTheModeOnAndOff) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->toggle();
    EXPECT_TRUE(rig.overlay->isActive());
    rig.overlay->toggle();
    EXPECT_FALSE(rig.overlay->isActive());
}

TEST(PointOverlay, TabAndReturnPickAPartWithTheKeysAlone) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.parts = {{"Cutoff on Filter", "control", {10, 10, 40, 40}, 0}, {"Reverb", "card", {100, 10, 80, 80}, 1}};
    rig.overlay->start();
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::tabKey)))
        << "Tab is used up, never moves the focus on";
    EXPECT_EQ(rig.overlay->candidateName(), "Cutoff on Filter") << "the control that had the keys comes first";
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::tabKey)));
    EXPECT_EQ(rig.overlay->candidateName(), "Reverb");
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::tabKey)));
    EXPECT_EQ(rig.overlay->candidateName(), "Cutoff on Filter") << "it wraps";
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::tabKey, true)));
    EXPECT_EQ(rig.overlay->candidateName(), "Reverb") << "Shift+Tab steps back";
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::leftKey)));
    EXPECT_EQ(rig.overlay->candidateName(), "Cutoff on Filter") << "the arrows step too";
    EXPECT_EQ(rig.lit.back(), "Cutoff on Filter") << "the candidate is the one lit";

    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::rightKey)));
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::returnKey)));
    EXPECT_EQ(rig.picked, std::vector<juce::String>({"Reverb"})) << "Return points at it";
    EXPECT_EQ(rig.lit.back(), juce::String()) << "and the light goes";
    EXPECT_TRUE(rig.overlay->keyPressed(Rig::key(juce::KeyPress::returnKey))) << "Return with none lit picks nothing";
    EXPECT_EQ(rig.picked.size(), 1u);
}

TEST(PointOverlay, OutsideTheModeTheOverlayTakesNoClickAndTheViewBeneathGetsIt) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->addOutline(1, {50, 50, 100, 80});
    EXPECT_FALSE(rig.overlay->hitTest(60, 60)) << "an outline takes no clicks";
    EXPECT_EQ(rig.host.getComponentAt(juce::Point<int>(60, 60)), &rig.below);
    rig.overlay->start();
    EXPECT_TRUE(rig.overlay->hitTest(60, 60));
    EXPECT_EQ(rig.host.getComponentAt(juce::Point<int>(60, 60)), rig.overlay.get());
    EXPECT_NE(rig.host.getComponentAt(juce::Point<int>(800, 300)), rig.overlay.get())
        << "the AI panel's side is never taken";
    rig.overlay->leave();
    EXPECT_FALSE(rig.overlay->hitTest(60, 60));
    EXPECT_EQ(rig.host.getComponentAt(juce::Point<int>(60, 60)), &rig.below) << "leaving gives the clicks back";
}

TEST(PointOverlay, OutlinesAreNumberedSentAndClearedByTheirLifecycle) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->addOutline(1, {10, 10, 100, 80});
    rig.overlay->addOutline(2, {200, 10, 100, 80});
    EXPECT_EQ(rig.overlay->outlineCount(), 2);
    EXPECT_EQ(rig.overlay->sentOutlineCount(), 0);
    rig.overlay->markSent();
    EXPECT_EQ(rig.overlay->sentOutlineCount(), 2) << "sent: they stay for the answer";
    EXPECT_EQ(rig.overlay->outlineCount(), 2);
    rig.overlay->clearSent();
    EXPECT_EQ(rig.overlay->outlineCount(), 0);
    EXPECT_FALSE(rig.overlay->isVisible()) << "nothing to show: the surface is gone";

    rig.overlay->addOutline(3, {10, 10, 100, 80});
    rig.overlay->removeOutline(3);
    EXPECT_EQ(rig.overlay->outlineCount(), 0) << "a chip's x takes its outline";
    rig.overlay->addOutline(1, {10, 10, 100, 80});
    rig.overlay->clearOutlines();
    EXPECT_EQ(rig.overlay->outlineCount(), 0);
}

TEST(PointOverlay, AnOutlineFadesInAndItsBadgeGrowsFromEightyPercent) {
    FadeAnimateGuard full(synth::ui::AnimationMode::full);
    Rig rig;
    rig.overlay->setVisible(true);
    rig.overlay->addOutline(1, {10, 10, 100, 80});
    auto* outline = rig.overlay->findChildWithID("aiPointOutline:1");
    ASSERT_NE(outline, nullptr);
    EXPECT_LT(rig.overlay->badgeScale(1), 1.0f);
    EXPECT_NEAR(rig.overlay->badgeScale(1), 0.8f, 0.01f) << "it starts at 80%";
    EXPECT_LT(outline->getAlpha(), 1.0f) << "and the outline starts faded out";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(outline->getAlpha(), 1.0f);

    synth::ui::setAnimationMode(synth::ui::AnimationMode::reduced);
    rig.overlay->addOutline(2, {200, 10, 100, 80});
    EXPECT_FLOAT_EQ(rig.overlay->badgeScale(2), 1.0f) << "Reduce Motion keeps only the fade";
}

TEST(PointOverlay, AnOutlineFollowsItsPartWhileTheViewMoves) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.areas[1] = {50, 50, 100, 80};
    rig.overlay->addOutline(1, rig.areas[1]);
    auto* outline = rig.overlay->findChildWithID("aiPointOutline:1");
    ASSERT_NE(outline, nullptr);
    const auto before = outline->getBounds();
    rig.areas[1] = {150, 90, 100, 80}; // the canvas scrolled
    EXPECT_TRUE(synth::test::waitUntil([&] { return outline->getBounds() != before; }, 2000, 20))
        << "the follow timer moves it within a few ticks";
    EXPECT_EQ(outline->getBounds().getCentre(), rig.areas[1].getCentre());
    rig.overlay->clearOutlines();
}

TEST(PointOverlay, ThePointerInAnOutlineIsHeardFromTheHostsMouseEventsAndLeavingClearsIt) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    Rig rig;
    rig.overlay->addOutline(2, {200, 100, 120, 90});
    auto& listener = rig.overlay->hostListener();
    listener.mouseMove(eventOn(rig.below, {250, 130}, {250, 130}, false));
    EXPECT_EQ(rig.overlay->hoveredOutline(), 2);
    EXPECT_EQ(rig.hovered, std::vector<int>({2}));
    listener.mouseMove(eventOn(rig.below, {260, 140}, {250, 130}, false));
    EXPECT_EQ(rig.hovered.size(), 1u) << "moving inside the same outline says nothing more";
    listener.mouseMove(eventOn(rig.below, {600, 500}, {600, 500}, false));
    EXPECT_EQ(rig.overlay->hoveredOutline(), 0);
    EXPECT_EQ(rig.hovered, std::vector<int>({2, 0}));
}

TEST(PointOverlay, TheFrameAndHintFadeInAndOutWithTheMode) {
    FadeAnimateGuard full(synth::ui::AnimationMode::full);
    Rig rig;
    rig.overlay->setVisible(true);
    rig.overlay->start();
    auto* frame = rig.overlay->findChildWithID("aiPointFrame");
    ASSERT_NE(frame, nullptr);
    EXPECT_LT(frame->getAlpha(), 1.0f) << "faded in, not popped";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(frame->getAlpha(), 1.0f);
    rig.overlay->leave();
    EXPECT_TRUE(frame->isVisible()) << "it fades out, it does not pop";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(frame->isVisible());
}
