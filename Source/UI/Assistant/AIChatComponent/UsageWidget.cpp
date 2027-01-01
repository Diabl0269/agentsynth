#include "UI/Assistant/AIChatComponent/UsageWidget.h"
#include "UI/Assistant/AIChatComponent/SpinnerDot.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include <cmath>

namespace synth {

namespace {

constexpr float kTextHeight = 11.5f;
constexpr int kPillPadX = 8;
constexpr float kRingDiameter = 11.0f; // the pill's dashed empty ring
constexpr int kRingTextGap = 6;
constexpr float kReducedMs = 80.0f;  // a plain fade under Reduce Motion, as the shared fades do
constexpr float kPillMinPadX = 4.0f; // the side padding a narrow slot may squeeze the pill to before the ring goes
const char* const kPillText = "Sign in";

using ui::lerp;

juce::Font pillFont() { return synth::theme::AppLookAndFeel::uiSemiBoldFont(kTextHeight); }

// The width "Sign in" is drawn at, as the glyphs lay out (not the whole-pixel width the layout rounds up).
float pillTextWidth() {
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(pillFont(), kPillText, 0.0f, 0.0f);
    return glyphs.getBoundingBox(0, -1, true).getRight();
}

// Where the pill's parts sit when the pill is `width` wide. At its own width or more: the full padding, the ring, the
// text left of the right padding. Narrower (a slot that cannot give the pill its width): the padding squeezes, then
// the ring goes, so the text is never cut.
struct PillLayout {
    float padX = (float)kPillPadX;
    bool ring = true;
    float textLeft = 0.0f;
};

PillLayout pillLayoutFor(float width, float textWidth) {
    PillLayout layout;
    const float ringSpan = kRingDiameter + (float)kRingTextGap;
    if (2.0f * layout.padX + ringSpan + textWidth > width) {
        layout.padX = juce::jlimit(kPillMinPadX, (float)kPillPadX, (width - ringSpan - textWidth) * 0.5f);
        if (2.0f * layout.padX + ringSpan + textWidth > width) {
            layout.ring = false;
            layout.padX = juce::jlimit(0.0f, (float)kPillPadX, (width - textWidth) * 0.5f);
        }
    }
    layout.textLeft = layout.padX + (layout.ring ? ringSpan : 0.0f);
    return layout;
}

juce::Rectangle<float> lerpRect(juce::Rectangle<float> a, juce::Rectangle<float> b, float t) {
    return {lerp(a.getX(), b.getX(), t), lerp(a.getY(), b.getY(), t), lerp(a.getWidth(), b.getWidth(), t),
            lerp(a.getHeight(), b.getHeight(), t)};
}

} // namespace

UsageWidget::UsageWidget()
    : juce::Button("Usage") {
    setComponentID("aiUsageWidget");
    setWantsKeyboardFocus(true);
    setVisible(false); // nothing to say until the account is known
    // The account's email as readable state (docs/development/test-mode.md#test-account): never drawn.
    email_.setComponentID("accountStatus");
    email_.setAlpha(0.0f);
    email_.setAccessible(false);
    email_.setInterceptsMouseClicks(false, false);
    email_.setBounds(0, 0, 1, 1);
    addAndMakeVisible(email_);
    dot_ = std::make_unique<SpinnerDot>();
    dot_->setComponentID("accountSigningDot");
    dot_->setAccessible(false); // decorative: the widget's title says "Signing in..."
    dot_->setInterceptsMouseClicks(false, false);
    addChildComponent(*dot_);
    dotFade_ = std::make_unique<synth::ui::FadeVisibility>(std::vector<juce::Component*>{dot_.get()});
    dotFade_->onHidden = [this] { dot_->stopPulse(vblank_); };
    refreshAccessibleText();
}

UsageWidget::~UsageWidget() { dot_->stopPulse(vblank_); }

void UsageWidget::resized() {
    // The dot sits where the pill's dashed ring is drawn.
    const auto bounds = getLocalBounds().toFloat();
    const auto layout = pillLayoutFor(bounds.getWidth(), pillTextWidth());
    dot_->setBounds(juce::roundToInt(layout.padX + 1.5f), juce::roundToInt(bounds.getCentreY() - 4.0f), 8, 8);
}

void UsageWidget::updateBusyDot() {
    dotFade_->setShown(summary_.signingIn);
    if (summary_.signingIn)
        dot_->startPulse(vblank_);
    else if (!dotFade_->isFading())
        dot_->stopPulse(vblank_);
}

int UsageWidget::pillWidth() const {
    // One pixel over the text's laid-out width, so rounding can never leave the text a hair too wide for its pill.
    return kPillPadX * 2 + juce::roundToInt(kRingDiameter) + kRingTextGap +
           juce::jmax(juce::GlyphArrangement::getStringWidthInt(pillFont(), kPillText),
                      (int)std::ceil(pillTextWidth())) +
           1;
}

float UsageWidget::pillShare() const {
    const float total = pill_ + pie_;
    return total > 0.0f ? pill_ / total : (summary_.signedOut ? 1.0f : 0.0f);
}

int UsageWidget::preferredWidth() const {
    return juce::roundToInt(lerp((float)kPieWidth, (float)pillWidth(), pillShare()));
}

int UsageWidget::minimumWidth() const {
    // Narrowest a pill still draws "Sign in" whole: its text and a squeezed padding, no ring.
    const int narrowestPill = (int)std::ceil(pillTextWidth()) + 1 + 2 * (int)kPillMinPadX;
    return juce::roundToInt(lerp((float)kPieWidth, (float)narrowestPill, pillShare()));
}

juce::Colour UsageWidget::pieColour() const {
    const auto& colours = synth::theme::themeOf(*this).colors;
    return summary_.atLimit() ? colours.error : colours.accent;
}

void UsageWidget::refreshAccessibleText() {
    email_.setText(summary_.email, juce::dontSendNotification);
    if (summary_.signingIn) {
        setTitle("Signing in...");
        setHelpText(summary_.tooltip());
    } else if (summary_.signedOut) {
        setTitle("Sign in");
        setHelpText(summary_.tooltip());
    } else if (summary_.known || summary_.signedIn) {
        setTitle("Usage: " + summary_.tooltip());
        setHelpText(summary_.headline() + ". " + summary_.detail());
    } else {
        setTitle("Usage");
        setHelpText({});
    }
    setTooltip(summary_.tooltip());
}

void UsageWidget::setSummary(const UsageSummary& summary) {
    const bool first = !hasSummary_;
    if (hasSummary_ && summary == summary_)
        return;
    const bool sliceMoves = !hasSummary_ || summary.usedFraction() != summary_.usedFraction();
    summary_ = summary;
    hasSummary_ = true;
    refreshAccessibleText();
    updateBusyDot();

    const float pillTarget = summary_.signedOut ? 1.0f : 0.0f;
    // A signed-in account always has the pie: its card holds Sign out, even while the limit is unknown.
    const float pieTarget = summary_.known || summary_.signedIn ? 1.0f : 0.0f;
    // The slice grows from empty when the pie first appears; later changes ease from where it is.
    if (first || (pie_ <= 0.0f && summary_.known))
        slice_ = 0.0f;
    const float sliceTarget = summary_.usedFraction();
    if (summary_.known || summary_.signedIn || summary_.signedOut)
        setVisible(true);
    animateTo(pillTarget, pieTarget, sliceMoves ? sliceTarget : slice_);
}

void UsageWidget::animateTo(float pillTarget, float pieTarget, float sliceTarget) {
    const bool animate = synth::ui::FadeVisibility::canAnimateIn(this) && isVisible() && getWidth() > 0;
    const auto finishFade = [this, pillTarget, pieTarget] {
        pill_ = pillTarget;
        pie_ = pieTarget;
        if (pillTarget <= 0.0f && pieTarget <= 0.0f)
            setVisible(false);
        if (onLayoutChange)
            onLayoutChange();
        repaint();
    };
    if (!animate) {
        fadeDriver_.stop();
        sliceDriver_.stop();
        slice_ = sliceTarget;
        finishFade();
        return;
    }

    const double ms = synth::ui::motionMs((double)kMotionMs, (double)kReducedMs);
    if (pill_ != pillTarget || pie_ != pieTarget) {
        const float fromPill = pill_;
        const float fromPie = pie_;
        fadeDriver_.start(
            vblank_, ms, synth::ui::easeInOutCubic,
            [this, fromPill, fromPie, pillTarget, pieTarget](float t) {
                pill_ = lerp(fromPill, pillTarget, t);
                pie_ = lerp(fromPie, pieTarget, t);
                if (onLayoutChange)
                    onLayoutChange();
                repaint();
            },
            finishFade);
    }
    if (slice_ != sliceTarget) {
        const float fromSlice = slice_;
        sliceDriver_.start(
            vblank_, ms, synth::ui::easeOutCubic,
            [this, fromSlice, sliceTarget](float t) {
                slice_ = lerp(fromSlice, sliceTarget, t);
                repaint();
            },
            [this, sliceTarget] {
                slice_ = sliceTarget;
                repaint();
            });
    }
}

void UsageWidget::completeAnimationsForTest() {
    fadeDriver_.completeForTest();
    sliceDriver_.completeForTest();
}

void UsageWidget::stepAnimationsForTest(double ms) {
    fadeDriver_.stepForTest(ms);
    sliceDriver_.stepForTest(ms);
}

void UsageWidget::lookAndFeelChanged() {
    repaint();
    if (onLayoutChange)
        onLayoutChange(); // a new font changes the pill's width
}

void UsageWidget::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colours = theme.colors;
    const auto bounds = getLocalBounds().toFloat();
    const float hover = down ? 1.0f : (highlighted ? 0.7f : 0.0f);

