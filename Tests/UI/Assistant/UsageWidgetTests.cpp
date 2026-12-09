// UsageWidgetTests.cpp -- the AI panel's one usage widget: the UsageSummary behind it (the words, the refill date, the
// limit), the widget's states (signed-out pill, pie, full red pie at the limit), its motion, its place in the title
// bar, its keys and the details card it opens, and the guard for bug kind same-number-two-sources: every surface that
// shows the usage count reads the one model.
#include "../../TestWait.h"
#include "../Accessibility/AccessibilityAudit.h"
#include "../Layout/FadeVisibilityTestGuard.h"
#include "../Layout/MainPopoverKeys.h"
#include "../Settings/AccountTestFixture.h"
#include "AI/AccountService.h"
#include "AI/AccountUsage.h"
#include "AI/UpgradeUrl.h"
#include "AIChatComponent/AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/AIChatComponent.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "UI/Assistant/AIChatComponent/SongPlanCard.h"
#include "UI/Assistant/AIChatComponent/UsageCard.h"
#include "UI/Assistant/AIChatComponent/UsageWidget.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Settings/AccountSettingsTab.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

using account_test::FakeAccountServer;
using account_test::makeSignedInService;
using account_test::realClick;
using synth::UsageSummary;
using synth::UsageWidget;

namespace {

UsageSummary known(int used, int limit, bool pro = false, const juce::String& periodStart = "2026-12-01") {
    auto summary = UsageSummary::of(true, used, limit);
    summary.pro = pro;
    summary.periodStartIso = periodStart;
    return summary;
}

// A widget in a bar-sized parent, laid out; `summary` shown and landed.
struct WidgetRig {
    explicit WidgetRig(const UsageSummary& summary) {
        parent.addAndMakeVisible(widget);
        parent.setSize(300, 38);
        widget.setSummary(summary);
        widget.completeAnimationsForTest();
        widget.setBounds(0, 7, widget.preferredWidth(), UsageWidget::kHeight);
    }
    juce::Component parent;
    UsageWidget widget;
};

// A key delivered to the button's own keyPressed (Button narrows it to protected).
bool pressKey(juce::Button& button, const juce::KeyPress& key) {
    juce::Component& asComponent = button;
    return asComponent.keyPressed(key);
}

bool hasDash(const juce::String& text) { return text.containsChar(0x2014) || text.containsChar(0x2013); }

} // namespace

// ---- the model
// -------------------------------------------------------------------------------------------------------

TEST(UsageSummaryTest, TheWordsAreTheAgreedOnes) {
    const auto usage = known(7, 30);
    EXPECT_EQ(usage.tooltip(), juce::String("7 of 30 uses used this month, 23 left"));
    EXPECT_EQ(usage.headline(), juce::String("23 of 30 uses left"));
    EXPECT_EQ(usage.detail(), juce::String("7 used so far. Free plan, refills on 1 Jan 2027."));
    EXPECT_EQ(UsageSummary::costNote(),
              juce::String("A song uses about 7, a reply uses 1. A request that fails uses nothing."));
    EXPECT_EQ(UsageSummary::getProText(), juce::String("Get Pro: 500 a month"));
    EXPECT_EQ(UsageSummary::signedOutSummary().tooltip(),
              juce::String("You are signed out. Sign in to use Synthy; a free account has 30 uses a month."));
    EXPECT_EQ(known(88, 500, true).detail(), juce::String("88 used so far. Pro plan, refills on 1 Jan 2027."));
}

TEST(UsageSummaryTest, NoUserVisibleTextHasADash) {
    for (const auto& usage : {known(7, 30), known(30, 30), known(500, 500, true), UsageSummary::signedOutSummary()})
        for (const auto& text : {usage.tooltip(), usage.headline(), usage.detail(), usage.sentence()})
            EXPECT_FALSE(hasDash(text)) << text;
    EXPECT_FALSE(hasDash(UsageSummary::costNote()));
    EXPECT_FALSE(hasDash(UsageSummary::getProText()));
}

TEST(UsageSummaryTest, TheRefillDateIsTheFirstOfTheMonthAfterTheServersPeriodStart) {
    EXPECT_EQ(known(1, 30, false, "2026-11-01").refillDate(), juce::String("1 Dec 2026"));
    EXPECT_EQ(known(1, 30, false, "2026-12-01").refillDate(), juce::String("1 Jan 2027"));
    EXPECT_EQ(known(1, 30, false, "2026-01-01").refillDate(), juce::String("1 Feb 2026"));
    EXPECT_TRUE(known(1, 30, false, "").refillDate().isEmpty()) << "no period from the server: no date made up";
    EXPECT_TRUE(known(1, 30, false, "soon").refillDate().isEmpty());
    EXPECT_EQ(known(1, 30, false, "").detail(), juce::String("1 used so far. Free plan."));
}

