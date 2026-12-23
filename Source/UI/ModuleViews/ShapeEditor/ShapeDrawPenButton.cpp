// ShapeDrawPenButton.cpp -- the Draw button's icon, its crossfade and the gestures that open the tool list.
#include "ShapeDrawPenButton.h"
#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawPenButton.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShapeIcons.h"

namespace synth::ui {

ShapeDrawPenButton::ShapeDrawPenButton(const juce::String& name)
    : juce::TextButton(name)
    , vblank_(this)
    , gesture_(std::make_unique<SideMenuGesture>()) {
    // No corner press and no notch: with the pen off a plain click already opens the list.
    gesture_->chipBounds = [] { return juce::Rectangle<int>(); };
    gesture_->onOpen = [this] {
        if (onOpenMenu)
            onOpenMenu();
    };
    gesture_->onPressSwallowed = [this] { setState(buttonNormal); };
    gesture_->onHoldReleased = [this](juce::Point<int> screenPoint) {
        if (onHoldReleased)
            onHoldReleased(screenPoint);
    };
}

ShapeDrawPenButton::~ShapeDrawPenButton() { fade_.stop(vblank_); }

bool ShapeDrawPenButton::isHoldGestureDown() const noexcept { return gesture_->isHoldGestureDown(); }

// The same crossfade and durations as the timeline's pen button, so a tool key never swaps the icon in one frame.
void ShapeDrawPenButton::setPen(std::optional<DrawShape> pen, DrawShape lastShape) {
    const auto shape = pen.value_or(lastShape);
    if (pen_ == pen && shape_ == shape)
        return;
    if (crossfade_ >= 0.5f) {
        previousShape_ = shape_;
        previousLit_ = pen_.has_value();
    }
    pen_ = pen;
    shape_ = shape;
    setToggleState(pen.has_value(), juce::dontSendNotification);
    if (!isShowing() || animationsOff()) {
        fade_.stop(vblank_);
        crossfade_ = 1.0f;
        repaint();
        return;
    }
    crossfade_ = 0.0f;
    fade_.start(
        vblank_, motionMs(DrawPenButton::kCrossfadeMs, DrawPenButton::kCrossfadeReducedMs), easeOutCubic,
        [this](float t) {
            crossfade_ = t;
            repaint();
        },
        [this] {
            crossfade_ = 1.0f;
            repaint();
        });
}

ShapeDrawPenButton::ContentLayout ShapeDrawPenButton::contentLayout() {
    const float height = (float)getHeight();
    const auto font = getLookAndFeel().getTextButtonFont(*this, getHeight());
    const float wanted = juce::GlyphArrangement::getStringWidth(font, getButtonText());
    const float room = juce::jmax(0.0f, (float)getWidth() - 2.0f * kMinSidePad - kIconSize - kIconGap);
    const float textWidth = juce::jmin(wanted, room);
    const float group = (float)kIconSize + kIconGap + textWidth;
    const float left = juce::jmax(kMinSidePad, ((float)getWidth() - group) * 0.5f);
    return {juce::Rectangle<float>(left, (height - kIconSize) * 0.5f, (float)kIconSize, (float)kIconSize),
            juce::Rectangle<float>(left + kIconSize + kIconGap, 0.0f, textWidth, height)};
}

// A changed shape crossfades between the two icons; a pen only going on or off eases the one icon's ink.
void ShapeDrawPenButton::paintPenIcon(juce::Graphics& g, juce::Rectangle<float> area) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto ink = [this, &colors](bool lit) {
        return lit ? findColour(textColourOnId) : colors.textPrimary.withMultipliedAlpha(0.55f);
    };
    const bool lit = pen_.has_value();
    if (crossfade_ >= 1.0f) {
        paintDrawShapeIcon(g, shape_, area, ink(lit));
    } else if (previousShape_ == shape_) {
        paintDrawShapeIcon(g, shape_, area, ink(previousLit_).interpolatedWith(ink(lit), crossfade_));
    } else {
        paintDrawShapeIcon(g, previousShape_, area, ink(previousLit_), 1.0f - crossfade_);
        paintDrawShapeIcon(g, shape_, area, ink(lit), crossfade_);
    }
}

// The word goes through the look-and-feel's own button text (its colours, hover ease and dimming), shifted right so
// that the icon and the word together sit centred.
void ShapeDrawPenButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    auto& laf = getLookAndFeel();
    laf.drawButtonBackground(g, *this, findColour(getToggleState() ? buttonOnColourId : buttonColourId), highlighted,
                             down);
    const auto layout = contentLayout();
    {
        juce::Graphics::ScopedSaveState state(g);
        g.addTransform(juce::AffineTransform::translation(layout.text.getCentreX() - (float)getWidth() * 0.5f, 0.0f));
        laf.drawButtonText(g, *this, highlighted, down);
    }
    paintPenIcon(g, layout.icon);
}

// With no pen on a click opens the list anyway, so the gesture only takes the press while one is on.
void ShapeDrawPenButton::mouseDown(const juce::MouseEvent& e) {
    if (!pen_.has_value() || !gesture_->mouseDown(e))
        juce::TextButton::mouseDown(e);
}

void ShapeDrawPenButton::mouseDrag(const juce::MouseEvent& e) {
    if (!gesture_->mouseDrag(e))
        juce::TextButton::mouseDrag(e);
}

void ShapeDrawPenButton::mouseUp(const juce::MouseEvent& e) {
    if (!gesture_->mouseUp(e))
        juce::TextButton::mouseUp(e);
}

void ShapeDrawPenButton::mouseExit(const juce::MouseEvent& e) {
    gesture_->mouseExit();
    juce::TextButton::mouseExit(e);
}

} // namespace synth::ui
