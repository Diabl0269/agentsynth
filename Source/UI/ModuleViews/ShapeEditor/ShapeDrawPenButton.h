#pragma once

// ShapeDrawPenButton.h -- the shape window's tool button: it shows the tool you are on, as its icon and name (the arrow
// and "Select", or the pen's DrawShapeIcons icon, the one the flyout rows use). It is never lit: the icon and the word
// carry the state, drawn centred together as one group. A click, a right-click or a held press asks for the tool list.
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

    /** The tool the button shows; none is Select. A change crossfades the icon and the word together (at once under
     *  Animations: Off or off screen). */
    void setTool(std::optional<DrawShape> tool);
    std::optional<DrawShape> getTool() const noexcept { return tool_; }
    /** 0..1: how far the crossfade has got (1 at rest). */
    float getCrossfade() const noexcept { return crossfade_; }

    /** "Select", or the pen's name. */
    static juce::String toolName(std::optional<DrawShape> tool);
    /** The icon, gap and word of the longest tool name: the width the button reserves, so the row never moves. */
    float widestContentWidth();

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

    /** Where the shown tool's icon and word sit: one group, centred in the button; the word shrinks if it must. */
    struct ContentLayout {
        juce::Rectangle<float> icon, text;
    };
    ContentLayout contentLayout() { return contentLayoutFor(toolName(tool_)); }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

private:
    ContentLayout contentLayoutFor(const juce::String& word);
    void paintTool(juce::Graphics& g, std::optional<DrawShape> tool, float alpha);

    std::optional<DrawShape> tool_;
    std::optional<DrawShape> previousTool_;
    float crossfade_ = 1.0f;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver fade_;
    std::unique_ptr<SideMenuGesture> gesture_;
};

} // namespace synth::ui