TEST(UsageSummaryTest, AtTheLimitMeansEveryUseIsSpentOnEitherPlan) {
    EXPECT_FALSE(known(29, 30).atLimit());
    EXPECT_TRUE(known(30, 30).atLimit());
    EXPECT_TRUE(known(500, 500, true).atLimit());
    EXPECT_TRUE(known(31, 30).atLimit()) << "an over-count is still the limit";
    EXPECT_FALSE(UsageSummary::signedOutSummary().atLimit());
    EXPECT_FALSE(UsageSummary().atLimit());
    EXPECT_FLOAT_EQ(known(30, 30).usedFraction(), 1.0f);
    EXPECT_NEAR(known(7, 30).usedFraction(), 7.0f / 30.0f, 1e-6f);
}

TEST(UsageSummaryTest, EachAccountStateGivesItsOwnReading) {
    synth::AccountSnapshot snapshot;
    EXPECT_TRUE(synth::usageSummaryOf(snapshot).signedOut);
    snapshot.state = synth::AccountState::SigningIn;
    EXPECT_TRUE(synth::usageSummaryOf(snapshot).signedOut) << "the pill stays while a sign-in runs";
    snapshot.state = synth::AccountState::SignedIn;
    const auto unknown = synth::usageSummaryOf(snapshot);
    EXPECT_FALSE(unknown.signedOut);
    EXPECT_FALSE(unknown.known) << "signed in, entitlement not fetched: nothing to say yet";
    snapshot.entitlementKnown = true;
    snapshot.plan = "pro";
    snapshot.requestsUsed = 12;
    snapshot.monthlyRequestLimit = 500;
    snapshot.usagePeriodStartIso = "2026-11-01";
    const auto usage = synth::usageSummaryOf(snapshot);
    EXPECT_TRUE(usage.known);
    EXPECT_TRUE(usage.pro);
    EXPECT_EQ(usage.left, 488);
    EXPECT_EQ(usage.refillDate(), juce::String("1 Dec 2026"));
}

// ---- the widget's states
// ---------------------------------------------------------------------------------------------

TEST(UsageWidgetTest, SignedOutIsASignInPillWithItsOwnTooltip) {
    WidgetRig rig(UsageSummary::signedOutSummary());
    auto& w = rig.widget;
    EXPECT_TRUE(w.isVisible());
    EXPECT_FLOAT_EQ(w.pillAmount(), 1.0f);
    EXPECT_FLOAT_EQ(w.pieAmount(), 0.0f);
    EXPECT_EQ(w.getTooltip(), UsageSummary::signedOutSummary().tooltip());
    EXPECT_EQ(w.getTitle(), juce::String("Sign in"));
    EXPECT_GT(w.preferredWidth(), UsageWidget::kPieWidth);
    EXPECT_TRUE(w.getWantsKeyboardFocus());
}

TEST(UsageWidgetTest, SignedInIsAPieWhoseFilledPartIsWhatIsUsed) {
    WidgetRig rig(known(7, 30));
    auto& w = rig.widget;
    EXPECT_FLOAT_EQ(w.pieAmount(), 1.0f);
    EXPECT_FLOAT_EQ(w.pillAmount(), 0.0f);
    EXPECT_NEAR(w.sliceAmount(), 7.0f / 30.0f, 1e-5f);
    EXPECT_EQ(w.getTooltip(), juce::String("7 of 30 uses used this month, 23 left"));
    EXPECT_EQ(w.getTitle(), juce::String("Usage: 7 of 30 uses used this month, 23 left"));
    EXPECT_EQ(w.preferredWidth(), UsageWidget::kPieWidth);
    EXPECT_EQ(w.pieColour().getARGB(), synth::theme::themeOf(w).colors.accent.getARGB());
}

TEST(UsageWidgetTest, AtTheLimitThePieIsFullAndTheThemesStopRedOnFreeAndOnPro) {
    for (const auto& usage : {known(30, 30), known(500, 500, true)}) {
        WidgetRig rig(usage);
        auto& w = rig.widget;
        EXPECT_EQ(w.pieColour().getARGB(), synth::theme::themeOf(w).colors.error.getARGB()) << usage.limit;
        // What is painted: the middle of the disc and a point near its rim are both the stop colour (a full pie).
        juce::Image image(juce::Image::ARGB, w.getWidth(), w.getHeight(), true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            w.paintEntireComponent(g, false);
        }
        const auto error = synth::theme::themeOf(w).colors.error;
        const auto centre = w.getLocalBounds().getCentre();
        for (const auto offset : {juce::Point<int>(0, 0), juce::Point<int>(-6, 0), juce::Point<int>(6, 0),
                                  juce::Point<int>(0, -6), juce::Point<int>(0, 6)})
            EXPECT_EQ(image.getPixelAt(centre.x + offset.x, centre.y + offset.y).withAlpha(1.0f).getARGB(),
                      error.getARGB())
                << usage.limit << " at " << offset.x << "," << offset.y;
    }
    WidgetRig almost(known(29, 30));
    EXPECT_EQ(almost.widget.pieColour().getARGB(), synth::theme::themeOf(almost.widget).colors.accent.getARGB())
        << "one use left is still the accent";
}

