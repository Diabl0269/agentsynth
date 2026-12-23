// The toast (Source/UI/Chrome/Toast): a message with one real, focusable action, shown over the canvas and gone by
// itself. Headless, so nothing is on screen and every change lands at once unless a test forces the animated path.

#include "../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"
#include <gtest/gtest.h>

namespace {

struct ToastFixture {
    juce::Component parent;
    synth::ui::ToastComponent toast;
    ToastFixture() {
        parent.setSize(1000, 700);
        parent.addChildComponent(toast);
        toast.placeIn(parent.getLocalBounds());
    }
};

} // namespace

TEST(ToastComponentTests, ShowsTheMessageWithAFocusableActionThatHasATooltip) {
    ToastFixture f;
    f.toast.show("Made 4 modules poly", "Undo", [] {}, "Undo this change");

    EXPECT_TRUE(f.toast.isToastShown());
    EXPECT_TRUE(f.toast.isVisible());
    EXPECT_EQ(f.toast.getMessageForTest(), "Made 4 modules poly");
    auto& action = f.toast.getActionButton();
    EXPECT_TRUE(action.isVisible());
    EXPECT_TRUE(action.getWantsKeyboardFocus());
    EXPECT_EQ(action.getTooltip(), "Undo this change");
    EXPECT_EQ(action.getTitle(), "Undo");
}

TEST(ToastComponentTests, TheActionDismissesTheToastAndRunsOnce) {
    ToastFixture f;
    int runs = 0;
    f.toast.show("Made 2 modules mono", "Undo", [&] { ++runs; }, "Undo this change");

    f.toast.getActionButton().onClick();

    EXPECT_EQ(runs, 1);
    EXPECT_FALSE(f.toast.isToastShown());
    EXPECT_FALSE(f.toast.isVisible());
    f.toast.getActionButton().onClick();
    EXPECT_EQ(runs, 1) << "a second press has nothing left to run";
}

TEST(ToastComponentTests, ItHidesItselfWhenItsTimeIsUp) {
    ToastFixture f;
    f.toast.show("Made 2 modules poly", "Undo", [] {}, "Undo this change");
    f.toast.expireForTest();
    EXPECT_FALSE(f.toast.isToastShown());
    EXPECT_FALSE(f.toast.isVisible());
}

TEST(ToastComponentTests, WithoutAnActionLabelThereIsNoButton) {
    ToastFixture f;
    f.toast.show("Saved");
    EXPECT_TRUE(f.toast.isToastShown());
    EXPECT_FALSE(f.toast.getActionButton().isVisible());
}

TEST(ToastComponentTests, ASecondToastReplacesTheFirst) {
    ToastFixture f;
    int first = 0, second = 0;
    f.toast.show("one", "Undo", [&] { ++first; }, "");
    f.toast.show("two", "Undo", [&] { ++second; }, "");
    EXPECT_EQ(f.toast.getMessageForTest(), "two");
    f.toast.getActionButton().onClick();
    EXPECT_EQ(first, 0);
    EXPECT_EQ(second, 1);
}

TEST(ToastComponentTests, SitsCentredJustAboveTheBottomOfTheAreaItIsPlacedIn) {
    ToastFixture f;
    f.toast.show("Made 4 modules poly", "Undo", [] {}, "Undo this change");
    const auto bounds = f.toast.getBounds();
    EXPECT_NEAR(bounds.getCentreX(), 500, 1);
    EXPECT_EQ(bounds.getBottom(), 700 - synth::ui::ToastComponent::kBottomMargin);
    EXPECT_EQ(bounds.getHeight(), synth::ui::ToastComponent::kHeight);
}

