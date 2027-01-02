// DrumPatternRow.cpp -- the pattern slots: the light that moves from slot to slot by a cross-fade, the roving keyboard
// focus behind the row's one Tab stop, and what a screen reader says.
#include "DrumPatternRow.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::ui {

namespace {
constexpr double kLitMs = 120.0;
constexpr double kReducedLitMs = 80.0;
constexpr float kFontHeight = 12.0f;
constexpr float kMinInkContrast = 4.5f;
} // namespace

DrumPatternRow::DrumPatternRow() {
    setTitle("Pattern");
    setTooltip("Pick a pattern: Left and Right move, Return picks. It starts when the playing one ends");
    setWantsKeyboardFocus(true);
}

DrumPatternRow::~DrumPatternRow() { litAnim_.stop(vblank_); }

void DrumPatternRow::setState(int picked, int playing, int filledMask) {
    if (playing != playing_ || filledMask != filled_) {
        playing_ = playing;
        filled_ = filledMask;
        repaint();
    }
    if (picked == picked_)
        return;
    leaving_ = picked_;
    picked_ = picked;
    if (!hasKeyboardFocus(false))
        focused_ = picked;
    litAnim_.stop(vblank_);
    const auto land = [this] {
        lit_ = 1.0f;
        leaving_ = -1;
        repaint();
    };
    if (!FadeVisibility::canAnimateIn(this)) {
        land();
        return;
    }
    lit_ = 0.0f;
    litAnim_.start(
        vblank_, motionMs(kLitMs, kReducedLitMs), [](float t) { return t; },
        [this](float t) {
            lit_ = t;
            repaint();
        },
        land);
}

juce::Rectangle<int> DrumPatternRow::slotBounds(int slot) const noexcept {
    return {slot * (kSlotSize + kSlotGap), (getHeight() - kSlotSize) / 2, kSlotSize, kSlotSize};
}

int DrumPatternRow::slotAt(juce::Point<int> p) const noexcept {
    for (int i = 0; i < kSlots; ++i)
        if (slotBounds(i).contains(p))
            return i;
    return -1;
}

juce::String DrumPatternRow::describe(int slot) const {
    juce::String text = "Pattern " + juce::String(slot + 1);
    if (slot == picked_)
        text << ", picked";
    if (slot == playing_)
        text << ", playing";
    if ((filled_ & (1 << slot)) == 0)
        text << ", empty";
    return text;
}

juce::String DrumPatternRow::getTooltip() {
    const int slot = isMouseOver(true) ? slotAt(pointerIn(*this)) : -1;
    return slot >= 0 ? describe(slot) : juce::SettableTooltipClient::getTooltip();
}

void DrumPatternRow::paint(juce::Graphics& g) {
    const auto& look = theme::themeOf(*this);
    const auto& c = look.colors;
    const float radius = look.metrics.cornerRadiusSmall;
    g.setFont(theme::AppLookAndFeel::uiSemiBoldFont(kFontHeight));
    for (int i = 0; i < kSlots; ++i) {
        const auto full = slotBounds(i).toFloat();
        const float lit = i == picked_ ? lit_ : i == leaving_ ? 1.0f - lit_ : 0.0f;
        const bool ringed = i == focused_ && showsFocusRing(*this);
        const auto area = ringed && lit > 0.0f ? full.reduced(focusFillInset(*this, look)) : full;
        const bool holdsHits = (filled_ & (1 << i)) != 0;
        auto fill = holdsHits ? c.surfaceHi : c.surfaceHi.withMultipliedAlpha(0.0f);
        if (i == hovered_)
            fill = c.surfaceHi.brighter(0.15f);
        fill = fill.interpolatedWith(c.accent, lit);
        g.setColour(fill);
        g.fillRoundedRectangle(area, radius);
        g.setColour(i == playing_ ? c.accent : synth::theme::controlEdge(c, c.surfaceHi));
        g.drawRoundedRectangle(area.reduced(0.5f), radius, i == playing_ ? 1.5f : 1.0f);
        const auto rest = holdsHits ? c.textPrimary : c.textMuted;
        g.setColour(rest.interpolatedWith(readableOn(c.bg0, c.accent, kMinInkContrast), lit));
        g.drawText(juce::String(i + 1), full, juce::Justification::centred);
        if (ringed)
            paintFocusRingAlways(g, full, *this, radius);
    }
}

void DrumPatternRow::mouseDown(const juce::MouseEvent& e) {
    const int slot = slotAt(e.getPosition());
    if (slot < 0)
        return;
    focused_ = slot;
    repaint();
    if (!e.mods.isPopupMenu() && onPick)
        onPick(slot);
}

void DrumPatternRow::mouseMove(const juce::MouseEvent& e) {
    const int slot = slotAt(e.getPosition());
    if (slot != hovered_) {
        hovered_ = slot;
        repaint();
    }
}

void DrumPatternRow::mouseExit(const juce::MouseEvent&) {
    if (hovered_ >= 0) {
        hovered_ = -1;
        repaint();
    }
}

void DrumPatternRow::moveTo(int slot) {
    focused_ = juce::jlimit(0, kSlots - 1, slot);
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

bool DrumPatternRow::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey)
        moveTo(focused_ - 1);
    else if (code == juce::KeyPress::rightKey)
        moveTo(focused_ + 1);
    else if (code == juce::KeyPress::homeKey)
        moveTo(0);
    else if (code == juce::KeyPress::endKey)
        moveTo(kSlots - 1);
    else if (code == juce::KeyPress::returnKey) { // Space stays the song's play key
        if (onPick)
            onPick(focused_);
    } else
        return false;
    return true;
}

void DrumPatternRow::focusGained(FocusChangeType) { repaint(); }
void DrumPatternRow::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> DrumPatternRow::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return describe(focused_); });
}

} // namespace synth::ui