TEST(UsageWidgetTest, NothingShowsForASignedInAccountWhoseUsageIsNotKnownYet) {
    WidgetRig rig(UsageSummary::of(false, 0, 0));
    EXPECT_FALSE(rig.widget.isVisible());
    rig.widget.setSummary(known(7, 30));
    EXPECT_TRUE(rig.widget.isVisible());
    rig.widget.setSummary(UsageSummary::of(false, 0, 0));
    rig.widget.completeAnimationsForTest();
    EXPECT_FALSE(rig.widget.isVisible());
}

// ---- motion
// ----------------------------------------------------------------------------------------------------------

TEST(UsageWidgetTest, ThePillCrossFadesIntoThePieAndTheSliceEases) {
    FadeAnimateGuard guard;
    WidgetRig rig(UsageSummary::signedOutSummary());
    auto& w = rig.widget;
    const int pillWidth = w.preferredWidth();
    w.setSummary(known(15, 30));
    EXPECT_FLOAT_EQ(w.pillAmount(), 1.0f) << "frame 0 is still the pill";
    w.stepAnimationsForTest(100.0);
    EXPECT_GT(w.pillAmount(), 0.0f);
    EXPECT_LT(w.pillAmount(), 1.0f);
    EXPECT_GT(w.pieAmount(), 0.0f);
    EXPECT_LT(w.pieAmount(), 1.0f);
    EXPECT_GT(w.sliceAmount(), 0.0f) << "the slice grows while the pie fades in";
    EXPECT_LT(w.sliceAmount(), 0.5f);
    EXPECT_GT(w.preferredWidth(), UsageWidget::kPieWidth) << "the width follows the cross-fade";
    EXPECT_LT(w.preferredWidth(), pillWidth);
    w.stepAnimationsForTest(260.0);
    EXPECT_FLOAT_EQ(w.pillAmount(), 0.0f);
    EXPECT_FLOAT_EQ(w.pieAmount(), 1.0f);
    EXPECT_FLOAT_EQ(w.sliceAmount(), 0.5f);
    EXPECT_EQ(w.preferredWidth(), UsageWidget::kPieWidth);

    // The slice eases to its next size rather than jumping.
    w.setSummary(known(30, 30));
    w.stepAnimationsForTest(100.0);
    EXPECT_GT(w.sliceAmount(), 0.5f);
    EXPECT_LT(w.sliceAmount(), 1.0f);
    w.stepAnimationsForTest(260.0);
    EXPECT_FLOAT_EQ(w.sliceAmount(), 1.0f);
}

TEST(UsageWidgetTest, ReducedMotionIsAShortFadeAndOffLandsAtOnce) {
    {
        FadeAnimateGuard guard(synth::ui::AnimationMode::reduced);
        WidgetRig rig(UsageSummary::signedOutSummary());
        rig.widget.setSummary(known(15, 30));
        rig.widget.stepAnimationsForTest(40.0);
        EXPECT_GT(rig.widget.pillAmount(), 0.0f);
        EXPECT_LT(rig.widget.pillAmount(), 1.0f) << "mid-fade at 40 ms of the 80 ms";
        rig.widget.stepAnimationsForTest(100.0); // a step is the time since the first frame
        EXPECT_FLOAT_EQ(rig.widget.pieAmount(), 1.0f) << "done inside 80 ms, not 200";
    }
    {
        FadeAnimateGuard guard(synth::ui::AnimationMode::off);
        WidgetRig rig(UsageSummary::signedOutSummary());
        rig.widget.setSummary(known(15, 30));
        EXPECT_FLOAT_EQ(rig.widget.pieAmount(), 1.0f) << "no time at all";
        EXPECT_FLOAT_EQ(rig.widget.pillAmount(), 0.0f);
        EXPECT_FLOAT_EQ(rig.widget.sliceAmount(), 0.5f);
    }
}

// ---- the title bar slot
// ----------------------------------------------------------------------------------------------