TEST(ToastComponentTests, AnimationsOffLandsAtOnceEvenWhereMotionWouldRun) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    {
        ToastFixture f;
        f.toast.show("Made 4 modules poly", "Undo", [] {}, "Undo this change");
        EXPECT_FLOAT_EQ(f.toast.getProgressForTest(), 1.0f);
        EXPECT_FLOAT_EQ(f.toast.getAlpha(), 1.0f);
    }
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(ToastComponentTests, AnimatedShowStartsHiddenAndSlidesUp) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    synth::ui::setReducedMotionForTest(false);
    {
        ToastFixture f;
        f.toast.show("Made 4 modules poly", "Undo", [] {}, "Undo this change");
        EXPECT_TRUE(f.toast.isVisible());
        EXPECT_FLOAT_EQ(f.toast.getProgressForTest(), 0.0f);
        EXPECT_FLOAT_EQ(f.toast.getAlpha(), 0.0f);
        EXPECT_EQ(f.toast.getBottom(),
                  700 - synth::ui::ToastComponent::kBottomMargin + synth::ui::ToastComponent::kSlidePx)
            << "frame 0 sits the slide distance below its resting place";
    }
    synth::ui::setReducedMotionForTest(std::nullopt);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(ToastComponentTests, ReducedMotionFadesWithoutMoving) {
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    synth::ui::setReducedMotionForTest(true);
    {
        ToastFixture f;
        f.toast.show("Made 4 modules poly", "Undo", [] {}, "Undo this change");
        EXPECT_FLOAT_EQ(f.toast.getAlpha(), 0.0f);
        EXPECT_EQ(f.toast.getBottom(), 700 - synth::ui::ToastComponent::kBottomMargin);
    }
    synth::ui::setReducedMotionForTest(std::nullopt);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

namespace {
// How many glyphs of `message` draw before the ellipsis, given the width paint() leaves for the text.
int glyphsDrawn(const juce::String& message, int textWidth) {
    juce::GlyphArrangement glyphs;
    glyphs.addCurtailedLineOfText(juce::Font(juce::FontOptions(13.0f)), message, 0.0f, 0.0f, (float)textWidth, true);
    return glyphs.getNumGlyphs();
}
float measuredWidth(const juce::String& message) {
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(juce::Font(juce::FontOptions(13.0f)), message, 0.0f, 0.0f);
    return glyphs.getBoundingBox(0, -1, true).getWidth();
}
int glyphsInFull(const juce::String& message) {
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(juce::Font(juce::FontOptions(13.0f)), message, 0.0f, 0.0f);
    return glyphs.getNumGlyphs();
}
} // namespace

// Regression test for FRO1118: a toast cut its message short in a wide window
TEST(ToastComponentTests, AToastIsWideEnoughForItsWholeMessageWhereThereIsRoom) {
    // A 1600 px window with the Sounds sidebar open (about 370 px) leaves the canvas about 1230 px, as MainComponent
    // places the toast.
    juce::Component parent;
    parent.setSize(1600, 900);
    synth::ui::ToastComponent toast;
    parent.addChildComponent(toast);
    toast.placeIn({370, 44, 1230, 800});
    for (const char* text : {"Stamped ee on Filter", "Stamped ee onto the selected Filter",
                             "Stamped a shape with a rather long name on the selected Filter card"}) {
        toast.show(text);
        const int textWidth = toast.getWidth() - 28 - synth::ui::ToastComponent::kIconSlot;
        EXPECT_EQ(glyphsDrawn(text, textWidth), glyphsInFull(text))
            << text << " was shortened in " << textWidth << " px";
    }
}

TEST(ToastComponentTests, AMessageTooLongForTheAreaIsCappedWithAnEllipsis) {
    juce::Component parent;
    parent.setSize(600, 400);
    synth::ui::ToastComponent toast;
    parent.addChildComponent(toast);
    toast.placeIn({0, 0, 600, 400});
    // Repeat words until the line measures well past the area in this machine's font, so the test holds on any font.
    juce::String text("This message is far too long to fit in a toast placed in a narrow window");
    while (measuredWidth(text) < 600.0f + 100.0f)
        text += ", and it keeps going";
    toast.show(text);
    EXPECT_EQ(toast.getWidth(), 600 - 40);
    EXPECT_LT(glyphsDrawn(text, toast.getWidth() - 28 - synth::ui::ToastComponent::kIconSlot), glyphsInFull(text));
}

TEST(ToastComponentTests, TheDefaultSeverityIsInfo) {
    ToastFixture f;
    f.toast.show("Saved");
    EXPECT_EQ(f.toast.getSeverityForTest(), synth::ui::ToastComponent::Severity::info);
    f.toast.show("Cannot connect", {}, {}, {}, synth::ui::ToastComponent::Severity::error);
    EXPECT_EQ(f.toast.getSeverityForTest(), synth::ui::ToastComponent::Severity::error);
    f.toast.show("Saved again");
    EXPECT_EQ(f.toast.getSeverityForTest(), synth::ui::ToastComponent::Severity::info) << "a later show() starts over";
}

// The bar down the left edge is the theme's own warning or error colour in every built-in theme, and an info toast
// has none.
TEST(ToastComponentTests, SeverityShowsAsABarInTheThemesWarningAndErrorColoursInEveryTheme) {
    using Severity = synth::ui::ToastComponent::Severity;
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        for (const auto severity : {Severity::info, Severity::warning, Severity::error}) {
            ToastFixture f;
            f.toast.setLookAndFeel(&lookAndFeel);
            f.toast.show("Cannot connect", {}, {}, {}, severity);
            juce::Image image(juce::Image::ARGB, f.toast.getWidth(), f.toast.getHeight(), true,
                              juce::SoftwareImageType());
            {
                juce::Graphics g(image);
                f.toast.paint(g);
            }
            const auto bar = image.getPixelAt(2, f.toast.getHeight() / 2).withAlpha(1.0f);
            const auto expected =
                (severity == Severity::error ? theme.colors.error : theme.colors.warning).withAlpha(1.0f);
            if (severity == Severity::info)
                EXPECT_NE(bar, theme.colors.error.withAlpha(1.0f)) << theme.name;
            else
                EXPECT_EQ(bar, expected) << theme.name << " severity " << (int)severity;
            f.toast.setLookAndFeel(nullptr);
        }
    }
}

