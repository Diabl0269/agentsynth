// CardXYPad.cpp -- the XY pad's look (the morph map's plot and cursor), its pointer and key handling, and its names.
#include "CardXYPad.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/LaneStateProbe.h"
#include "UI/ModuleViews/MorphMap/MorphPlot.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr float kCursorRingClear = 1.0f; // the clear band between the cursor's edge and the focus ring's inner edge
constexpr float kStripFontHeight = 9.5f;
} // namespace

CardXYPad::CardXYPad() {
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    setSize(kSize, kHeight);
    refreshTitle();
    stateProbe_ = makeLaneStateProbe("cardXYPadState", [this](juce::DynamicObject& into) {
        into.setProperty("bipolarMarkX", markX_);
        into.setProperty("bipolarMarkY", markY_);
        into.setProperty("readout", describe());
        into.setProperty("drawnReadout", readoutText());
        const auto ring = pixelsFor(x_, y_);
        into.setProperty("cursor",
                         juce::String(juce::roundToInt(ring.x)) + " " + juce::String(juce::roundToInt(ring.y)));
    });
    addAndMakeVisible(*stateProbe_);
}

void CardXYPad::setAxes(const Axis& x, const Axis& y) {
    if (x == xAxis_ && y == yAxis_)
        return;
    xAxis_ = x;
    yAxis_ = y;
    refreshTitle();
    repaint();
}

void CardXYPad::setValues(float x, float y) {
    x = juce::jlimit(0.0f, 1.0f, x);
    y = juce::jlimit(0.0f, 1.0f, y);
    if (x == x_ && y == y_)
        return;
    x_ = x;
    y_ = y;
    refreshTitle();
    repaint();
}

void CardXYPad::showAxisStrips() {
    if (strips_)
        return;
    strips_ = true;
    setSize(getWidth(), kStripsHeight);
    repaint();
}

juce::Rectangle<int> CardXYPad::axisStripArea(bool yAxis) const {
    if (!strips_)
        return {};
    const int plateBottom = juce::roundToInt(plateArea().getBottom());
    return {0, yAxis ? 0 : plateBottom + kStripGap, getWidth(), kStripHeight};
}

// Rounded first, so a value a hair under the middle of a bipolar axis never reads "-0.00".
juce::String CardXYPad::valueText(float position, const Axis& axis) const {
    const double value = axis.bipolar ? position * 2.0 - 1.0 : (double)position;
    const double rounded = std::round(value * 100.0) / 100.0;
    return juce::String(rounded == 0.0 ? 0.0 : rounded, 2);
}

juce::String CardXYPad::readoutText() const {
    return strips_ ? "X " + valueText(x_, xAxis_) + "  Y " + valueText(y_, yAxis_) : describe();
}

juce::String CardXYPad::describe() const {
    return xAxis_.name + " " + valueText(x_, xAxis_) + ", " + yAxis_.name + " " + valueText(y_, yAxis_);
}

// The readout has room for the numbers only; the zero line says which axis is bipolar to the eye, so the spoken
// name says it in words.
juce::String CardXYPad::spokenValues() const {
    const auto axisText = [this](const Axis& axis, float position) {
        return axis.name + (axis.bipolar ? " bipolar " : " ") + valueText(position, axis);
    };
    return axisText(xAxis_, x_) + ", " + axisText(yAxis_, y_);
}

void CardXYPad::setBipolarMarks(float x, float y) {
    x = juce::jlimit(0.0f, 1.0f, x);
    y = juce::jlimit(0.0f, 1.0f, y);
    if (x == markX_ && y == markY_)
        return;
    markX_ = x;
    markY_ = y;
    repaint();
}

void CardXYPad::refreshTitle() {
    setTitle("XY pad " + spokenValues());
    setDescription("Drag, or use the arrow keys: left and right move " + xAxis_.name + ", up and down move " +
                   yAxis_.name + ". Shift moves in fine steps, also while dragging.");
}

juce::String CardXYPad::getTooltip() {
    return "XY pad: " + describe() + ". Drag, or use the arrow keys (Shift for fine)";
}

// The plot is the square the pad's width makes, inset so the ring at an edge is not clipped; the readout sits under it.
juce::Rectangle<float> CardXYPad::plateArea() const {
    const int strip = strips_ ? kStripHeight + kStripGap : 0;
    const float side = (float)std::min(getWidth(), getHeight() - kReadoutHeight - 2 * strip);
    return juce::Rectangle<float>(((float)getWidth() - side) * 0.5f, (float)strip, side, side);
}

// The ring's stroke runs inward from the plate's edge, so the plot stands in from it by the cursor's reach, the ring's
// thickness in this theme and a clear band: the cursor at 0 or 1 stays inside the focus ring in every theme.
juce::Rectangle<float> CardXYPad::plotArea() const {
    const float inset = morphplot::kCursorReach + focusRingThickness(synth::theme::themeOf(*this)) + kCursorRingClear;
    return plateArea().reduced(inset);
}

// Y runs upwards: a full Y is the top of the plot.
juce::Point<float> CardXYPad::pixelsFor(float x, float y) const {
    return morphplot::toPixels(plotArea(), {x, 1.0f - y});
}

