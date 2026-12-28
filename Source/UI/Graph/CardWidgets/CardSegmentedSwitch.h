#pragma once

#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::theme {
enum class Glyph;
}

namespace synth::ui {

/**
 * A choice shown as a row of joined segments, one per value (the ADSR MS|BPM switch's look). One Tab
 * stop: Left/Right (or Up/Down) move the selection, Home/End jump to the ends. To a screen reader it
 * is a group named after the parameter holding one radio button per value. A right click is left to
 * the card's mouse listener. docs/layout/module-card.md#faders-switches-and-steppers.
 */
class CardSegmentedSwitch
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    /** `name` is the parameter's display name; `values` one segment each, left to right. */
    CardSegmentedSwitch(const juce::String& name, const juce::StringArray& values);

    /** Fired with the new index when the user picks a segment (click, key or accessibility press). */
    std::function<void(int index)> onChange;

    /** Asked with a local point: true lets a press there pass through to the parent (a cable dot sitting on a
     *  segment). Empty: every point on the switch is its own. */
    std::function<bool(juce::Point<int> local)> declinesPress;

    bool hitTest(int x, int y) override;

    int getSelectedIndex() const noexcept { return selected_; }
    /** Out-of-range indices are ignored. */
    void setSelectedIndex(int index, juce::NotificationType notification);
    /** No segment chosen (a mode this switch does not list). onChange is not fired. */
    void clearSelection();
    /** Default false. True slides the chosen segment's fill to its new place, and fades it when the choice comes or
     *  goes; unseen, or with animations off, it lands at once. */
    void setGlidesSelection(bool glides) noexcept { glidesSelection_ = glides; }
    /** Where the fill is drawn, in segments from the left edge, and how solid it is. */
    float getFillPosition() const noexcept { return fillNow_.position; }
    float getFillAlpha() const noexcept { return fillNow_.alpha; }
    /** Test seams: let an off-screen strip slide its fill, and step the slide to `ms` after its first frame. */
    void setFillGlideOffScreenForTest(bool on) noexcept { fillGlideOffScreen_ = on; }
    void stepFillGlideForTest(double ms) { fillGlide_.stepForTest(ms); }
    /** Default true: arrows and Home/End move the selection. False for a switch that changes the view (a mode,
     *  not a value): the arrows are left to the bar of controls it sits in, and Return picks the next
     *  segment (the last wraps to the first). */
    void setArrowsSelect(bool arrowsSelect) noexcept { arrowsSelect_ = arrowsSelect; }
    bool getArrowsSelect() const noexcept { return arrowsSelect_; }
    /** A greyed segment (default: all are live) cannot be picked by a press, a key or a screen reader; keys step
     *  over it. setSelectedIndex still selects it. */
    void setSegmentEnabled(int index, bool enabled);
    /** What the tooltip says while the pointer is on a greyed segment. */
    void setDisabledSegmentTooltip(const juce::String& tip) { disabledTooltip_ = tip; }
    bool isSegmentEnabled(int index) const noexcept {
        return index >= 0 && index < segments_.size() && segments_[index]->isEnabled();
    }
    /** Default true. False leaves Up/Down to the parent (a row that steps focus with them); Left/Right and
     *  Home/End still select. */
    void setUpDownSelects(bool upDownSelects) noexcept { upDownSelects_ = upDownSelects; }
    int getNumSegments() const noexcept { return segments_.size(); }
    juce::Button* getSegment(int index) const { return segments_[index]; }

    /** Room (px) a label keeps from its segment's right edge while a parked cable's dot stands on that segment
     *  (setSegmentDotParked). Words rest centred in their segments; only a segment too narrow to centre its word
     *  clear of the dot moves it, and only while the dot is there. A label that still does not fit is cut with an
     *  ellipsis. 0 (the default) reserves nothing. */
    void setLabelClearRight(int px);
    int getLabelClearRight() const noexcept { return labelClearRight_; }

    /** Tells the switch a parked cable's dot stands (or no longer stands) on a segment. The word glides aside to
     *  clear it, and back, under the motion settings; unseen, or with animations off, it lands at once. */
    void setSegmentDotParked(int index, bool parked);
    bool isSegmentDotParked(int index) const noexcept {
        return index >= 0 && index < (int)dotTo_.size() && dotTo_[(size_t)index] > 0.5f;
    }
    /** How far a segment's word has moved aside for its dot (0 resting centred, 1 clear of the dot). */
    float getSegmentDotShift(int index) const noexcept {
        return index >= 0 && index < (int)dotNow_.size() ? dotNow_[(size_t)index] : 0.0f;
    }
    /** Test seams: land a running dot glide, step it to `ms` after its first frame, and let a strip that is not on
     *  screen run one (a hidden strip lands at once, since no frames reach it). */
    void completeDotGlideForTest() { dotGlide_.completeForTest(); }
    void stepDotGlideForTest(double ms) { dotGlide_.stepForTest(ms); }
    void setDotGlideOffScreenForTest(bool on) noexcept { dotGlideOffScreen_ = on; }

    /** A picture standing for segment `index`'s word while the switch is compact. */
    void setSegmentGlyph(int index, synth::theme::Glyph glyph);
    /** Compact shows the segments' pictures in place of their words (a narrow header); the words stay the screen
     *  reader's names and become the tooltip. Words and pictures cross-fade on screen. */
    void setCompact(bool compact);
    bool isCompact() const noexcept { return compact_; }
    /** With setGlidesSelection: the fill slides from segment `index` to the chosen one, so an editor that takes over
     *  from its sibling shows the choice moving. Off screen, or with animations off, it is already there. */
    void slideFrom(int index);
    int getHoveredSegment() const noexcept { return hovered_; }

    juce::String getTooltip() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void resized() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void focusGained(FocusChangeType cause) override;
    void focusLost(FocusChangeType cause) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    int segmentAt(juce::Point<int> local) const;
    /** The first live segment from `from` going by `step`; the chosen one when there is none. */
    int liveSegment(int from, int step) const;
    void fitLabelPadding();
    void choose(int index);
    void moveFill();

    struct Fill {
        float position = 0.0f;
        float alpha = 0.0f;
    };
    /** Whether a glide can be seen; otherwise a change lands at once. */
    bool glides() const { return (isShowing() || dotGlideOffScreen_) && !animationsOff(); }
    void setHovered(int index);
    juce::Rectangle<float> segmentArea(float position) const;

    juce::OwnedArray<juce::TextButton> segments_;
    int selected_ = -1;
    int labelClearRight_ = 0;
    std::vector<float> dotNow_, dotFrom_, dotTo_; ///< per segment: word moved aside for a parked dot, 0..1
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver dotGlide_;
    bool dotGlideOffScreen_ = false; ///< test seam
    Fill fillNow_;
    AnimationDriver fillGlide_;
    bool glidesSelection_ = false;
    bool fillGlideOffScreen_ = false; ///< test seam
    bool tight_ = false;              ///< Too narrow to pad its words: the focus ring moves out over the border.
    bool arrowsSelect_ = true;
    bool upDownSelects_ = true;
    std::vector<std::optional<synth::theme::Glyph>> glyphs_;
    float compactNow_ = 0.0f; ///< 0 words, 1 pictures
    bool compact_ = false;
    int hovered_ = -1;
    int pointerSegment_ = -1; ///< the segment under the pointer, greyed or not
    juce::String disabledTooltip_;
    float hoverNow_ = 0.0f;
    int hoverShown_ = -1; ///< the segment the hover wash is drawn on, kept while it fades out
    AnimationDriver compactGlide_, hoverGlide_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CardSegmentedSwitch)
};

} // namespace synth::ui
