// EQBandChip.cpp -- see EQBandChip.h.

#include "EQBandChip.h"

#include "EQBandKinds.h"
#include "Modules/FX/ParametricEQ/ParametricEQBandTypes.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusStepWithin.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <cmath>
#include <utility>

namespace synth::ui {

namespace {
constexpr int kChipPad = 10;
constexpr float kOffAlpha = 0.4f;
constexpr float kGlyphW = 14.0f;
constexpr float kGlyphH = 10.0f;
constexpr int kNumberGap = 4;
constexpr float kChipFont = 11.0f;
// The open part: a divider kDividerGap after the glyph, then the power and headphones slots, each kSlot wide, and the
// chip's right edge kOpenPad after them. Both icons are kIcon square and centred on the chip's midline, as the number
// and the glyph are.
constexpr int kDividerGap = 8;
constexpr int kSlot = 18;
constexpr int kSlotGap = 2;
constexpr int kOpenPad = 6;
constexpr float kIcon = 12.0f;
// Both icons carry their weight low (the power ring's bottom, the headphone cups), so centred by their box they read as
// sitting low: they are drawn this much higher, which balances their mass on the midline at 1x and 2x.
constexpr float kIconLift = 0.6f;
// Hover and press thicken the icon's stroke instead of filling a circle behind it, so no ring or disc appears.
constexpr float kHoverStroke = 1.2f;
constexpr float kDownStroke = 1.35f;
} // namespace

EQChipIconButton::EQChipIconButton(const juce::String& name)
    : RightClickSafeButton<juce::Button>(name) {
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

// Option+arrows step on from here like from any control. The chip under it would hand them to the curve, where
// Option+arrows move the band's dot, so the chip is told to let this one pass on to the card or window above it.
bool EQChipIconButton::keyPressed(const juce::KeyPress& key) {
    if (synth::ui::optionStepDirection(key, this) != 0) {
        if (auto* chip = dynamic_cast<EQBandChip*>(getParentComponent()))
            chip->passNextKeyOn();
        return false;
    }
    return RightClickSafeButton<juce::Button>::keyPressed(key);
}

// A set tooltip (which a MIDI mapping extends) wins over the live one.
juce::String EQChipIconButton::getTooltip() {
    const auto set = juce::Button::getTooltip();
    return set.isNotEmpty() || !liveTooltip ? set : liveTooltip();
}

// The chip under it paints the icon (thicker while this is hovered or pressed); this adds only the focus ring, so
// nothing shifts when it moves on.
void EQChipIconButton::paintButton(juce::Graphics& g, bool, bool) {
    paintFocusRing(g, getLocalBounds().toFloat(), *this, (float)getHeight() * 0.5f);
}

EQChipDeleteCross::EQChipDeleteCross()
    : juce::Button("Delete band") {
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Delete this band (Delete or Backspace)");
}

// Hover and press thicken the stroke, as the icons inside the chip do; nothing fills behind them.
void EQChipDeleteCross::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto disc = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(colors.surface);
    g.fillEllipse(disc);
    g.setColour(colors.textMuted);
    g.drawEllipse(disc, 1.0f);
    paintCrossGlyph(g, disc.reduced(3.0f), colors.textPrimary, down ? 1.35f : over ? 1.2f : 1.0f);
}

// A double-click's second press must not delete the band that has just taken this place.
void EQChipDeleteCross::mouseDown(const juce::MouseEvent& e) {
    repeatClick_ = e.getNumberOfClicks() > 1;
    juce::Button::mouseDown(e);
}

void EQChipDeleteCross::clicked() {
    if (!std::exchange(repeatClick_, false) && onDelete)
        onDelete();
}

EQBandChip::EQBandChip(int band)
    : juce::Button("Band")
    , band_(band)
    , type_(synth::eq::BandType::Peak)
    , fromType_(synth::eq::BandType::Peak) {
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    glyphFade_.snapTo(true);
}

void EQBandChip::setContent(const juce::String& label, synth::eq::BandType type, bool on, bool selected, bool soloed) {
    if (label == label_ && type == type_ && on == on_ && selected == getToggleState() && soloed == soloed_)
        return;
    if (type != type_ && !label_.isEmpty()) { // the old glyph fades out as the new one fades in
        fromType_ = type_;
        glyphFade_.snapTo(false);
        glyphFade_.setShown(true);
    }
    label_ = label;
    type_ = type;
    on_ = on;
    soloed_ = soloed;
    setToggleState(selected, juce::dontSendNotification);
    repaint();
}

float EQBandChip::numberWidth() const {
    return (float)juce::GlyphArrangement::getStringWidthInt(juce::Font(kChipFont), numberText());
}

int EQBandChip::closedWidth() const {
    if (band_ < 0)
        return juce::GlyphArrangement::getStringWidthInt(juce::Font(kChipFont), label_) + 2 * kChipPad;
    return (int)numberWidth() + kNumberGap + (int)kGlyphW + 2 * kChipPad;
}

int EQBandChip::openWidth() const {
    if (band_ < 0)
        return closedWidth();
    return closedWidth() - kChipPad + kDividerGap + 1 + 2 * kSlot + kSlotGap + kOpenPad;
}

int EQBandChip::idealWidth() const { return getToggleState() ? openWidth() : closedWidth(); }

float EQBandChip::openness() const {
    const int closed = closedWidth();
    const int open = openWidth();
    if (open <= closed)
        return 0.0f;
    return juce::jlimit(0.0f, 1.0f, (float)(getWidth() - closed) / (float)(open - closed));
}

// The number and glyph keep their place from the left edge whether the chip is open or not, so opening only adds to
// the right; closed, that place is the chip's centre.
juce::Rectangle<float> EQBandChip::glyphArea() const {
    const float x = (float)kChipPad + numberWidth() + (float)kNumberGap;
    return juce::Rectangle<float>(kGlyphW, kGlyphH).withCentre({x + kGlyphW * 0.5f, (float)getHeight() * 0.5f});
}

juce::Rectangle<int> EQBandChip::powerSlot() const {
    const int x = closedWidth() - kChipPad + kDividerGap + 1 + kSlotGap;
    return {x, (getHeight() - kSlot) / 2, kSlot, kSlot};
}

juce::Rectangle<int> EQBandChip::soloSlot() const { return powerSlot().translated(kSlot + kSlotGap, 0); }

juce::Rectangle<float> EQBandChip::powerIconArea() const {
    return juce::Rectangle<float>(kIcon, kIcon)
        .withCentre(powerSlot().toFloat().getCentre())
        .translated(0.0f, -kIconLift);
}

juce::Rectangle<float> EQBandChip::soloIconArea() const {
    return juce::Rectangle<float>(kIcon, kIcon)
        .withCentre(soloSlot().toFloat().getCentre())
        .translated(0.0f, -kIconLift);
}

void EQBandChip::host(juce::Component* power, juce::Component* solo) {
    for (auto* c : {power_, solo_})
        if (c != nullptr && c != power && c != solo && c->getParentComponent() == this)
            removeChildComponent(c);
    power_ = power;
    solo_ = solo;
    for (auto* c : {power_, solo_})
        if (c != nullptr && c->getParentComponent() != this)
            addAndMakeVisible(c);
    resized();
}

void EQBandChip::resized() {
    if (power_ != nullptr)
        power_->setBounds(powerSlot());
    if (solo_ != nullptr)
        solo_->setBounds(soloSlot());
}

void EQBandChip::setCornerBadge(bool badge) {
    if (badge == badge_)
        return;
    badge_ = badge;
    repaint();
}

// A selected chip's accent edge would swallow the ring: while the ring shows, the chip steps in from it.
juce::Rectangle<float> EQBandChip::bodyArea() const {
    const float inset = getToggleState() ? focusFillInset(*this, synth::theme::themeOf(*this)) : 0.0f;
    return getLocalBounds().toFloat().reduced(juce::jmax(1.0f, inset));
}

// The pill's top-right corner is a quarter circle of radius half its height; its 45 degree point is on the outline, so
// half the dot lies over the chip and half over the card.
juce::Point<float> EQBandChip::badgeCentre() const {
    const auto area = bodyArea();
    const float radius = area.getHeight() * 0.5f;
    const juce::Point<float> corner{area.getRight() - radius, area.getY() + radius};
    constexpr float kDiagonal = 0.70710678f;
    return corner + juce::Point<float>(radius * kDiagonal, -radius * kDiagonal);
}

namespace {
constexpr float kDashOn = 3.0f;
constexpr float kDashOff = 2.5f;
} // namespace

std::pair<float, float> eqChipDashPattern(float outlineLength) {
    const float period = kDashOn + kDashOff;
    const float periods = juce::jmax(1.0f, std::round(outlineLength / period));
    const float scale = outlineLength / (periods * period);
    return {kDashOn * scale, kDashOff * scale};
}

// Off: the body at kOffAlpha with a dashed outline, selected or not, so an off band reads as off wherever it is.
void EQBandChip::paintBody(juce::Graphics& g, bool over, float alpha) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    const bool selected = getToggleState();
    const auto area = bodyArea();
    const float radius = area.getHeight() * 0.5f;
    const auto tint = band_ < 0 ? colors.textMuted : eqBandKindColour(colors, eqBandKindOf(type_));
    g.setColour(tint.withAlpha((selected ? 1.0f : over ? 0.34f : 0.22f) * alpha));
    g.fillRoundedRectangle(area, radius);
    const auto edge = (selected ? colors.accent : tint.withAlpha(0.7f)).withMultipliedAlpha(on_ ? 1.0f : 0.9f);
    const float thickness = selected ? 2.0f : 1.0f;
    g.setColour(edge);
    if (on_ || band_ < 0) {
        g.drawRoundedRectangle(area, radius, thickness);
    } else {
        juce::Path outline;
        outline.addRoundedRectangle(area, radius);
        juce::Path dashed;
        const auto [dashOn, dashOff] = eqChipDashPattern(outline.getLength());
        const float dashes[] = {dashOn, dashOff};
        juce::PathStrokeType(thickness).createDashedStroke(dashed, outline, dashes, 2);
        g.fillPath(dashed);
    }
    // A cable's dot lands on the corner (the cable layer draws it over this): a disc of the card's colour, a little
    // wider than the dot, cuts a clean gap in the outline around it.
    if (badge_) {
        constexpr float kGap = 1.2f;
        g.setColour(colors.surface);
        g.fillEllipse(juce::Rectangle<float>(kBadgeDotDiameter + 2.0f * kGap, kBadgeDotDiameter + 2.0f * kGap)
                          .withCentre(badgeCentre()));
    }
}

