// ScopeTests.cpp
// Headless unit tests for ScopeComponent static helpers and paint smoke tests.

#include "Modules/VisualBuffer.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/ModuleViews/ScopeComponent.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

// ---------------------------------------------------------------------------
// isNoSignal — threshold logic
// ---------------------------------------------------------------------------

TEST(ScopeTest, NoSignalThreshold_Zero) { EXPECT_TRUE(ScopeComponent::isNoSignal(0.0f)); }

TEST(ScopeTest, NoSignalThreshold_BoundaryInclusive) {
    // 0.02 is the boundary — inclusive, so must return true
    EXPECT_TRUE(ScopeComponent::isNoSignal(0.02f));
}

TEST(ScopeTest, NoSignalThreshold_JustAbove) {
    // 0.021 is just above the threshold — must return false
    EXPECT_FALSE(ScopeComponent::isNoSignal(0.021f));
}

TEST(ScopeTest, NoSignalThreshold_FullAmplitude) { EXPECT_FALSE(ScopeComponent::isNoSignal(0.5f)); }

// ---------------------------------------------------------------------------
// amplitudeToY — mapping sanity checks
// ---------------------------------------------------------------------------

TEST(ScopeTest, AmplitudeMapping_TopNearBoundsTop) {
    juce::Rectangle<float> bounds(0.0f, 0.0f, 400.0f, 200.0f);
    float y = ScopeComponent::amplitudeToY(1.0f, bounds);
    // amp=+1 should be above centre (lower y value)
    EXPECT_LT(y, bounds.getCentreY());
    // And still within bounds
    EXPECT_GE(y, bounds.getY());
}

TEST(ScopeTest, AmplitudeMapping_BottomNearBoundsBottom) {
    juce::Rectangle<float> bounds(0.0f, 0.0f, 400.0f, 200.0f);
    float y = ScopeComponent::amplitudeToY(-1.0f, bounds);
    // amp=-1 should be below centre (higher y value)
    EXPECT_GT(y, bounds.getCentreY());
    // And still within bounds
    EXPECT_LE(y, bounds.getBottom());
}

TEST(ScopeTest, AmplitudeMapping_ZeroIsVerticalCentre) {
    juce::Rectangle<float> bounds(0.0f, 0.0f, 400.0f, 200.0f);
    float y = ScopeComponent::amplitudeToY(0.0f, bounds);
    EXPECT_FLOAT_EQ(y, bounds.getCentreY());
}

TEST(ScopeTest, AmplitudeMapping_Symmetry) {
    juce::Rectangle<float> bounds(0.0f, 0.0f, 400.0f, 200.0f);
    float yPos = ScopeComponent::amplitudeToY(0.5f, bounds);
    float yNeg = ScopeComponent::amplitudeToY(-0.5f, bounds);
    float centre = bounds.getCentreY();
    // Positive and negative amplitudes should be symmetric around the centre
    EXPECT_NEAR(centre - yPos, yNeg - centre, 0.001f);
}

// ---------------------------------------------------------------------------
// Paint smoke test — no-signal state (silent buffer)
// ---------------------------------------------------------------------------

TEST(ScopeTest, PaintSmokeNoSignal) {
    VisualBuffer buf(256);
    // Leave buffer at zero (all samples are 0.0) — should trigger no-signal path
    ScopeComponent scope(buf);
    scope.setBounds(0, 0, 400, 200);

    juce::Image img(juce::Image::ARGB, 400, 200, true);
    juce::Graphics g(img);

    EXPECT_NO_THROW(scope.paint(g));
    EXPECT_TRUE(img.isValid());
}

// ---------------------------------------------------------------------------
// Paint smoke test — with signal
// ---------------------------------------------------------------------------

TEST(ScopeTest, PaintSmokeWithSignal) {
    VisualBuffer buf(256);
    // Push a sine-like signal well above the no-signal threshold
    for (int i = 0; i < 256; ++i) {
        float sample = 0.8f * std::sin(static_cast<float>(i) * juce::MathConstants<float>::twoPi / 64.0f);
        buf.pushSample(sample);
    }

    ScopeComponent scope(buf);
    scope.setBounds(0, 0, 400, 200);

    // Trigger a timer tick so the component copies from the buffer
    scope.timerCallback();

    juce::Image img(juce::Image::ARGB, 400, 200, true);
    juce::Graphics g(img);

    EXPECT_NO_THROW(scope.paint(g));
    EXPECT_TRUE(img.isValid());
}

// ---------------------------------------------------------------------------
// Idle cost: a hidden scope runs no timer, a shown one repaints only on a changed waveform
// ---------------------------------------------------------------------------

TEST(ScopeTest, AHiddenScopeRunsNoTimer) {
    VisualBuffer buf(256);
    ScopeComponent scope(buf);
    EXPECT_FALSE(scope.isTimerRunning()); // a component is hidden until it is made visible
    scope.setVisible(true);
    EXPECT_TRUE(scope.isTimerRunning());
    scope.setVisible(false); // what every card does until Show scope is on
    EXPECT_FALSE(scope.isTimerRunning());
    scope.setVisible(true);
    EXPECT_TRUE(scope.isTimerRunning());
}

