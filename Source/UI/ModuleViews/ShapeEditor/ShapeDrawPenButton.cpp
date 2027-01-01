// ShapeDrawPenButton.cpp -- the tool button's icon and word, their crossfade and the gestures that open the tool list.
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
    // No corner press and no notch: a plain click already opens the list.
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

juce::String ShapeDrawPenButton::toolName(std::optional<DrawShape> tool) {
    return tool.has_value() ? drawShapeName(*tool) : "Select";
}

// The same crossfade and durations as the timeline's pen button, so a tool key never swaps the icon in one frame.
void ShapeDrawPenButton::setTool(std::optional<DrawShape> tool) {
    if (tool_ == tool)
        return;
    if (crossfade_ >= 0.5f)
        previousTool_ = tool_;
    tool_ = tool;
    setButtonText(toolName(tool_));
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

float ShapeDrawPenButton::widestContentWidth() {
    const auto font = getLookAndFeel().getTextButtonFont(*this, getHeight() > 0 ? getHeight() : 28);
    float widest = juce::GlyphArrangement::getStringWidth(font, toolName(std::nullopt));
    for (const auto shape : kWindowDrawShapes)
        widest = juce::jmax(widest, juce::GlyphArrangement::getStringWidth(font, toolName(shape)));
    return (float)kIconSize + kIconGap + widest;
}

ShapeDrawPenButton::ContentLayout ShapeDrawPenButton::contentLayoutFor(const juce::String& word) {
    const float height = (float)getHeight();
    const auto font = getLookAndFeel().getTextButtonFont(*this, getHeight());
    const float wanted = juce::GlyphArrangement::getStringWidth(font, word);
    const float room = juce::jmax(0.0f, (float)getWidth() - 2.0f * kMinSidePad - kIconSize - kIconGap);
    const float textWidth = juce::jmin(wanted, room);
    const float group = (float)kIconSize + kIconGap + textWidth;
    const float left = juce::jmax(kMinSidePad, ((float)getWidth() - group) * 0.5f);
    return {juce::Rectangle<float>(left, (height - kIconSize) * 0.5f, (float)kIconSize, (float)kIconSize),
            juce::Rectangle<float>(left + kIconSize + kIconGap, 0.0f, textWidth, height)};
}

// One tool's icon and word, in the look-and-feel's own button ink (its hover ease and dimming).
void ShapeDrawPenButton::paintTool(juce::Graphics& g, std::optional<DrawShape> tool, float alpha) {
    const auto word = toolName(tool);
    const auto layout = contentLayoutFor(word);
    const auto ink = synth::theme::AppLookAndFeel::textButtonInk(*this).withMultipliedAlpha(alpha);
    g.setFont(getLookAndFeel().getTextButtonFont(*this, getHeight()));
    g.setColour(ink);
    g.drawFittedText(word, layout.text.getSmallestIntegerContainer(), juce::Justification::centred, 1);
    if (tool.has_value()) {
        paintDrawShapeIcon(g, *tool, layout.icon, ink);
        return;
    }
    // The arrow the flyout's Select row and the timeline's Select button draw, already tinted for the theme.
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        if (auto icon = lf->getIcon(synth::theme::Icon::ToolSelect))
            icon->drawWithin(g, layout.icon, juce::RectanglePlacement::centred, ink.getFloatAlpha());
}

void ShapeDrawPenButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    getLookAndFeel().drawButtonBackground(g, *this, findColour(buttonColourId), highlighted, down);
    if (crossfade_ < 1.0f)
        paintTool(g, previousTool_, 1.0f - crossfade_);
    paintTool(g, tool_, crossfade_ < 1.0f ? crossfade_ : 1.0f);
}

void ShapeDrawPenButton::mouseDown(const juce::MouseEvent& e) {
    if (!gesture_->mouseDown(e))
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