// The power icon is lit while the band is on; the headphones take the solo colour while the band is soloed, over a
// stroke of the chip's ink so the yellow reads on every kind colour.
void EQBandChip::paintIcons(juce::Graphics& g, juce::Colour ink) {
    const float open = openness();
    if (open <= 0.0f)
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const float fade = juce::jlimit(0.0f, 1.0f, (open - 0.35f) / 0.65f); // the icons follow the edge in
    const auto glyph = glyphArea();
    const float dividerX = glyph.getRight() + (float)kDividerGap;
    g.setColour(ink.withMultipliedAlpha(0.35f * fade));
    g.drawLine(dividerX, (float)getHeight() * 0.5f - 6.0f, dividerX, (float)getHeight() * 0.5f + 6.0f, 1.0f);
    const auto stroke = [](const juce::Component* button) {
        if (auto* b = dynamic_cast<const juce::Button*>(button))
            return b->isDown() ? kDownStroke : b->isOver() ? kHoverStroke : 1.0f;
        return 1.0f;
    };
    const float powerStroke = stroke(power_);
    const float soloStroke = stroke(solo_);
    paintPowerGlyph(g, powerIconArea(), ink.withMultipliedAlpha(fade * (on_ ? 1.0f : 0.75f)), powerStroke);
    if (soloed_) {
        paintHeadphonesGlyph(g, soloIconArea(), ink.withMultipliedAlpha(fade), 2.4f * soloStroke);
        paintHeadphonesGlyph(g, soloIconArea(), colors.trackSoloOn.withMultipliedAlpha(fade), soloStroke);
    } else {
        paintHeadphonesGlyph(g, soloIconArea(), ink.withMultipliedAlpha(fade * (on_ ? 1.0f : 0.5f)), soloStroke);
    }
}