void CardXYPad::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto plate = plateArea();
    morphplot::paintPlot(g, plate.reduced(0.5f), plotArea(), colors);
    paintZeroLines(g);
    morphplot::paintCursor(g, pixelsFor(x_, y_), 1.0f, colors);
    g.setColour(colors.textMuted);
    g.setFont(juce::Font(juce::FontOptions(10.0f)));
    const auto below = strips_ ? axisStripArea(false).getBottom() : (int)plate.getBottom();
    g.drawText(readoutText(), 0, below, getWidth(), kReadoutHeight, juce::Justification::centred, true);
    if (strips_) {
        paintAxisStrip(g, true);
        paintAxisStrip(g, false);
    }
}

// "Y (up arrow) name" or "X (right arrow) name": the letter in the text colour and bold, the rest muted, the name
// cut short before the chip.
void CardXYPad::paintAxisStrip(juce::Graphics& g, bool yAxis) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    auto area = axisStripArea(yAxis).withTrimmedRight(kChipRoom);
    const juce::String letter = yAxis ? "Y" : "X";
    const auto arrow = juce::CharPointer_UTF8(yAxis ? " \xe2\x86\x91 " : " \xe2\x86\x92 ");
    const juce::Font bold(juce::FontOptions(kStripFontHeight, juce::Font::bold));
    g.setFont(bold);
    g.setColour(colors.textPrimary);
    g.drawText(letter, area.removeFromLeft((int)std::ceil(juce::GlyphArrangement::getStringWidth(bold, letter))),
               juce::Justification::centredLeft, false);
    g.setFont(juce::Font(juce::FontOptions(kStripFontHeight)));
    g.setColour(colors.textMuted);
    g.drawText(juce::String(arrow) + (yAxis ? yAxis_ : xAxis_).name, area, juce::Justification::centredLeft, true);
}

// A bipolar axis's zero: a dashed line across the plot at its middle and a small "0" at the line's low end (the
// bottom for X, the left for Y), in the muted text colour, at the axis's mark opacity.
void CardXYPad::paintZeroLines(juce::Graphics& g) const {
    const auto plot = plotArea();
    const auto& colors = synth::theme::themeOf(*this).colors;
    const float dashes[] = {3.0f, 3.0f};
    g.setFont(juce::Font(juce::FontOptions(9.0f)));
    if (markX_ > 0.0f) {
        g.setColour(colors.textMuted.withMultipliedAlpha(markX_));
        const float x = plot.getCentreX();
        g.drawDashedLine({x, plot.getY(), x, plot.getBottom()}, dashes, 2, 1.0f);
        g.drawText("0", juce::Rectangle<float>(x + 2.0f, plot.getBottom() - 10.0f, 10.0f, 10.0f),
                   juce::Justification::centredLeft, false);
    }
    if (markY_ > 0.0f) {
        g.setColour(colors.textMuted.withMultipliedAlpha(markY_));
        const float y = plot.getCentreY();
        g.drawDashedLine({plot.getX(), y, plot.getRight(), y}, dashes, 2, 1.0f);
        g.drawText("0", juce::Rectangle<float>(plot.getX() + 1.0f, y - 11.0f, 10.0f, 10.0f),
                   juce::Justification::centredLeft, false);
    }
}

void CardXYPad::paintOverChildren(juce::Graphics& g) {
    paintFocusRing(g, plateArea(), *this, morphplot::kCornerRadius);
}

void CardXYPad::moveTo(float x, float y) {
    x = juce::jlimit(0.0f, 1.0f, x);
    y = juce::jlimit(0.0f, 1.0f, y);
    if (x == x_ && y == y_)
        return;
    setValues(x, y);
    if (onMoved)
        onMoved(x_, y_);
}

void CardXYPad::moveToPixels(juce::Point<float> pixels) {
    const auto unit = morphplot::toUnit(plotArea(), pixels);
    moveTo(unit.x, 1.0f - unit.y);
}

void CardXYPad::mouseDown(const juce::MouseEvent& e) {
    dragging_ = false;
    if (e.mods.isPopupMenu() || (refusesEdit && refusesEdit()))
        return;
    if (strips_ && !plateArea().contains(e.position))
        return; // a press on a strip or the readout is not a jump to the plot's edge
    dragging_ = true;
    fine_.begin(e.position);
    if (onGestureStart)
        onGestureStart();
    moveToPixels(e.position);
}

void CardXYPad::mouseDrag(const juce::MouseEvent& e) {
    if (dragging_)
        moveToPixels(fine_.advance(e)); // Shift slows the ring to a tenth of the pointer's travel
}

void CardXYPad::mouseUp(const juce::MouseEvent&) {
    if (!dragging_)
        return;
    dragging_ = false;
    if (onGestureEnd)
        onGestureEnd();
}

bool CardXYPad::nudge(const juce::KeyPress& key) {
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        return false;
    const float step = mods.isShiftDown() ? kFineStep : kStep;
    float dx = 0.0f;
    float dy = 0.0f;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey)
        dx = -step;
    else if (code == juce::KeyPress::rightKey)
        dx = step;
    else if (code == juce::KeyPress::upKey)
        dy = step;
    else if (code == juce::KeyPress::downKey)
        dy = -step;
    else
        return false;
    if (refusesEdit && refusesEdit())
        return true;
    if (onGestureStart)
        onGestureStart();
    moveTo(x_ + dx, y_ + dy);
    if (onGestureEnd)
        onGestureEnd();
    return true;
}

bool CardXYPad::keyPressed(const juce::KeyPress& key) { return nudge(key); }

} // namespace synth::ui