    // The hover wash and the focus ring follow the pill's outline while the pill shows and a circle while the pie
    // shows, blended through the cross-fade by the same share preferredWidth uses.
    const float total = pill_ + pie_;
    const float pieShare = total > 0.0f ? pie_ / total : (summary_.signedOut ? 0.0f : 1.0f);
    const auto circleArea = bounds.withSizeKeepingCentre((float)kHeight, (float)kHeight);
    const auto ringRect = lerpRect(bounds, circleArea, pieShare);
    const auto washRect = lerpRect(bounds.withSizeKeepingCentre(bounds.getWidth(), (float)kHeight - 2.0f),
                                   circleArea.reduced(1.0f), pieShare);

    if (pill_ > 0.0f) {
        g.saveState();
        g.beginTransparencyLayer(pill_);
        const auto pill = bounds.withSizeKeepingCentre(bounds.getWidth(), (float)kHeight - 2.0f);
        const float radius = pill.getHeight() * 0.5f;
        g.setColour(colours.surfaceHi.interpolatedWith(colours.accent, 0.12f * hover));
        g.fillRoundedRectangle(pill, radius);
        g.setColour(
            synth::theme::controlEdge(colours, colours.surfaceHi).interpolatedWith(colours.accent, 0.5f * hover));
        g.drawRoundedRectangle(pill.reduced(0.5f), radius, theme.metrics.borderWidth);

        // The dashed empty ring: nothing is signed in, so nothing is used.
        const float textWidth = pillTextWidth();
        const auto layout = pillLayoutFor(pill.getWidth(), textWidth);
        if (layout.ring && !summary_.signingIn) {
            const auto ring = juce::Rectangle<float>(kRingDiameter, kRingDiameter)
                                  .withCentre({pill.getX() + layout.padX + kRingDiameter * 0.5f, pill.getCentreY()});
            juce::Path circle;
            circle.addEllipse(ring.reduced(0.75f));
            juce::Path dashed;
            const float dashes[] = {2.0f, 2.0f};
            juce::PathStrokeType(1.5f).createDashedStroke(dashed, circle, dashes, 2);
            g.setColour(colours.textMuted);
            g.fillPath(dashed);
        }

        g.setColour(colours.textPrimary);
        g.setFont(pillFont());
        // The text rect runs to the pill's right edge and is never narrower than the text: drawText cuts glyphs that
        // overrun its rect, and a letter must not go for a pixel of rounding.
        const float textLeft = pill.getX() + layout.textLeft;
        const auto text = juce::Rectangle<float>(
            textLeft, pill.getY(), juce::jmax(pill.getRight() - textLeft, textWidth + 4.0f), pill.getHeight());
        g.drawText(kPillText, text, juce::Justification::centredLeft, false);
        g.endTransparencyLayer();
        g.restoreState();
    }