void EQBandChip::paintButton(juce::Graphics& g, bool over, bool) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const bool selected = getToggleState();
    const float alpha = on_ || band_ < 0 ? 1.0f : kOffAlpha;
    paintBody(g, over, alpha);
    // An off chip that is selected keeps full-strength ink, so its open buttons stay readable.
    const auto ink = (selected ? eqBandKindInk(colors) : colors.textPrimary)
                         .withMultipliedAlpha(on_ || band_ < 0 ? 1.0f
                                              : selected       ? 0.8f
                                                               : 0.55f);
    g.setColour(ink);
    g.setFont(juce::Font(kChipFont));
    if (band_ < 0) {
        g.drawText(label_, getLocalBounds(), juce::Justification::centred, false);
    } else {
        g.drawText(numberText(), juce::Rectangle<float>((float)kChipPad, 0.0f, numberWidth(), (float)getHeight()),
                   juce::Justification::centredLeft, false);
        const float fade = glyphFade_.value();
        const bool typeOpen = typeHover_ && getToggleState();
        const float typeStroke = !typeOpen ? 1.0f : isDown() ? kDownStroke : kHoverStroke;
        if (fade < 1.0f)
            paintEqBandTypeGlyph(g, glyphArea(), ink.withMultipliedAlpha(1.0f - fade), fromType_, typeStroke);
        paintEqBandTypeGlyph(g, glyphArea(), ink.withMultipliedAlpha(fade), type_, typeStroke);
        paintIcons(g, ink);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, (float)getHeight() * 0.5f);
}

