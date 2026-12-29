#include "DrawPenButton.h"

#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Chrome/ToolbarButton/ToolbarMenuNotch.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"

namespace synth::ui {

// Concern: the pen button's current-shape icon, its crossfade, its menu notch and the gestures that
// open the flyout (corner press, right-click, press and hold).

namespace {
constexpr float kIconSize = 14.0f; // the box paintDrawShapeIcon draws in
} // namespace

DrawPenButton::DrawPenButton(const juce::String& name)
    : ToolbarButton(name)
    , vblank_(this) {
    setLabel(name, false);
    setLook(ToolbarButtonLook::Neutral);
    setLayout(ToolbarButtonLayout::Inline);
    gesture_ = std::make_unique<SideMenuGesture>();
    gesture_->chipBounds = [this] { return synth::theme::toolbarChipBounds(*this).toNearestInt(); };
    gesture_->onOpen = [this] {
        if (onOpenFlyout)
            onOpenFlyout();
    };
    gesture_->onPressSwallowed = [this] { setState(buttonNormal); };
    gesture_->onHoldReleased = [this](juce::Point<int> screenPoint) {
        if (onHoldReleased)
            onHoldReleased(screenPoint);
    };
}

DrawPenButton::~DrawPenButton() { fade_.stop(vblank_); }

bool DrawPenButton::isHoldGestureDown() const noexcept { return gesture_->isHoldGestureDown(); }

// A change of shape crossfades the old icon into the new in 160 ms (80 ms under Reduce Motion, none under Animations:
// Off). A change mid-fade restarts from the icon showing now, so it never jumps. Off screen no frame would come, so
// it lands at once.
void DrawPenButton::setShape(DrawShape shape) {
    if (shape == shape_)
        return;
    previous_ = crossfade_ < 0.5f ? previous_ : shape_;
    shape_ = shape;
    if (!isShowing() || animationsOff()) {
        fade_.stop(vblank_);
        crossfade_ = 1.0f;
        repaint();
        return;
    }
    crossfade_ = 0.0f;
    fade_.start(
        vblank_, motionMs(kCrossfadeMs, kCrossfadeReducedMs), easeOutCubic,
        [this](float t) {
            crossfade_ = t;
            repaint();
        },
        [this] {
            crossfade_ = 1.0f;
            repaint();
        });
}

// The ink is the button's own (ToolbarButton): the text colour at rest, and on the lit fill whichever of the theme's
// inks reads best on it.
void DrawPenButton::paintOwnGlyph(juce::Graphics& g, juce::Rectangle<float> cell, juce::Colour ink, bool) const {
    const auto iconArea = cell.withSizeKeepingCentre(kIconSize, kIconSize);
    if (crossfade_ < 1.0f)
        paintDrawShapeIcon(g, previous_, iconArea, ink, 1.0f - crossfade_);
    paintDrawShapeIcon(g, shape_, iconArea, ink, crossfade_ < 1.0f ? crossfade_ : 1.0f);
}

void DrawPenButton::paintMarkUnderBorder(juce::Graphics& g) const { paintToolbarMenuNotch(g, *this); }

// The gesture decides whether a press opens the flyout; any other press is a normal button press. A hold that fires
// opens the flyout and eats the release, so it does not also pick the tool.
void DrawPenButton::mouseDown(const juce::MouseEvent& e) {
    if (!gesture_->mouseDown(e))
        ToolbarButton::mouseDown(e);
}

void DrawPenButton::mouseDrag(const juce::MouseEvent& e) {
    if (!gesture_->mouseDrag(e))
        ToolbarButton::mouseDrag(e);
}

void DrawPenButton::mouseUp(const juce::MouseEvent& e) {
    if (!gesture_->mouseUp(e))
        ToolbarButton::mouseUp(e);
}

void DrawPenButton::mouseExit(const juce::MouseEvent& e) {
    gesture_->mouseExit();
    ToolbarButton::mouseExit(e);
}

} // namespace synth::ui