// The icon takes a slot before the text: the toast is wider by exactly that, with or without an action.
TEST(ToastComponentTests, TheIconSlotWidensTheToastAndMovesTheTextRight) {
    ToastFixture f;
    f.toast.show("Saved");
    const int plainWidth = f.toast.getWidth();
    EXPECT_EQ(plainWidth, 14 * 2 + synth::ui::ToastComponent::kIconSlot + (int)std::ceil(measuredWidth("Saved")) + 2);
    EXPECT_EQ(f.toast.getTextBoundsForTest().getX(), 14 + synth::ui::ToastComponent::kIconSlot);
    EXPECT_EQ(f.toast.getIconBoundsForTest().getX(), 14);
}

TEST(ToastComponentTests, TheIconAndTheTextNeverReachTheActionButton) {
    using Severity = synth::ui::ToastComponent::Severity;
    for (const auto severity : {Severity::info, Severity::warning, Severity::error}) {
        for (const char* text : {"Made 4 modules poly", "Undone"}) {
            ToastFixture f;
            f.toast.show(text, "Undo", [] {}, "Undo this change", severity);
            const auto icon = f.toast.getIconBoundsForTest();
            const auto label = f.toast.getTextBoundsForTest();
            const auto button = f.toast.getActionButton().getBounds();
            EXPECT_FALSE(icon.intersects(label)) << text;
            EXPECT_FALSE(icon.intersects(button)) << text;
            EXPECT_FALSE(label.intersects(button)) << text;
            EXPECT_EQ(glyphsDrawn(text, label.getWidth()), glyphsInFull(text)) << text << " was shortened";
        }
    }
}

// Each severity paints its icon in its theme colour (info in the accent), in every built-in theme.
TEST(ToastComponentTests, EachSeverityPaintsItsIconInItsThemeColourInEveryTheme) {
    using Severity = synth::ui::ToastComponent::Severity;
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        for (const auto severity : {Severity::info, Severity::warning, Severity::error}) {
            ToastFixture f;
            f.toast.setLookAndFeel(&lookAndFeel);
            f.toast.show("Cannot connect", {}, {}, {}, severity);
            juce::Image image(juce::Image::ARGB, f.toast.getWidth(), f.toast.getHeight(), true,
                              juce::SoftwareImageType());
            {
                juce::Graphics g(image);
                f.toast.paint(g);
            }
            const auto expected = (severity == Severity::error     ? theme.colors.error
                                   : severity == Severity::warning ? theme.colors.warning
                                                                   : theme.colors.accent)
                                      .withAlpha(1.0f);
            int inkPixels = 0;
            const auto icon = f.toast.getIconBoundsForTest();
            for (int y = icon.getY(); y < icon.getBottom(); ++y)
                for (int x = icon.getX(); x < icon.getRight(); ++x) {
                    const auto px = image.getPixelAt(x, y);
                    if (px.getAlpha() > 200 && std::abs(px.getRed() - expected.getRed()) < 8 &&
                        std::abs(px.getGreen() - expected.getGreen()) < 8 &&
                        std::abs(px.getBlue() - expected.getBlue()) < 8)
                        ++inkPixels;
                }
            EXPECT_GT(inkPixels, 6) << theme.name << " severity " << (int)severity;
            f.toast.setLookAndFeel(nullptr);
        }
    }
}

// The pill hides what is behind it: a theme with a translucent raised surface (Neon) still paints an opaque body.
TEST(ToastComponentTests, TheBodyIsOpaqueInEveryTheme) {
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        ToastFixture f;
        f.toast.setLookAndFeel(&lookAndFeel);
        f.toast.show("Snap on");
        auto probe = [&](juce::Colour backdrop) {
            juce::Image image(juce::Image::ARGB, f.toast.getWidth(), f.toast.getHeight(), true,
                              juce::SoftwareImageType());
            juce::Graphics g(image);
            g.fillAll(backdrop);
            f.toast.paint(g);
            return image.getPixelAt(f.toast.getWidth() - 8, f.toast.getHeight() / 2);
        };
        EXPECT_EQ(probe(juce::Colours::red), probe(juce::Colours::lime)) << theme.name << " shows what is behind it";
        f.toast.setLookAndFeel(nullptr);
    }
}