void EQBandChip::mouseEnter(const juce::MouseEvent& e) {
    juce::Button::mouseEnter(e);
    if (onHover)
        onHover(true);
}

void EQBandChip::mouseExit(const juce::MouseEvent& e) {
    juce::Button::mouseExit(e);
    setTypeHover(false);
    if (onHover)
        onHover(false);
}

// The open chip is three click targets: its number and glyph (the type menu), power and headphones. The first shows its
// hover the way the two buttons do, by thickening its glyph; a closed chip keeps its whole-chip hover.
void EQBandChip::mouseMove(const juce::MouseEvent& e) {
    juce::Button::mouseMove(e);
    setTypeHover(band_ >= 0 && getToggleState() && openness() >= 1.0f && typeSegment().contains(e.position));
}

void EQBandChip::setTypeHover(bool hover) {
    if (hover == typeHover_)
        return;
    typeHover_ = hover;
    repaint();
}

// The open chip's left part, up to the divider: the number and the glyph.
juce::Rectangle<float> EQBandChip::typeSegment() const {
    return {0.0f, 0.0f, glyphArea().getRight() + (float)kDividerGap, (float)getHeight()};
}

void EQBandChip::mouseDown(const juce::MouseEvent& e) {
    pressAt_ = e.getPosition();
    pressedByPointer_ = !e.mods.isPopupMenu();
    juce::Button::mouseDown(e);
    if (e.mods.isPopupMenu() && onContextMenu)
        onContextMenu();
}

void EQBandChip::focusGained(FocusChangeType cause) {
    juce::Button::focusGained(cause);
    if (onFocusChanged)
        onFocusChanged();
}

void EQBandChip::focusLost(FocusChangeType cause) {
    juce::Button::focusLost(cause);
    if (onFocusChanged)
        onFocusChanged();
}

void EQBandChip::focusOfChildComponentChanged(FocusChangeType) {
    if (onFocusChanged)
        onFocusChanged();
}

juce::String EQBandChip::getTooltip() { return liveTooltip ? liveTooltip() : juce::Button::getTooltip(); }

// Every press (a click, Space, the screen reader's press) lands here; onClick is never set on a chip, so a press does
// one thing: Return on a band's chip is the curve's Return (on/off), an Alt-click switches the band, a click on an open
// chip's glyph opens the type menu, anything else selects.
void EQBandChip::clicked(const juce::ModifierKeys& mods) {
    const bool byReturn = std::exchange(pressedByReturn_, false);
    if (band_ >= 0 && byReturn && onOtherKey)
        onOtherKey(juce::KeyPress(juce::KeyPress::returnKey));
    else if (band_ >= 0 && mods.isAltDown() && onAltClick)
        onAltClick();
    else if (band_ >= 0 && pressedByPointer_ && getToggleState() && openness() >= 1.0f && onGlyphClick &&
             typeSegment().contains(pressAt_.toFloat()))
        onGlyphClick();
    else if (onPress)
        onPress();
    pressedByPointer_ = false;
}

// Left/Right walk the chips; Up/Down are the strip's ArrowKeyNavigation. Return is a click like any button's, so
// whatever watches the click sees it; clicked() turns it into the curve's Return (on/off) on a band's chip. Space
// presses.
bool EQBandChip::keyPressed(const juce::KeyPress& key) {
    if (std::exchange(passKeyOn_, false))
        return false;
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey) {
        if (onArrow)
            onArrow(key == juce::KeyPress::rightKey);
        else
            moveKeyboardFocusToSibling(key == juce::KeyPress::rightKey);
        return true;
    }
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey) {
        if (onDelete)
            onDelete();
        return true;
    }
    if (key == juce::KeyPress::returnKey && key.getModifiers().withoutMouseButtons() == juce::ModifierKeys()) {
        // At once, not Button::triggerClick's posted click, so the key's effect is there when the key returns.
        pressedByReturn_ = true;
        clicked(juce::ModifierKeys());
        if (onClick)
            onClick();
        return true;
    }
    if (onOtherKey && onOtherKey(key))
        return true;
    return juce::Button::keyPressed(key);
}

bool EQBandChip::keyStateChanged(bool isKeyDown) {
    if (onKeyState)
        onKeyState(isKeyDown);
    return juce::Button::keyStateChanged(isKeyDown);
}

} // namespace synth::ui
