#pragma once

#include "PlaceState.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/UIAnimation.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth {

// The "Place" row of an edit plan card and a song plan card (docs/ai/plan-placement.md): New
// track / Replace / Merge as one row of segments, and under them what the chosen one will do, one marked line per
// effect. One Tab stop: Left and Right move the choice past a segment that is off, whose reason is its tooltip. The row
// grows in and folds away, the highlight slides, the lines cross-fade; after Apply only they are left.
class PlaceRow
    : public juce::Component
    , public juce::TooltipClient {
public:
    static constexpr double kMoveMs = 160.0;

    PlaceRow();
    ~PlaceRow() override;

    /** Takes what to show; null or nothing to ask folds the row away. `animate` false lands at once. */
    void show(const PlaceState* state, bool animate);
    /** Off while the card cannot take a change (a song plan being updated). */
    void setPickable(bool pickable);

    /** The person picked another choice; the owner answers with show(). */
    std::function<void(planplace::Choice)> onPicked;
    std::function<void()> onHeightChanged;

    int heightNow(int width) const;
    /** The height a card adds for the row and `gap` below it, both following the fold. */
    int extraHeight(int width, int gap) const;

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    juce::String getTooltip() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // Test hooks.
    bool isShown() const { return fade_.isShown(); }
    /** The lines as one sentence: what a screen reader says. */
    juce::String lineText() const { return planplace::joinedText(lines_); }
    const std::vector<planplace::Line>& lines() const { return lines_; }
    juce::Rectangle<int> segmentBounds(planplace::Choice c) const { return segments(getWidth()).at[(size_t)c]; }
    /** The word drawn on a segment: "Merge into Lead gui..." when the track's name does not fit. */
    juce::String shownLabel(planplace::Choice c) const { return shortLabel(c, segmentBounds(c).getWidth()); }
    float slideForTesting() const { return slide_; }
    void stepSlideForTest(float t);

private:
    struct Segments {
        juce::Rectangle<int> name; // where "Place" stands
        std::array<juce::Rectangle<int>, 3> at;
        int height = 0;
    };

    Segments segments(int width) const;
    juce::String shortLabel(planplace::Choice c, int width) const;
    juce::Rectangle<float> pillNow(const Segments& s) const;
    int linesHeight(const std::vector<planplace::Line>& lines, int width) const;
    void paintLines(juce::Graphics& g, const std::vector<planplace::Line>& lines, float top, float alpha) const;
    float shownHeight(int width) const;
    float fold() const;
    int segmentAt(juce::Point<int> p) const;
    void setHovered(int index);
    void pick(planplace::Choice c);
    void describe();
    void addTestModeState(juce::DynamicObject& into) const;
    void changed();

    std::array<planplace::Option, 3> options_;
    planplace::Choice choice_ = planplace::Choice::newTrack, previousChoice_ = planplace::Choice::newTrack;
    std::vector<planplace::Line> lines_, previousLines_;
    float slide_ = 1.0f; // 0 the previous choice and line, 1 the ones in force
    bool pickable_ = true;
    int hovered_ = -1;
    juce::VBlankAnimatorUpdater updater_{this};
    synth::ui::AnimationDriver slideDriver_;
    std::array<std::unique_ptr<synth::ui::FadeAmount>, 3> hover_;
    synth::ui::FadeAmount controls_{*this}; // the segments: gone once the choice is applied
    synth::ui::FadeVisibility fade_{this};
};

} // namespace synth
