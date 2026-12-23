#pragma once

// UsageWidget.h -- the one place the AI panel shows how many uses an account has this month, in the title bar's usage
// slot. Signed out it is a "Sign in" pill with a dashed empty ring (a pulsing busy dot while a
// sign-in runs); signed in it is a 16 px pie whose filled part is what is used (accent), and at the limit the whole pie
// is the theme's stop red. Every number and word comes from one UsageSummary (AI/UsageSummary.h), so no other surface
// can say a different count. A click or Return runs onClick: the owner opens the details card (or the sign-in) from it.
#include "AI/UsageSummary.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

class SpinnerDot;

namespace ui {
class FadeVisibility;
}

class UsageWidget : public juce::Button {
public:
    static constexpr int kHeight = 24;
    static constexpr int kPieDiameter = 16;
    static constexpr int kPieWidth = 28;  // the pie's touch and ring area
    static constexpr int kMotionMs = 200; // the pill to pie cross-fade and the slice's ease

    UsageWidget();
    ~UsageWidget() override;

    /** Shows `summary`: signed out gives the pill, known the pie, a signed-in account whose limit is not yet known an
     * empty pie (its card still holds Sign out). A change cross-fades and eases; the first one, and any while off
     * screen, lands at once.
     */
    void setSummary(const UsageSummary& summary);
    const UsageSummary& summary() const { return summary_; }

    /** The width the widget wants now: the pie's area, the pill's width, or between them while it cross-fades. */
    int preferredWidth() const;
    /** The least width that still shows the widget whole (the pill squeezes its padding and drops its ring to it). A
     *  slot narrower than this holds no widget. */
    int minimumWidth() const;
    /** Run when the width changes (a cross-fade runs); the title bar lays out again from it. */
    std::function<void()> onLayoutChange;

    /** The colour the pie's filled part is drawn in now: the accent, or the theme's error colour at the limit. */
    juce::Colour pieColour() const;
    /** What is on screen: how far the pill and the pie have faded in (0 to 1) and the slice's size (0 to 1). */
    float pillAmount() const { return pill_; }
    float pieAmount() const { return pie_; }
    float sliceAmount() const { return slice_; }

    /** Test seam: lands every running fade and ease on its last frame. */
    void completeAnimationsForTest();
    /** Test seam: advances running animations by `ms` as VBlank frames would. */
    void stepAnimationsForTest(double ms);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    void resized() override;
    void colourChanged() override { repaint(); }
    void lookAndFeelChanged() override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

private:
    int pillWidth() const;
    float pillShare() const;
    void refreshAccessibleText();
    void animateTo(float pillTarget, float pieTarget, float sliceTarget);
    void updateBusyDot();

    juce::Label email_;
    std::unique_ptr<SpinnerDot> dot_;
    std::unique_ptr<synth::ui::FadeVisibility> dotFade_;

    UsageSummary summary_;
    bool hasSummary_ = false;
    float pill_ = 0.0f;
    float pie_ = 0.0f;
    float slice_ = 0.0f;
    juce::VBlankAnimatorUpdater vblank_{this};
    synth::ui::AnimationDriver fadeDriver_;
    synth::ui::AnimationDriver sliceDriver_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UsageWidget)
};

} // namespace synth
