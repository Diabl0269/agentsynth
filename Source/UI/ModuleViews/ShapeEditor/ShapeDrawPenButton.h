#pragma once

// ShapeDrawPenButton.h -- the shape window's Draw button: a text button that also shows the chosen pen's icon (the same
// DrawShapeIcons the timeline's pen button and the flyout rows use) and lights while a pen is on. The icon and the word
// are drawn centred together as one group. A right-click or a held press asks for the tool list while a pen is on.
#include "UI/Layout/UIAnimation.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

namespace synth::ui {

class SideMenuGesture;

class ShapeDrawPenButton : public juce::TextButton {
public:
    explicit ShapeDrawPenButton(const juce::String& name);
    ~ShapeDrawPenButton() override;

    /** The pen the button shows; none is the button at rest (the last pen's icon, dimmed). A change crossfades the
     *  icon (at once under Animations: Off or off screen). */
    void setPen(std::optional<DrawShape> pen, DrawShape lastShape);
    std::optional<DrawShape> getPen() const noexcept { return pen_; }
    DrawShape getShownShape() const noexcept { return shape_; }
    /** 0..1: how far the icon's crossfade has got (1 at rest). */
    float getCrossfade() const noexcept { return crossfade_; }

    /** A right-click or a held press: the owner opens the tool list. */
    std::function<void()> onOpenMenu;
    /** After a hold opened the list, the release lands here (screen position). */
    std::function<void(juce::Point<int>)> onHoldReleased;
    bool isHoldGestureDown() const noexcept;
    SideMenuGesture& getMenuGesture() noexcept { return *gesture_; }

    static constexpr int kIconSize = 14;
    /** The space between the icon and the word. */
    static constexpr float kIconGap = 6.0f;
    /** The least room each side of a bottom-row button's content; the row never sizes a button tighter. */
    static constexpr float kMinSidePad = 3.0f;

    /** Where the icon and the word sit: one group, centred in the button; the word shrinks if it must. */
    struct ContentLayout {
        juce::Rectangle<float> icon, text;
    };
    ContentLayout contentLayout();

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    void paintPenIcon(juce::Graphics& g, juce::Rectangle<float> area) const;

    std::optional<DrawShape> pen_;
    DrawShape shape_ = DrawShape::Free;
    DrawShape previousShape_ = DrawShape::Free;
    bool previousLit_ = false;
    float crossfade_ = 1.0f;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver fade_;
    std::unique_ptr<SideMenuGesture> gesture_;
};

} // namespace synth::ui
