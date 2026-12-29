// The Place row on its own: one Tab stop, the arrows and a click pick a segment, a segment that is off is stepped over
// and says why, a long track name gives way before the words do, and nothing changes in one frame.
#include "AI/PlanRevert/PlanPlacement.h"
#include "UI/Assistant/AIChatComponent/EffectMark.h"
#include "UI/Assistant/AIChatComponent/PlaceRow.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/BuiltInThemes.h"
#include <gtest/gtest.h>

using synth::PlaceRow;
using synth::PlaceState;
using synth::planplace::Choice;

namespace {

PlaceState asking(const juce::String& track = "Drums") {
    PlaceState s;
    s.asks = true;
    s.settled = true;
    s.options[0] = {"New track",
                    {{synth::planplace::Effect::added, "A second track " + track + " 2 will be added"}},
                    {{synth::planplace::Effect::added, "Added as " + track + " 2"}},
                    ""};
    s.options[1] = {"Replace",
                    {{synth::planplace::Effect::removed, "Clears bars 1-16 on " + track},
                     {synth::planplace::Effect::added, "Puts the new part there"}},
                    {{synth::planplace::Effect::removed, "Cleared bars 1-16 on " + track}},
                    ""};
    s.options[2] = {"Merge into " + track,
                    {{synth::planplace::Effect::changed, "New notes play together with yours on " + track}},
                    {{synth::planplace::Effect::changed, "Merged into " + track}},
                    ""};
    return s;
}

// The row in a parent, answering a pick the way a card does.
struct Rig {
    explicit Rig(PlaceState s, int width = 360)
        : state(std::move(s)) {
        parent.setSize(400, 200);
        parent.addChildComponent(row);
        row.setSize(width, 80);
        row.onPicked = [this](Choice c) {
            ++picks;
            state.choice = c;
            row.show(&state, true);
        };
        row.show(&state, false);
        row.setSize(width, row.heightNow(width));
    }
    bool press(int code) { return row.keyPressed(juce::KeyPress(code)); }
    juce::MouseEvent at(Choice c) {
        const auto p = row.segmentBounds(c).getCentre().toFloat();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
                                juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                0.0f, &row, &row, juce::Time::getCurrentTime(), p, juce::Time::getCurrentTime(), 1,
                                false);
    }
    void click(Choice c) {
        row.mouseDown(at(c));
        row.mouseUp(at(c));
    }
    PlaceState state;
    juce::Component parent;
    PlaceRow row;
    int picks = 0;
};