    if (pie_ > 0.0f) {
        g.saveState();
        g.beginTransparencyLayer(pie_);
        if (hover > 0.0f) {
            g.setColour(colours.surfaceHi.withAlpha(0.8f * hover));
            g.fillRoundedRectangle(washRect, washRect.getHeight() * 0.5f);
        }
        const auto disc =
            juce::Rectangle<float>((float)kPieDiameter, (float)kPieDiameter).withCentre(bounds.getCentre());
        // The unused part: a quiet disc with a hairline, so an empty month still reads as a pie.
        g.setColour(colours.border.interpolatedWith(colours.textMuted, 0.25f));
        g.fillEllipse(disc);
        g.setColour(colours.textMuted.withAlpha(0.7f));
        g.drawEllipse(disc.reduced(0.5f), 1.0f);
        // The used part, clockwise from twelve o'clock. At the limit it is the whole disc in the stop colour.
        const float fraction = summary_.atLimit() ? 1.0f : slice_;
        if (fraction > 0.0f) {
            g.setColour(pieColour());
            if (fraction >= 0.999f) {
                g.fillEllipse(disc);
            } else {
                juce::Path slice;
                slice.addPieSegment(disc, 0.0f, juce::MathConstants<float>::twoPi * fraction, 0.0f);
                g.fillPath(slice);
            }
        }
        g.endTransparencyLayer();
        g.restoreState();
    }

    if (pill_ + pie_ > 0.0f) {
        synth::ui::paintFocusRing(g, ringRect, *this, ringRect.getHeight() * 0.5f);
    }
}

} // namespace synth