TEST(UsageWidgetTest, SitsAtTheRightEndOfTheSlotBesideNewChatInPillAndPieAtEveryWidth) {
    for (const int width : {300, 420, 700}) {
        for (const auto& summary : {UsageSummary::signedOutSummary(), known(7, 30)}) {
            synth::AIChatTitleBar bar;
            bar.setSize(width, synth::AIChatTitleBar::kHeight);
            bar.usageWidget().setSummary(summary);
            bar.usageWidget().completeAnimationsForTest();
            auto& w = bar.usageWidget();
            ASSERT_TRUE(w.isVisible());
            EXPECT_TRUE(bar.usageSlotBounds().contains(w.getBounds())) << width;
            EXPECT_LE(w.getRight(), bar.newChatButton().getX()) << width;
            EXPECT_EQ(w.getBounds().getCentreY(), bar.getHeight() / 2);
            EXPECT_GE(w.getX(), bar.usageSlotBounds().getX()) << "never drawn over the name";
        }
    }
}

// ---- what is painted: the pill's text and the pie's ring
// ----------------------------------------------------------------------------------

namespace {

juce::Image paintWidget(UsageWidget& w) {
    juce::Image image(juce::Image::ARGB, w.getWidth(), w.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    w.paintEntireComponent(g, false);
    return image;
}

} // namespace

namespace {

// The columns the pill's text covers (pixels near the primary text colour, middle rows), as {first, last}.
std::pair<int, int> inkSpan(const juce::Image& image, juce::Colour text) {
    int first = 1 << 20, last = -1;
    const int midY = image.getHeight() / 2;
    for (int x = 0; x < image.getWidth(); ++x)
        for (int y = midY - 6; y <= midY + 6; ++y) {
            const auto c = image.getPixelAt(x, y);
            if (c.getAlpha() > 200 && std::abs((int)c.getRed() - (int)text.getRed()) < 30 &&
                std::abs((int)c.getGreen() - (int)text.getGreen()) < 30 &&
                std::abs((int)c.getBlue() - (int)text.getBlue()) < 30) {
                first = juce::jmin(first, x);
                last = juce::jmax(last, x);
            }
        }
    return {first, last};
}

juce::Image paintPillAt(int width) {
    juce::Component parent;
    UsageWidget widget;
    parent.addAndMakeVisible(widget);
    parent.setSize(400, 38);
    widget.setSummary(UsageSummary::signedOutSummary());
    widget.completeAnimationsForTest();
    widget.setBounds(0, 7, width, UsageWidget::kHeight);
    return paintWidget(widget);
}

} // namespace

// Regression test for AGE389: "Sign in" lost its last letter when the pill was a few pixels narrower than its text.
TEST(UsageWidgetPaintTest, TheSignInPillShowsEveryLetterAtEveryWidthItIsGiven) {
    synth::theme::AppLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    UsageWidget probe;
    probe.setSummary(UsageSummary::signedOutSummary());
    probe.completeAnimationsForTest();
    const auto text = synth::theme::themeOf(probe).colors.textPrimary;
    const auto whole = inkSpan(paintPillAt(probe.preferredWidth() + 30), text);
    ASSERT_GT(whole.second, whole.first);
    for (int width = probe.minimumWidth(); width <= probe.preferredWidth() + 4; ++width) {
        const auto span = inkSpan(paintPillAt(width), text);
        EXPECT_NEAR(span.second - span.first, whole.second - whole.first, 1) << "pill " << width << " wide";
        EXPECT_LT(span.second, width) << "inside the pill";
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

TEST(UsageWidgetPaintTest, InTheTitleBarThePillIsWholeOrAbsentAtEveryBarWidth) {
    synth::theme::AppLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const auto text = look.getTheme().colors.textPrimary;
    UsageWidget probe;
    probe.setSummary(UsageSummary::signedOutSummary());
    probe.completeAnimationsForTest();
    const auto whole = inkSpan(paintPillAt(probe.preferredWidth() + 30), text);
    for (int barWidth = 120; barWidth <= 460; barWidth += 3) {
        synth::AIChatTitleBar bar;
        bar.setSize(barWidth, synth::AIChatTitleBar::kHeight);
        bar.usageWidget().setSummary(UsageSummary::signedOutSummary());
        bar.usageWidget().completeAnimationsForTest();
        auto& w = bar.usageWidget();
        if (w.getWidth() == 0)
            continue; // no room: none of it is allowed
        EXPECT_GE(w.getWidth(), w.minimumWidth()) << "bar " << barWidth;
        const auto span = inkSpan(paintWidget(w), text);
        EXPECT_NEAR(span.second - span.first, whole.second - whole.first, 1) << "bar " << barWidth;
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

TEST(UsageWidgetPaintTest, ThePillAtTheDefaultPanelWidthIsItsFullWidth) {
    synth::AIChatTitleBar bar;
    bar.setSize(300, synth::AIChatTitleBar::kHeight);
    bar.usageWidget().setSummary(UsageSummary::signedOutSummary());
    bar.usageWidget().completeAnimationsForTest();
    EXPECT_EQ(bar.usageWidget().getWidth(), bar.usageWidget().preferredWidth());
}

namespace {

// The extent (left, right, top, bottom) of the ring: the pixels that are the accent.
struct RingExtent {
    int left = 1 << 20, right = -1, top = 1 << 20, bottom = -1;
};

RingExtent ringExtent(const juce::Image& image, juce::Colour accent) {
    RingExtent e;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x) {
            const auto c = image.getPixelAt(x, y);
            if (c.getAlpha() > 200 && std::abs((int)c.getRed() - (int)accent.getRed()) < 24 &&
                std::abs((int)c.getGreen() - (int)accent.getGreen()) < 24 &&
                std::abs((int)c.getBlue() - (int)accent.getBlue()) < 24) {
                e.left = juce::jmin(e.left, x);
                e.right = juce::jmax(e.right, x);
                e.top = juce::jmin(e.top, y);
                e.bottom = juce::jmax(e.bottom, y);
            }
        }
    return e;
}

} // namespace

// Regression test for AGE390: the pie's focus ring was a 28 x 24 stadium.
TEST(UsageWidgetPaintTest, ThePiesFocusRingIsACircleNotAStadium) {
    synth::theme::AppLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    synth::ui::setFocusRingsShownForTest(true);
    WidgetRig rig(known(7, 30));
    auto& w = rig.widget;
    ASSERT_EQ(w.getWidth(), UsageWidget::kPieWidth) << "the touch area stays 28 wide";
    const auto accent = synth::theme::themeOf(w).colors.accent;
    // Mask the pie (accent slice) out: draw a pie at 0 used so only the ring is accent.
    rig.widget.setSummary(known(0, 30));
    rig.widget.completeAnimationsForTest();
    const auto image = paintWidget(w);
    const auto e = ringExtent(image, accent);
    synth::ui::setFocusRingsShownForTest(false);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    ASSERT_GE(e.right, 0) << "no ring painted";
    const int width = e.right - e.left + 1;
    const int height = e.bottom - e.top + 1;
    EXPECT_EQ(width, height) << "a circle is as wide as it is tall";
    EXPECT_EQ(e.left, w.getWidth() - 1 - e.right) << "centred left to right";
    EXPECT_EQ(e.top, w.getHeight() - 1 - e.bottom) << "centred top to bottom";
}

// Regression test for AGE390: the pie's hover wash was a 28 x 22 stadium.
TEST(UsageWidgetPaintTest, TheHoverWashOnThePieIsACircle) {
    WidgetRig rig(known(0, 30));
    auto& w = rig.widget;
    juce::Image image(juce::Image::ARGB, w.getWidth(), w.getHeight(), true, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        w.paintButton(g, true, false);
    }
    // The wash reaches the left edge of a 28 x 22 stadium at mid height; a 22 px circle leaves 3 px bare there.
    const int midY = w.getHeight() / 2;
    EXPECT_EQ(image.getPixelAt(1, midY).getAlpha(), 0) << "the wash is not wider than the widget is tall";
    EXPECT_GT(image.getPixelAt(w.getWidth() / 2, 2).getAlpha(), 0) << "but it does reach the top of the circle";
}

TEST(UsageWidgetPaintTest, ThePillsFocusRingStillFollowsThePillsOutline) {
    synth::theme::AppLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    synth::ui::setFocusRingsShownForTest(true);
    WidgetRig rig(UsageSummary::signedOutSummary());
    auto& w = rig.widget;
    const auto accent = synth::theme::themeOf(w).colors.accent;
    const auto image = paintWidget(w);
    const auto e = ringExtent(image, accent);
    synth::ui::setFocusRingsShownForTest(false);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    ASSERT_GE(e.right, 0);
    EXPECT_EQ(e.left, 0);
    EXPECT_EQ(e.right, w.getWidth() - 1) << "the ring still spans the whole pill";
    EXPECT_GT(e.right - e.left, e.bottom - e.top);
}

// ---- keys and the real mouse path
// ------------------------------------------------------------------------------------

TEST(UsageWidgetTest, ReturnPressesItAndSpaceStaysTheTransports) {
    WidgetRig rig(known(7, 30));
    int presses = 0;
    rig.widget.onClick = [&] { ++presses; };
    EXPECT_TRUE(pressKey(rig.widget, juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(synth::test::waitUntil([&] { return presses == 1; }, 2000, 5)) << "Return clicks it";
    EXPECT_FALSE(pressKey(rig.widget, juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys(), ' ')))
        << "a bare Space is left to the transport, as for the History button beside it";
    synth::test::waitUntil([&] { return presses > 1; }, 100, 5);
    EXPECT_EQ(presses, 1);
}

TEST(UsageWidgetTest, ARealClickPressesIt) {
    WidgetRig rig(known(7, 30));
    int presses = 0;
    rig.widget.onClick = [&] { ++presses; };
    EXPECT_TRUE(realClick(rig.widget));
    EXPECT_EQ(presses, 1);
}

TEST(UsageWidgetTest, HasANameATooltipAndTakesFocusInEveryState) {
    for (const auto& summary : {UsageSummary::signedOutSummary(), known(7, 30), known(30, 30)}) {
        WidgetRig rig(summary);
        EXPECT_FALSE(rig.widget.getTitle().isEmpty());
        EXPECT_FALSE(rig.widget.getTooltip().isEmpty());
        EXPECT_TRUE(rig.widget.getWantsKeyboardFocus());
        for (const auto& gap : synth::test::auditAccessibility(rig.widget))
            ADD_FAILURE() << "accessibility gap " << gap.path;
    }
}

// ---- the details card
// ------------------------------------------------------------------------------------------------

TEST(UsageCardTest, SaysTheAgreedWordsAndOffersGetProOnFreeOnly) {
    int proPresses = 0;
    synth::UsageCard free(known(7, 30), [&] { ++proPresses; });
    EXPECT_EQ(free.headlineText(), juce::String("23 of 30 uses left"));
    EXPECT_EQ(free.detailText(), juce::String("7 used so far. Free plan, refills on 1 Jan 2027."));
    EXPECT_EQ(free.noteText(), UsageSummary::costNote());
    ASSERT_NE(free.getProLink(), nullptr);
    EXPECT_EQ(free.getProLink()->getButtonText(), juce::String("Get Pro: 500 a month"));
    EXPECT_TRUE(free.growsFromOpener());
    // Get Pro is the card's one Primary action, a filled accent pill across the card's width.
    EXPECT_EQ(free.getProLink()->getRole(), synth::ui::TextLinkRole::Primary);
    EXPECT_EQ(free.getProLink()->getHeight(), synth::ui::kTextLinkPrimaryHeight);
    EXPECT_EQ(free.getProLink()->getWidth(), free.getWidth() - 2 * (free.getProLink()->getX()));
    EXPECT_TRUE(realClick(*free.getProLink()));
    EXPECT_EQ(proPresses, 1);
    for (const auto& gap : synth::test::auditAccessibility(free))
        ADD_FAILURE() << "accessibility gap " << gap.path;

    synth::UsageCard pro(known(88, 500, true), {});
    EXPECT_EQ(pro.headlineText(), juce::String("412 of 500 uses left"));
    EXPECT_EQ(pro.detailText(), juce::String("88 used so far. Pro plan, refills on 1 Jan 2027."));
    EXPECT_EQ(pro.getProLink(), nullptr) << "Pro has nothing to upgrade to";
}

// ---- in the panel
// ----------------------------------------------------------------------------------------------------

namespace {

constexpr const char* kPlanReply =
    R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"A rolling break.",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"pad and filtered drums"},
                {"name":"Drop","bars":32,"energy":5,"chords":"Am F","description":"full break"},
                {"name":"Break","bars":16,"energy":2,"chords":"Am","description":"pad and a slow lead"}],
    "tracks":[{"name":"Drum kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Intro"]},
              {"name":"Reese bass","role":"bass","instrument":"Oscillator","sound":"y","sections":["Drop"]}],
    "lanes":[{"track":"Drum kit","what":"filter"}]},
    "price":{"units":5,"estimatedUsd":0.02},
    "steps":[{"id":"track:Drum kit","kind":"track","label":"Drum kit sound"},{"id":"pattern:Drum kit","kind":"pattern","label":"Writing the drum break"},
             {"id":"sections","kind":"sections","label":"Laying out 3 sections"}],"token":"tok"})";

