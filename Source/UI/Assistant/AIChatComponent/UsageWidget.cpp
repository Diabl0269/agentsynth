#include "UI/Assistant/AIChatComponent/UsageWidget.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

namespace {

constexpr float kTextHeight = 11.5f;
constexpr int kPillPadX = 9;
constexpr float kRingDiameter = 11.0f; // the pill's dashed empty ring
constexpr int kRingTextGap = 5;
constexpr float kReducedMs = 80.0f; // a plain fade under Reduce Motion, as the shared fades do
const char* const kPillText = "Sign in";

float lerp(float a, float b, float t) { return a + (b - a) * t; }

} // namespace

UsageWidget::UsageWidget()
    : juce::Button("Usage") {
    setComponentID("aiUsageWidget");
    setWantsKeyboardFocus(true);
    setVisible(false); // nothing to say until the account is known
    refreshAccessibleText();
}

UsageWidget::~UsageWidget() = default;

int UsageWidget::pillWidth() const {
    const auto font = synth::theme::AppLookAndFeel::uiSemiBoldFont(kTextHeight);
    return kPillPadX * 2 + juce::roundToInt(kRingDiameter) + kRingTextGap +
           juce::GlyphArrangement::getStringWidthInt(font, kPillText);
}

int UsageWidget::preferredWidth() const {
    const float total = pill_ + pie_;
    const float pillShare = total > 0.0f ? pill_ / total : (summary_.signedOut ? 1.0f : 0.0f);
    return juce::roundToInt(lerp((float)kPieWidth, (float)pillWidth(), pillShare));
}

juce::Colour UsageWidget::pieColour() const {
    const auto& colours = synth::theme::themeOf(*this).colors;
    return summary_.atLimit() ? colours.error : colours.accent;
}

void UsageWidget::refreshAccessibleText() {
    if (summary_.signedOut) {
        setTitle("Sign in");
        setHelpText(summary_.tooltip());
    } else if (summary_.known) {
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

    const float pillTarget = summary_.signedOut ? 1.0f : 0.0f;
    const float pieTarget = summary_.known ? 1.0f : 0.0f;
    // The slice grows from empty when the pie first appears; later changes ease from where it is.
    if (first || (pie_ <= 0.0f && summary_.known))
        slice_ = 0.0f;
    const float sliceTarget = summary_.usedFraction();
    if (summary_.known || summary_.signedOut)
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

void UsageWidget::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colours = theme.colors;
    const auto bounds = getLocalBounds().toFloat();
    const float hover = down ? 1.0f : (highlighted ? 0.7f : 0.0f);

    if (pill_ > 0.0f) {
        g.saveState();
        g.beginTransparencyLayer(pill_);
        const auto pill = bounds.withSizeKeepingCentre(bounds.getWidth(), (float)kHeight - 2.0f);
        const float radius = pill.getHeight() * 0.5f;
        g.setColour(colours.surfaceHi.interpolatedWith(colours.accent, 0.12f * hover));
        g.fillRoundedRectangle(pill, radius);
        g.setColour(colours.border.interpolatedWith(colours.accent, 0.5f * hover));
        g.drawRoundedRectangle(pill.reduced(0.5f), radius, theme.metrics.borderWidth);

        // The dashed empty ring: nothing is signed in, so nothing is used.
        const auto ring = juce::Rectangle<float>(kRingDiameter, kRingDiameter)
                              .withCentre({pill.getX() + (float)kPillPadX + kRingDiameter * 0.5f, pill.getCentreY()});
        juce::Path circle;
        circle.addEllipse(ring.reduced(0.75f));
        juce::Path dashed;
        const float dashes[] = {2.0f, 2.0f};
        juce::PathStrokeType(1.5f).createDashedStroke(dashed, circle, dashes, 2);
        g.setColour(colours.textMuted);
        g.fillPath(dashed);

        g.setColour(colours.textPrimary);
        g.setFont(synth::theme::AppLookAndFeel::uiSemiBoldFont(kTextHeight));
        const auto text = juce::Rectangle<float>(
            ring.getRight() + (float)kRingTextGap, pill.getY(),
            pill.getRight() - ring.getRight() - (float)kRingTextGap - (float)kPillPadX + 2.0f, pill.getHeight());
        g.drawText(kPillText, text, juce::Justification::centredLeft, false);
        g.endTransparencyLayer();
        g.restoreState();
    }

    if (pie_ > 0.0f) {
        g.saveState();
        g.beginTransparencyLayer(pie_);
        if (hover > 0.0f) {
            g.setColour(colours.surfaceHi.withAlpha(0.8f * hover));
            g.fillRoundedRectangle(bounds.withSizeKeepingCentre((float)kPieWidth, (float)kHeight - 2.0f),
                                   ((float)kHeight - 2.0f) * 0.5f);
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
        synth::ui::paintFocusRing(g, bounds, *this, bounds.getHeight() * 0.5f);
    }
}

} // namespace synth