struct AnimateOffScreen {
    AnimateOffScreen() { synth::ui::FadeVisibility::setAnimateOffScreenForTest(true); }
    ~AnimateOffScreen() {
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
};

struct ReduceMotion {
    ReduceMotion() { synth::ui::setReducedMotionForTest(true); }
    ~ReduceMotion() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

// How many pixels of the highlight's strong colour the row paints inside `area` (its words and bases are greys).
// Drawn in software: on Windows the default image is Direct2D-backed and its pixels read back empty here.
int highlightPixels(PlaceRow& row, juce::Rectangle<int> area) {
    juce::Image image(juce::Image::ARGB, row.getWidth(), row.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    row.paint(g);
    int count = 0;
    const auto in = area.getIntersection(image.getBounds());
    for (int y = in.getY(); y < in.getBottom(); ++y)
        for (int x = in.getX(); x < in.getRight(); ++x) {
            const auto p = image.getPixelAt(x, y);
            if (p.getAlpha() > 40 && p.getSaturation() > 0.7f)
                ++count;
        }
    return count;
}

juce::String valueOf(juce::Component& c) {
    auto handler = c.createAccessibilityHandler();
    auto* value = handler->getValueInterface();
    return value != nullptr ? value->getCurrentValueAsString() : juce::String();
}

} // namespace

TEST(PlaceRow, ArrowsMoveTheChoiceAndStopAtTheEnds) {
    Rig r(asking());
    EXPECT_TRUE(r.row.getWantsKeyboardFocus());
    EXPECT_EQ(r.row.getTitle(), "Place");
    EXPECT_EQ(valueOf(r.row), "New track");
    EXPECT_TRUE(r.press(juce::KeyPress::leftKey)) << "at the end the arrow stays the row's";
    EXPECT_EQ(r.picks, 0);
    r.press(juce::KeyPress::rightKey);
    EXPECT_EQ(r.state.choice, Choice::replace);
    r.press(juce::KeyPress::rightKey);
    EXPECT_EQ(r.state.choice, Choice::merge);
    EXPECT_EQ(valueOf(r.row), "Merge into Drums");
    EXPECT_EQ(r.row.lineText(), "New notes play together with yours on Drums");
    EXPECT_TRUE(r.row.getDescription().contains("New notes play together with yours on Drums"));
    r.press(juce::KeyPress::rightKey);
    EXPECT_EQ(r.picks, 2);
    EXPECT_FALSE(r.press(juce::KeyPress::tabKey)) << "Tab goes on to the buttons";
}

TEST(PlaceRow, AClickPicksAndASegmentThatIsOffSaysWhy) {
    auto s = asking();
    s.options[1].whyOff = "Drums is frozen";
    Rig r(s);
    r.click(Choice::replace);
    EXPECT_EQ(r.picks, 0) << "off";
    r.row.mouseMove(r.at(Choice::replace));
    EXPECT_TRUE(r.row.getTooltip().contains("Drums is frozen")) << r.row.getTooltip();
    EXPECT_TRUE(r.row.getDescription().contains("Replace is off: Drums is frozen")) << r.row.getDescription();
    r.press(juce::KeyPress::rightKey);
    EXPECT_EQ(r.state.choice, Choice::merge) << "the arrow steps over it";
    r.click(Choice::newTrack);
    EXPECT_EQ(r.state.choice, Choice::newTrack);
}

TEST(PlaceRow, ALongTrackNameGivesWayAndTheRowFitsEveryWidth) {
    const juce::String name = "Lead guitar through the old tape machine";
    for (const int width : {150, 160, 200, 260, 320, 420}) {
        Rig r(asking(name), width);
        for (const auto c : {Choice::newTrack, Choice::replace, Choice::merge}) {
            const auto b = r.row.segmentBounds(c);
            EXPECT_GE(b.getX(), 0) << width;
            EXPECT_LE(b.getRight(), width) << width;
            EXPECT_GE(b.getWidth(), 50) << width;
        }
        EXPECT_FALSE(r.row.segmentBounds(Choice::replace).intersects(r.row.segmentBounds(Choice::merge))) << width;
        const auto shown = r.row.shownLabel(Choice::merge);
        EXPECT_TRUE(shown.startsWith("Merge into Lead")) << width << ": " << shown;
        EXPECT_TRUE(shown.endsWith("...")) << width << ": " << shown;
        EXPECT_EQ(r.row.shownLabel(Choice::replace), "Replace");
        r.row.mouseMove(r.at(Choice::merge));
        EXPECT_TRUE(r.row.getTooltip().contains(name)) << "the whole name is in the tooltip";
    }
}

TEST(PlaceRow, ItGrowsInTheHighlightSlidesAndNothingLandsInOneFrame) {
    Rig r(asking());
    const int full = r.row.heightNow(360);
    r.row.show(nullptr, false);
    EXPECT_EQ(r.row.heightNow(360), 0);

    const AnimateOffScreen animate;
    r.row.show(&r.state, true);
    EXPECT_EQ(r.row.heightNow(360), 0) << "frame 0 has no height yet";
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_GT(r.row.heightNow(360), 0);
    EXPECT_LT(r.row.heightNow(360), full);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(r.row.heightNow(360), full);

    r.press(juce::KeyPress::rightKey);
    EXPECT_LT(r.row.slideForTesting(), 1.0f) << "the highlight has only set off";
    r.row.stepSlideForTest(1.0f);
    EXPECT_FLOAT_EQ(r.row.slideForTesting(), 1.0f);
}

TEST(PlaceRow, AfterApplyOnlyTheLineIsLeft) {
    Rig r(asking());
    const int asked = r.row.heightNow(360);
    r.state.choice = Choice::merge;
    r.state.resting = {{synth::planplace::Effect::changed, "Merged into Drums"}};
    r.row.show(&r.state, true);
    EXPECT_EQ(r.row.lineText(), "Merged into Drums");
    EXPECT_FALSE(r.row.getWantsKeyboardFocus());
    EXPECT_LT(r.row.heightNow(360), asked);
    EXPECT_EQ(valueOf(r.row), "Merged into Drums");
    r.press(juce::KeyPress::leftKey);
    r.click(Choice::newTrack);
    EXPECT_EQ(r.picks, 0) << "what was done is not picked again";
}

TEST(PlaceRow, TheLineNeverCrossesTheSegmentsAsTheyLeave) {
    Rig r(asking());
    const int asked = r.row.heightNow(360);
    const int line = asked - r.row.segmentBounds(Choice::newTrack).getBottom();
    ASSERT_GT(highlightPixels(r.row, r.row.segmentBounds(Choice::newTrack)), 0);

    const AnimateOffScreen animate;
    r.state.resting = {{synth::planplace::Effect::added, "Added as Drums 2"}};
    r.row.show(&r.state, true);
    synth::ui::FadeAmount::stepAllForTest(0.4f);
    const int now = r.row.heightNow(360);
    ASSERT_LT(now, asked);
    const int lineTop = now - line;
    EXPECT_GT(highlightPixels(r.row, {0, 0, 360, lineTop}), 0) << "the segments are still leaving";
    EXPECT_EQ(highlightPixels(r.row, {0, lineTop + 3, 360, asked}), 0) << "nothing of them is under the line";
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    r.row.stepSlideForTest(1.0f);
}

TEST(PlaceRow, ReduceMotionFadesAndMovesNothing) {
    Rig r(asking());
    const int full = r.row.heightNow(360);
    const auto between = r.row.segmentBounds(Choice::replace).reduced(6, 2);
    r.row.show(nullptr, false);
    const AnimateOffScreen animate;
    {
        const ReduceMotion still;
        r.row.show(&r.state, true);
        EXPECT_EQ(r.row.heightNow(360), full) << "the room is there at once, only the fade runs";
        EXPECT_FLOAT_EQ(r.row.getAlpha(), 0.0f);
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        r.click(Choice::merge);
        r.row.stepSlideForTest(0.5f);
        EXPECT_EQ(highlightPixels(r.row, between), 0) << "the highlight fades across, it does not pass over Replace";
        r.row.stepSlideForTest(1.0f);
    }
    r.click(Choice::newTrack);
    r.row.stepSlideForTest(0.5f);
    EXPECT_GT(highlightPixels(r.row, between), 0) << "with motion on it slides over Replace";
    r.row.stepSlideForTest(1.0f);
}

TEST(PlaceRow, NothingToAskTakesNoRoom) {
    PlaceState s;
    Rig r(s);
    EXPECT_FALSE(r.row.isShown());
    EXPECT_EQ(r.row.extraHeight(360, 8), 0);
}

TEST(PlaceRow, EachEffectHasItsOwnLineAndTheHeightFollowsTheCount) {
    Rig r(asking());
    const int one = r.row.heightNow(360);
    r.press(juce::KeyPress::rightKey);
    ASSERT_EQ(r.row.lines().size(), 2u);
    EXPECT_GE(r.row.heightNow(360), one + synth::effectmark::kSize);
    EXPECT_EQ(r.row.lineText(), "Clears bars 1-16 on Drums. Puts the new part there");
    EXPECT_GT(r.row.heightNow(150), r.row.heightNow(360)) << "a narrow card wraps the words under each other";
}

TEST(PlaceRow, TheHeightGlidesBetweenDifferentLineCounts) {
    Rig r(asking());
    const int one = r.row.heightNow(360);
    const AnimateOffScreen animate;
    r.press(juce::KeyPress::rightKey);
    r.row.stepSlideForTest(1.0f);
    const int two = r.row.heightNow(360);
    r.press(juce::KeyPress::leftKey);
    r.row.stepSlideForTest(0.5f);
    EXPECT_GT(r.row.heightNow(360), one);
    EXPECT_LT(r.row.heightNow(360), two);
    r.row.stepSlideForTest(1.0f);
    EXPECT_EQ(r.row.heightNow(360), one);
}

TEST(PlaceRow, EveryMarkReadsInEveryTheme) {
    const auto contrast = [](juce::Colour a, juce::Colour b) {
        const auto luminance = [](juce::Colour x) {
            const auto channel = [](float v) {
                return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
            };
            return 0.2126f * channel(x.getFloatRed()) + 0.7152f * channel(x.getFloatGreen()) +
                   0.0722f * channel(x.getFloatBlue());
        };
        const float hi = juce::jmax(luminance(a), luminance(b)), lo = juce::jmin(luminance(a), luminance(b));
        return (hi + 0.05f) / (lo + 0.05f);
    };
    using synth::planplace::Effect;
    for (const auto& theme : synth::theme::builtInThemes())
        for (const auto effect : {Effect::added, Effect::removed, Effect::changed}) {
            const auto& c = theme.colors;
            const auto hue = synth::effectmark::hue(effect, c);
            const auto behind = effect == Effect::removed ? hue : c.bg1.overlaidWith(hue.withMultipliedAlpha(0.16f));
            EXPECT_GE(contrast(synth::effectmark::ink(effect, c), behind), 3.0f)
                << theme.name << " " << synth::effectmark::word(effect);
        }
}