std::unique_ptr<synth::AccountService> signedOutService(FakeAccountServer& server) {
    return std::make_unique<synth::AccountService>("http://mock-host:8787", server.performer(),
                                                   std::make_unique<synth::InMemoryTokenStore>());
}

// A chat panel on a real AccountService (declared before it, so the panel goes first), its provider a mock.
struct PanelRig {
    explicit PanelRig(synth::AccountService* account) {
        service.setProvider(std::make_unique<MockChatProvider>());
        juce::PropertiesFile::Options options;
        options.applicationName = "Test";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        chat = std::make_unique<synth::AIChatComponent>(service, props);
        historyDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("usage-widget-" + juce::Uuid().toString());
        chat->setLocalHistoryDirectoryForTesting(historyDir);
        chat->setSize(600, 600);
        if (account != nullptr)
            chat->setAccountService(account);
    }
    ~PanelRig() {
        chat.reset();
        historyDir.deleteRecursively();
    }
    UsageWidget& widget() { return chat->getTitleBar().usageWidget(); }
    void send(const juce::String& text) {
        for (auto* child : chat->getChildren())
            if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
                editor->setText(text);
        chat->triggerSend();
    }

    juce::File historyDir;
    AudioEngine engine;
    synth::AIIntegrationService service{engine.getGraph()};
    juce::ApplicationProperties props;
    std::unique_ptr<synth::AIChatComponent> chat;
};

} // namespace