TEST(ToastComponentTests, TheScreenReaderHearsTheSeverityBeforeTheMessage) {
    using Severity = synth::ui::ToastComponent::Severity;
    ToastFixture f;
    f.toast.show("Saved");
    EXPECT_EQ(f.toast.getTitle(), "Saved");
    f.toast.show("Cannot connect", {}, {}, {}, Severity::error);
    EXPECT_EQ(f.toast.getTitle(), "Error: Cannot connect");
    f.toast.show("Low disk space", {}, {}, {}, Severity::warning);
    EXPECT_EQ(f.toast.getTitle(), "Warning: Low disk space");
}

namespace {
struct ScopedFullMotion {
    ScopedFullMotion() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
        synth::ui::setReducedMotionForTest(false);
    }
    ~ScopedFullMotion() {
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    }
};
} // namespace

// A toast already on screen that a new one replaces (a second hotkey toast, an error after an info) used to swap its
// text and width in one frame; the width glides and the content cross-fades.
TEST(ToastComponentTests, AToastReplacedWhileShownGlidesItsWidthAndCrossFadesInsteadOfSwappingInOneFrame) {
    ScopedFullMotion motion;
    ToastFixture f;
    f.toast.show("Follow: Smooth");
    f.toast.finishMotionForTest();
    ASSERT_FLOAT_EQ(f.toast.getProgressForTest(), 1.0f);
    const int oldWidth = f.toast.getWidth();

    f.toast.show("Cannot connect: an output to an output is not a cable", {}, {}, {},
                 synth::ui::ToastComponent::Severity::error);
    ASSERT_TRUE(f.toast.isSwapRunningForTest());
    EXPECT_FLOAT_EQ(f.toast.getSwapMixForTest(), 0.0f) << "frame 0 still shows the old content";
    EXPECT_EQ(f.toast.getWidth(), oldWidth) << "frame 0 is as wide as the toast that was there";
    EXPECT_FLOAT_EQ(f.toast.getProgressForTest(), 1.0f) << "it does not slide in again, it was already there";

    f.toast.stepSwapForTest(40.0);
    EXPECT_GT(f.toast.getSwapMixForTest(), 0.0f);
    EXPECT_LT(f.toast.getSwapMixForTest(), 1.0f);
    EXPECT_GT(f.toast.getWidth(), oldWidth) << "partway to the wider toast";

    f.toast.finishMotionForTest();
    EXPECT_FALSE(f.toast.isSwapRunningForTest());
    EXPECT_FLOAT_EQ(f.toast.getSwapMixForTest(), 1.0f);
    const int newWidth = f.toast.getWidth();
    EXPECT_GT(newWidth, oldWidth + 40);
}

TEST(ToastComponentTests, TheActionOfAReplacedToastFadesInAndOutAndNeverClicksWhileLeaving) {
    ScopedFullMotion motion;
    ToastFixture f;
    int runs = 0;
    f.toast.show("Made 4 modules poly", "Undo", [&] { ++runs; }, "Undo this change");
    f.toast.finishMotionForTest();
    f.toast.show("Saved");
    ASSERT_TRUE(f.toast.isSwapRunningForTest());
    auto& action = f.toast.getActionButton();
    EXPECT_TRUE(action.isVisible()) << "the old action stays while it fades out";
    bool clicksSelf = true, clicksChildren = true;
    action.getInterceptsMouseClicks(clicksSelf, clicksChildren);
    EXPECT_FALSE(clicksSelf) << "and cannot be pressed, it no longer runs anything";
    f.toast.stepSwapForTest(40.0);
    EXPECT_LT(action.getAlpha(), 1.0f);
    EXPECT_GT(action.getAlpha(), 0.0f);
    f.toast.finishMotionForTest();
    EXPECT_FALSE(action.isVisible());
    EXPECT_EQ(runs, 0);

    f.toast.show("Made 2 modules mono", "Undo", [&] { ++runs; }, "Undo this change");
    ASSERT_TRUE(f.toast.isSwapRunningForTest());
    EXPECT_FLOAT_EQ(action.getAlpha(), 0.0f) << "an arriving action fades in";
    f.toast.finishMotionForTest();
    EXPECT_FLOAT_EQ(action.getAlpha(), 1.0f);
}