TEST(ScopeTest, ASilentScopeRepaintsOnlyWhenTheWaveformChanges) {
    VisualBuffer buf(256);
    ScopeComponent scope(buf);
    scope.setBounds(0, 0, 400, 200);
    for (int tick = 0; tick < 10; ++tick)
        scope.timerCallback();
    EXPECT_EQ(scope.repaintRequests(), 0); // the flat line drawn first is still right

    buf.pushSample(0.5f);
    scope.timerCallback();
    scope.timerCallback(); // nothing new arrived since the last tick
    EXPECT_EQ(scope.repaintRequests(), 1);
}

TEST(ScopeTest, AScopeInAHiddenCardDoesNotReadItsBuffer) {
    VisualBuffer buf(256);
    juce::Component card;
    ScopeComponent scope(buf);
    card.addAndMakeVisible(scope);
    card.setVisible(false);
    buf.pushSample(0.5f);
    scope.timerCallback();
    EXPECT_EQ(scope.repaintRequests(), 0);
    card.setVisible(true);
    scope.timerCallback();
    EXPECT_EQ(scope.repaintRequests(), 1);
}

// Regression test for FRO2442: a scope on a card panned off the canvas read its buffer and repainted every tick.
TEST(ScopeTest, AScopeOutsideTheViewReadsNothingAndCatchesUpWhenBack) {
    VisualBuffer buf(256);
    juce::Component view, card;
    ScopeComponent scope(buf);
    view.setVisible(true);
    view.setBounds(0, 0, 400, 300);
    view.addAndMakeVisible(card);
    card.setBounds(900, 10, 300, 200);
    card.addAndMakeVisible(scope);
    scope.setBounds(10, 10, 200, 100);
    buf.pushSample(0.5f);
    scope.timerCallback();
    EXPECT_EQ(scope.repaintRequests(), 0);

    card.setBounds(10, 10, 300, 200); // panned back into the view
    scope.timerCallback();
    EXPECT_EQ(scope.repaintRequests(), 1);
}

// ---------------------------------------------------------------------------
// The out-of-view gate every animating display asks before its per-tick work (UI/Layout/ScrolledOutOfView.h)
// ---------------------------------------------------------------------------

using synth::ui::isScrolledOutOfView;

TEST(ScrolledOutOfView, AComponentWithNoParentIsNeverClipped) {
    juce::Component alone;
    alone.setBounds(5000, 5000, 100, 100);
    EXPECT_FALSE(isScrolledOutOfView(alone));
}

TEST(ScrolledOutOfView, AChildInsideItsParentIsInView) {
    juce::Component view, child;
    view.setBounds(0, 0, 400, 300);
    view.addAndMakeVisible(child);
    child.setBounds(10, 10, 100, 50);
    EXPECT_FALSE(isScrolledOutOfView(child));
}

TEST(ScrolledOutOfView, AChildHalfInsideItsParentIsStillInView) {
    juce::Component view, child;
    view.setBounds(0, 0, 400, 300);
    view.addAndMakeVisible(child);
    child.setBounds(350, 10, 100, 50);
    EXPECT_FALSE(isScrolledOutOfView(child));
}

TEST(ScrolledOutOfView, AChildPannedOutsideTheViewIsOutOfView) {
    juce::Component view, child;
    view.setBounds(0, 0, 400, 300);
    view.addAndMakeVisible(child);
    child.setBounds(500, 10, 100, 50);
    EXPECT_TRUE(isScrolledOutOfView(child));
    child.setBounds(100, 10, 100, 50); // panned back
    EXPECT_FALSE(isScrolledOutOfView(child));
}

TEST(ScrolledOutOfView, ADisplayInsideACardIsClippedByTheViewAboveTheCard) {
    juce::Component view, content, card, display;
    view.setBounds(0, 0, 400, 300);
    view.addAndMakeVisible(content);
    content.setBounds(0, 0, 4000, 3000);
    content.addAndMakeVisible(card);
    card.setBounds(1000, 1000, 300, 200);
    card.addAndMakeVisible(display);
    display.setBounds(10, 10, 100, 50);
    EXPECT_TRUE(isScrolledOutOfView(display)); // inside the card, which the view does not reach

    content.setBounds(-900, -900, 4000, 3000); // pan the content so the card lands in the view
    EXPECT_FALSE(isScrolledOutOfView(display));
}

TEST(ScrolledOutOfView, AZoomedContentIsMeasuredInTheViewsOwnPixels) {
    juce::Component view, content, card;
    view.setBounds(0, 0, 400, 300);
    view.addAndMakeVisible(content);
    content.setBounds(0, 0, 4000, 3000);
    content.addAndMakeVisible(card);
    card.setBounds(1000, 100, 100, 100);
    content.setTransform(juce::AffineTransform::scale(0.2f)); // the card lands at x 200 of the view
    EXPECT_FALSE(isScrolledOutOfView(card));
    content.setTransform(juce::AffineTransform::scale(2.0f)); // now at x 2000, far to the right
    EXPECT_TRUE(isScrolledOutOfView(card));
}

TEST(ScrolledOutOfView, AnAncestorNotLaidOutYetClipsNothing) {
    juce::Component view, child; // the view has no size yet, as in a card built before its first layout
    view.addAndMakeVisible(child);
    child.setBounds(500, 500, 100, 50);
    EXPECT_FALSE(isScrolledOutOfView(child));
}