TEST_F(AIChatComponentTest, SignedOutTheSignInPillShowsInEveryPanelState) {
    FakeAccountServer server;
    auto account = signedOutService(server);
    PanelRig rig(account.get());
    const auto expectPill = [&](const char* state) {
        EXPECT_TRUE(rig.widget().isVisible()) << state;
        EXPECT_TRUE(rig.widget().summary().signedOut) << state;
        EXPECT_GT(rig.widget().pillAmount(), 0.99f) << state;
        EXPECT_EQ(rig.widget().getTooltip(), UsageSummary::signedOutSummary().tooltip()) << state;
        EXPECT_TRUE(rig.chat->getTitleBar().usageSlotBounds().contains(rig.widget().getBounds())) << state;
    };
    expectPill("empty chat");
    rig.send("hello there");
    expectPill("a message sent");
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kPlanReply, "plan", 30, 0, {}));
    expectPill("a plan card");
    rig.chat->getTitleBar().newChatButton().onClick();
    expectPill("a new chat");
}

TEST_F(AIChatComponentTest, SignedInThePieTooltipAndCardComeFromTheServersNumbers) {
    FakeAccountServer server;
    server.plan = "free";
    server.requestsUsed = 7;
    server.monthlyLimit = 30;
    auto account = makeSignedInService(server);
    PanelRig rig(account.get());
    auto& w = rig.widget();
    EXPECT_TRUE(w.isVisible());
    EXPECT_EQ(w.getTooltip(), juce::String("7 of 30 uses used this month, 23 left"));
    EXPECT_FLOAT_EQ(w.pieAmount(), 1.0f);

    main_popover::Capture capture(*rig.chat);
    EXPECT_TRUE(realClick(w));
    ASSERT_TRUE(synth::test::waitUntil([&] { return capture.opens == 1; }, 2000, 5));
    auto* card = dynamic_cast<synth::UsageCard*>(capture.content());
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->headlineText(), juce::String("23 of 30 uses left"));
    EXPECT_EQ(card->detailText(), juce::String("7 used so far. Free plan, refills on 1 Jan 2027."));
    EXPECT_EQ(capture.lastArea, w.getScreenBounds()) << "the card points at the widget and grows out of it";
    EXPECT_NE(card->getProLink(), nullptr);
}