TEST(ToastComponentTests, AReplacedToastFadesWithoutGlidingUnderReducedMotionAndLandsAtOnceWithAnimationsOff) {
    ScopedFullMotion motion;
    {
        ToastFixture f;
        f.toast.show("one");
        f.toast.finishMotionForTest();
        synth::ui::setReducedMotionForTest(true);
        const int w = f.toast.getWidth();
        f.toast.show("a message that is a good deal longer than the first");
        ASSERT_TRUE(f.toast.isSwapRunningForTest());
        EXPECT_GT(f.toast.getWidth(), w) << "Reduce Motion: the width lands at once, only the content fades";
        f.toast.finishMotionForTest();
    }
    synth::ui::setReducedMotionForTest(false);
    {
        ToastFixture f;
        f.toast.show("one");
        f.toast.finishMotionForTest();
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        f.toast.show("two, different");
        EXPECT_FALSE(f.toast.isSwapRunningForTest());
        EXPECT_FLOAT_EQ(f.toast.getSwapMixForTest(), 1.0f);
    }
}

TEST(ToastComponentTests, OnlyAToastWithALiveActionOnScreenCanTakeTheTabStop) {
    ToastFixture f;
    EXPECT_FALSE(f.toast.hasFocusableAction()) << "nothing shown";
    f.toast.show("Snap on");
    EXPECT_FALSE(f.toast.hasFocusableAction()) << "a message with no action has nothing to focus";
    f.toast.show("Loop on", "Show timeline", [] {}, "Open the timeline");
    EXPECT_TRUE(f.toast.hasFocusableAction());
    f.toast.dismissNow();
    EXPECT_FALSE(f.toast.hasFocusableAction()) << "gone with the toast";
}

TEST(ToastComponentTests, FocusGoesBackOnlyToAComponentThatStillShows) {
    juce::Component target;
    target.setVisible(true);
    EXPECT_EQ(synth::ui::ToastComponent::focusRestoreTarget(&target), &target);
    target.setVisible(false);
    EXPECT_EQ(synth::ui::ToastComponent::focusRestoreTarget(&target), nullptr);
    EXPECT_EQ(synth::ui::ToastComponent::focusRestoreTarget(nullptr), nullptr);
}

TEST(ToastComponentTests, FocusingTheActionOfAToastWithNoActionDoesNothing) {
    ToastFixture f;
    juce::Component from;
    f.toast.show("Snap on");
    f.toast.focusAction(&from);
    EXPECT_FALSE(f.toast.getActionButton().hasKeyboardFocus(false));
    f.toast.show("Loop on", "Show timeline", [] {});
    f.toast.focusAction(&from);
    f.toast.dismiss();
    EXPECT_FALSE(f.toast.isToastShown());
}

// Regression test for FRO2832: the action sat on the toast as a near-invisible pill, so it read as more message text.
// At rest, untouched by the pointer, its fill stands off the toast's own body and its words off its fill.
TEST(ToastComponentTests, TheActionReadsAsAButtonAtRestInEveryThemeAndSeverity) {
    using Severity = synth::ui::ToastComponent::Severity;
    using synth::test::theme_sweep::contrastRatio;
    for (const auto& theme : synth::theme::builtInThemes()) {
        synth::theme::AppLookAndFeel lookAndFeel;
        lookAndFeel.applyTheme(theme);
        for (const auto severity : {Severity::info, Severity::warning, Severity::error})
            for (const char* label : {"Undo", "Show timeline"}) {
                ToastFixture f;
                f.toast.setLookAndFeel(&lookAndFeel);
                f.toast.show("Cannot connect", label, [] {}, "Tooltip", severity);
                const auto image =
                    f.toast.createComponentSnapshot(f.toast.getLocalBounds(), false, 1.0f, juce::SoftwareImageType());
                const auto button = f.toast.getActionButton().getBounds();
                const auto body = image.getPixelAt(button.getX() - 2, button.getY() + 2);
                const auto fill = image.getPixelAt(button.getX() + 4, button.getCentreY());
                EXPECT_GE(contrastRatio(fill, body), 3.0) << theme.name << " severity " << (int)severity;
                double strongest = 1.0;
                for (int x = button.getX() + 4; x < button.getRight() - 4; ++x)
                    strongest = juce::jmax(strongest, contrastRatio(image.getPixelAt(x, button.getCentreY()), fill));
                EXPECT_GE(strongest, 3.0) << theme.name << ": the words do not read on the pill";
                f.toast.setLookAndFeel(nullptr);
            }
    }
}