TEST_F(AIChatComponentTest, ReturnOpensTheCardAndReturnAgainClosesItAndGetProOpensTheUpgradePage) {
    FakeAccountServer server;
    server.plan = "free";
    server.requestsUsed = 7;
    server.monthlyLimit = 30;
    auto account = makeSignedInService(server);
    PanelRig rig(account.get());
    juce::URL opened;
    rig.chat->setUrlOpenerForTesting([&](const juce::URL& url) { opened = url; });
    main_popover::Capture capture(*rig.chat);
    auto& w = rig.widget();
    EXPECT_TRUE(pressKey(w, juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_TRUE(synth::test::waitUntil([&] { return capture.opens == 1; }, 2000, 5));
    EXPECT_FALSE(capture.closing());
    EXPECT_TRUE(pressKey(w, juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(synth::test::waitUntil([&] { return capture.closing(); }, 2000, 5)) << "a second Return closes it";
    capture.closeNow();

    EXPECT_TRUE(pressKey(w, juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_TRUE(synth::test::waitUntil([&] { return capture.opens == 2; }, 2000, 5));
    auto* card = dynamic_cast<synth::UsageCard*>(capture.content());
    ASSERT_NE(card, nullptr);
    ASSERT_NE(card->getProLink(), nullptr);
    EXPECT_TRUE(realClick(*card->getProLink()));
    EXPECT_EQ(opened.toString(true), synth::buildUpgradeUrl(account->getSnapshot().email).toString(true));
}

TEST_F(AIChatComponentTest, TheWidgetFollowsTheServersCountAfterEveryReply) {
    FakeAccountServer server;
    server.plan = "free";
    server.requestsUsed = 7;
    server.monthlyLimit = 30;
    auto account = makeSignedInService(server);
    PanelRig rig(account.get());
    ASSERT_EQ(rig.widget().getTooltip(), juce::String("7 of 30 uses used this month, 23 left"));
    server.requestsUsed = 8; // the server counted the reply
    rig.send("hello");
    EXPECT_TRUE(synth::test::waitUntil(
        [&] { return rig.widget().getTooltip() == juce::String("8 of 30 uses used this month, 22 left"); }, 8000, 10))
        << rig.widget().getTooltip();
    rig.widget().completeAnimationsForTest();
    EXPECT_NEAR(rig.widget().sliceAmount(), 8.0f / 30.0f, 1e-5f);
}

// Bug kind same-number-two-sources: every surface that shows the usage count reads the one model (UsageSummary), so one
// account snapshot gives the same number and words in the title bar's widget, its card and the Account tab, and no
// other surface of the panel (the plan card, the pane bottom) shows a count at all.
TEST_F(AIChatComponentTest, EveryUsageSurfaceReadsTheSameModel) {
    FakeAccountServer server;
    server.plan = "free";
    server.requestsUsed = 7;
    server.monthlyLimit = 25;
    auto account = makeSignedInService(server);
    const auto snapshot = account->getSnapshot();
    const auto usage = synth::usageSummaryOf(snapshot);
    ASSERT_TRUE(usage.known);
    EXPECT_EQ(usage.tooltip(), juce::String("7 of 25 uses used this month, 18 left"));

    PanelRig rig(account.get());
    EXPECT_TRUE(rig.widget().summary() == usage);
    EXPECT_EQ(rig.widget().getTooltip(), usage.tooltip());
    EXPECT_EQ(synth::UsageCard(usage, {}).headlineText(), usage.headline());
    EXPECT_EQ(synth::UsageCard(usage, {}).detailText(), usage.detail());
    AccountSettingsTab tab(account.get());
    tab.setSize(520, 400);
    EXPECT_TRUE(tab.getPlanTextForTest().endsWith(usage.sentence())) << tab.getPlanTextForTest().toStdString();
    EXPECT_TRUE(synth::planUsageText(snapshot).endsWith(usage.sentence()));

    // Nothing else in the panel says a count: not the labels and buttons, not their tooltips, not the plan card.
    rig.send("hello");
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kPlanReply, "plan", 30, 0, {}));
    ASSERT_GT(rig.chat->getMessageCountForTesting(), 0u);
    EXPECT_NE(rig.chat->getSongCardForTesting(rig.chat->getMessageCountForTesting() - 1), nullptr)
        << "the plan card is in the tree the walk covers";
    const auto mentionsCount = [](const juce::String& text) {
        return text.contains("left this month") || text.contains("uses left") || text.contains("of 25") ||
               text.contains("18 left") || text.contains("7 used");
    };
    int seen = 0;
    std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
        if (&c == &rig.widget())
            return; // the one surface
        ++seen;
        juce::StringArray texts;
        if (auto* label = dynamic_cast<juce::Label*>(&c))
            texts.add(label->getText());
        if (auto* button = dynamic_cast<juce::Button*>(&c))
            texts.add(button->getButtonText());
        if (auto* tip = dynamic_cast<juce::TooltipClient*>(&c))
            texts.add(tip->getTooltip());
        texts.add(c.getTitle());
        for (const auto& text : texts)
            EXPECT_FALSE(mentionsCount(text)) << "'" << text << "' on " << c.getComponentID();
        for (auto* child : c.getChildren())
            walk(*child);
    };
    walk(*rig.chat);
    EXPECT_GT(seen, 20) << "the walk reached the panel's controls";

    synth::AccountSnapshot signedOut;
    EXPECT_FALSE(synth::usageSummaryOf(signedOut).known) << "signed out: no number anywhere";
    EXPECT_TRUE(synth::planUsageText(signedOut).isEmpty());
}

// ---- isProPlan (next to AccountSnapshot, Source/AI/AccountService.h)
// ---------------------------------------------------

TEST(IsProPlanTest, TrueForProInAnyCaseAndFalseForFreeOrEmpty) {
    synth::AccountSnapshot snapshot;
    snapshot.entitlementKnown = true;
    for (const auto* plan : {"pro", "PrO"}) {
        snapshot.plan = plan;
        EXPECT_TRUE(synth::isProPlan(snapshot)) << plan;
    }
    for (const auto* plan : {"free", ""}) {
        snapshot.plan = plan;
        EXPECT_FALSE(synth::isProPlan(snapshot)) << plan;
    }
    synth::AccountSnapshot unfetched; // default: entitlementKnown = false, plan = ""
    EXPECT_FALSE(unfetched.entitlementKnown);
    EXPECT_FALSE(synth::isProPlan(unfetched));
}
