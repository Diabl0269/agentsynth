// DrumHitLane: the bars, the one-drag ramp, the keyboard and the screen-reader text of every lane under the grid.

#include "DrumHitLane.h"
#include "DrumCellBorder.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/PointerState.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kValueTextPad = 2.0f;
constexpr float kValueTextHeight = 12.0f;
constexpr int kLabelledBarMinWidth = 16;
constexpr float kCentreLineAlpha = 0.35f;
constexpr std::int64_t kColourKey = -1;           // the row-colour cross-fade rides the bars' tween: x runs 1 to 0
constexpr std::int64_t kLeavingKeyBase = 1 << 20; // a bar that goes shrinks under this key plus its step
} // namespace

DrumHitLane::DrumHitLane(DrumLaneKind kind)
    : spec_(drumLaneSpec(kind)) {
    setComponentID(spec_.componentId);
    setTitle(spec_.name + " lane");
    setTooltip(spec_.tooltip);
    setWantsKeyboardFocus(true);
}

int DrumHitLane::baselineValue() const { return spec_.valueAtFraction(spec_.bipolar ? 0.5 : 0.0); }

juce::Colour DrumHitLane::resolved(juce::Colour rowColour) const {
    return rowColour.isTransparent() ? synth::theme::themeOf(*this).colors.accent : rowColour;
}

juce::Colour DrumHitLane::drawnBarColour() const {
    const float remaining = juce::jlimit(0.0f, 1.0f, valueTween_.drawnAt(kColourKey, {0.0f, 0.0f}).x);
    return resolved(colour_).interpolatedWith(resolved(prevColour_), remaining);
}

void DrumHitLane::setHits(std::vector<Hit> hits, const juce::String& rowName, juce::Colour colour, bool glide) {
    const int focusStep =
        focusedHit_ >= 0 && focusedHit_ < static_cast<int>(hits_.size()) ? hits_[(size_t)focusedHit_].step : 0;
    for (const auto& gone : leaving_)
        valueTween_.erase(kLeavingKeyBase + gone.step);
    leaving_.clear();
    // Another row hands the lane other hits: bars that kept their step ease to the new value, a new bar grows from the
    // baseline, a bar that went shrinks to it, and the colour cross-fades. Within the same row only an undo, a redo
    // or an accent toggle eases a changed bar; any other change (a live drag, a hit that came or went) lands at once.
    const bool rowSwitch = !rowName_.isEmpty() && rowName_ != rowName;
    const auto drawnValue = [&](const Hit& hit) {
        return valueTween_.drawnAt(hit.step, {static_cast<float>(hit.value), 0.0f});
    };
    const auto base = juce::Point<float>{static_cast<float>(baselineValue()), 0.0f};
    for (const auto& hit : hits_) {
        const auto now = std::find_if(hits.begin(), hits.end(), [&](const Hit& h) { return h.step == hit.step; });
        if (now == hits.end()) {
            if (rowSwitch) {
                const auto from = drawnValue(hit);
                valueTween_.erase(hit.step);
                valueTween_.retarget(kLeavingKeyBase + hit.step, from, base);
                leaving_.push_back(hit);
            } else {
                valueTween_.erase(hit.step);
            }
        } else if (now->value != hit.value || rowSwitch) {
            if (glide || rowSwitch)
                valueTween_.retarget(hit.step, drawnValue(hit), {static_cast<float>(now->value), 0.0f}, true);
            else
                valueTween_.erase(hit.step);
        }
    }
    if (rowSwitch) {
        for (const auto& hit : hits)
            if (std::none_of(hits_.begin(), hits_.end(), [&](const Hit& h) { return h.step == hit.step; }))
                valueTween_.retarget(hit.step, base, {static_cast<float>(hit.value), 0.0f}, true);
        if (resolved(colour) != resolved(colour_)) {
            prevColour_ = drawnBarColour();
            valueTween_.retarget(kColourKey, {1.0f, 0.0f}, {0.0f, 0.0f});
        }
    }
    hits_ = std::move(hits);
    preview_.clear();
    rowName_ = rowName;
    colour_ = colour;
    // Keep the keyboard on the same step; when it is gone, on the nearest hit after it.
    focusedHit_ = hits_.empty() ? -1 : static_cast<int>(hits_.size()) - 1;
    for (size_t i = 0; i < hits_.size(); ++i)
        if (hits_[i].step >= focusStep) {
            focusedHit_ = static_cast<int>(i);
            break;
        }
    repaint();
}

void DrumHitLane::setFocusedHit(int index) {
    focusedHit_ = hits_.empty() ? -1 : juce::jlimit(0, static_cast<int>(hits_.size()) - 1, index);
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    repaint();
}

int DrumHitLane::valueOf(int index) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()))
        return 0;
    return preview_.size() == hits_.size() ? preview_[(size_t)index] : hits_[(size_t)index].value;
}

juce::Rectangle<int> DrumHitLane::barsArea() const {
    return getLocalBounds().withTrimmedLeft(mapping_.gutterWidth).reduced(0, kBarInsetPx);
}

// A bar is at least a pixel tall whatever its value (a chance of 0 or no repeat still has a bar to see and focus). A
// bipolar lane draws from its centre line: up for a positive value, down for a negative one.
juce::Rectangle<int> DrumHitLane::barBounds(int index) const { return barFor(index, valueOf(index)); }

// The bar of a hit as an undo's glide draws it: the same bar, at the drawn value. A live drag's preview wins.
juce::Rectangle<int> DrumHitLane::drawnBarBounds(int index) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()))
        return {};
    if (preview_.size() == hits_.size())
        return barBounds(index);
    const auto& hit = hits_[(size_t)index];
    return barFor(index, static_cast<double>(valueTween_.drawnAt(hit.step, {static_cast<float>(hit.value), 0.0f}).x));
}

float DrumHitLane::barAlpha(int index) const {
    return index < 0 || index >= static_cast<int>(hits_.size()) ? 1.0f
                                                                : valueTween_.alphaFor(hits_[(size_t)index].step);
}

juce::Rectangle<int> DrumHitLane::barFor(int index, double value) const {
    if (index < 0 || index >= static_cast<int>(hits_.size()))
        return {};
    return barForStep(hits_[(size_t)index].step, value);
}

juce::Rectangle<int> DrumHitLane::barForStep(int step, double value) const {
    if (!mapping_.stepRange)
        return {};
    const auto area = barsArea();
    const auto range = mapping_.stepRange(step);
    const double fraction = spec_.fractionOf(value);
    const double span = static_cast<double>(area.getHeight());
    int top = 0, height = 1;
    if (spec_.bipolar) {
        const int centre = area.getCentreY();
        const int extent = static_cast<int>(std::lround(std::abs(fraction - 0.5) * span));
        height = std::max(1, extent);
        top = fraction >= 0.5 ? centre - height : centre;
    } else {
        height = std::max(1, static_cast<int>(std::lround(span * fraction)));
        top = area.getBottom() - height;
    }
    const int inset = std::min(2, std::max(0, (range.getLength() - 1) / 2));
    return {range.getStart() + inset, top, std::max(1, range.getLength() - 2 * inset), height};
}

//==============================================================================
void DrumHitLane::paintGutter(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.fillAll(theme.colors.bg1);
    g.setColour(theme.colors.surface);
    g.fillRect(0, 0, mapping_.gutterWidth, getHeight());
    g.setColour(theme.colors.border);
    g.drawHorizontalLine(0, 0.0f, static_cast<float>(getWidth()));
    g.drawVerticalLine(mapping_.gutterWidth - 1, 0.0f, static_cast<float>(getHeight()));
    g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain));
    g.setColour(theme.colors.textPrimary);
    g.drawText(spec_.name, juce::Rectangle<int>(8, 0, mapping_.gutterWidth - 12, getHeight()),
               juce::Justification::centredLeft, true);
}

void DrumHitLane::paintBar(juce::Graphics& g, int index) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bar = drawnBarBounds(index);
    if (bar.isEmpty())
        return;
    g.setColour(drawnBarColour().withMultipliedAlpha(barAlpha(index)));
    g.fillRoundedRectangle(bar.toFloat(), theme.metrics.cornerRadiusSmall);
    // The value reads on hover or while the bar is being set: a bar this narrow has no room for it otherwise. A
    // discrete lane (Repeat, Condition) labels every bar wide enough, since its value is a word.
    const bool hovered = isMouseOver(true) && bar.contains(synth::ui::pointerIn(*this));
    if (!dragging_ && !hovered && !(spec_.isDiscrete() && bar.getWidth() >= kLabelledBarMinWidth))
        return;
    g.setColour(theme.colors.textPrimary);
    const float y = std::max(0.0f, static_cast<float>(bar.getY()) - kValueTextHeight - kValueTextPad);
    g.drawText(spec_.textOf(valueOf(index)),
               juce::Rectangle<float>(static_cast<float>(bar.getX()) - 8.0f, y,
                                      static_cast<float>(bar.getWidth()) + 16.0f, kValueTextHeight),
               juce::Justification::centred, false);
}

// A bar of the row just left shrinks to the baseline and fades with its height; once the glide ends (or never ran) it
// is gone.
void DrumHitLane::paintLeavingBars(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const int base = baselineValue();
    for (const auto& hit : leaving_) {
        const double drawn =
            static_cast<double>(valueTween_.drawnAt(kLeavingKeyBase + hit.step, {static_cast<float>(base), 0.0f}).x);
        const double span = static_cast<double>(hit.value - base);
        const double left = span == 0.0 ? 0.0 : juce::jlimit(0.0, 1.0, (drawn - base) / span);
        if (left <= 0.0 || !mapping_.stepRange)
            continue;
        const auto bar = barForStep(hit.step, drawn);
        g.setColour(resolved(prevColour_).withMultipliedAlpha(static_cast<float>(left)));
        g.fillRoundedRectangle(bar.toFloat(), theme.metrics.cornerRadiusSmall);
    }
}

void DrumHitLane::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    paintGutter(g);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(getLocalBounds().withTrimmedLeft(mapping_.gutterWidth));
        if (spec_.bipolar) {
            g.setColour(theme.colors.textMuted.withAlpha(kCentreLineAlpha));
            g.drawHorizontalLine(barsArea().getCentreY(), static_cast<float>(mapping_.gutterWidth),
                                 static_cast<float>(getWidth()));
        }
        g.setFont(juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value - 1.0f, juce::Font::plain));
        paintLeavingBars(g);
        for (int i = 0; i < static_cast<int>(hits_.size()); ++i)
            paintBar(g, i);
    }
    if (showsFocusRing(*this) && focusedHit_ >= 0) {
        const auto bar = drawnBarBounds(focusedHit_);
        if (!bar.isEmpty())
            drumcell::strokeFocusRing(g, theme, bar.toFloat(), theme.metrics.cornerRadiusSmall);
    }
}

//==============================================================================
int DrumHitLane::valueAtY(int y) const {
    const auto area = barsArea();
    return spec_.valueAtFraction(static_cast<double>(area.getBottom() - y) / std::max(1, area.getHeight()));
}

// A hit takes the straight line between two pointer samples (in height, so a discrete lane steps through its options)
// at its column's centre when the pointer crosses it. A hit the pointer only rests on (a press, or the end of a drag
// short of its centre) takes the pointer's height for now, until a later crossing sets it exactly.
void DrumHitLane::applyPoint(int x, int y) {
    if (preview_.size() != hits_.size()) {
        preview_.clear();
        crossed_.assign(hits_.size(), 0);
        for (const auto& hit : hits_)
            preview_.push_back(hit.value);
    }
    const int fromX = dragging_ ? lastX_ : x;
    const int lo = std::min(fromX, x);
    const int hi = std::max(fromX, x);
    for (size_t i = 0; i < hits_.size(); ++i) {
        const auto range = mapping_.stepRange(hits_[i].step);
        const double centre = static_cast<double>(range.getStart() + range.getEnd()) * 0.5;
        if (dragging_ && centre >= lo && centre <= hi) {
            const double t = hi == lo ? 1.0 : (centre - fromX) / (x - fromX);
            preview_[i] = valueAtY(static_cast<int>(std::lround(lastY_ + (y - lastY_) * t)));
            crossed_[i] = 1;
        } else if (!crossed_[i] && range.getStart() <= x && x < range.getEnd()) {
            preview_[i] = valueAtY(y);
        }
    }
    lastX_ = x;
    lastY_ = y;
    dragging_ = true;
    repaint();
}

void DrumHitLane::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    if (e.mods.isPopupMenu() || hits_.empty() || e.x < mapping_.gutterWidth)
        return;
    dragging_ = false;
    applyPoint(e.x, e.y);
}

void DrumHitLane::mouseDrag(const juce::MouseEvent& e) {
    if (!dragging_)
        return;
    applyPoint(std::max(e.x, mapping_.gutterWidth), e.y);
    if (mapping_.onDragAt)
        mapping_.onDragAt(e.getPosition(), e.getMouseDownPosition());
}

// The last sample is a pixel on the columns, so it moves with them; the line from there to the still pointer then
// crosses exactly the hits that scrolled in under it.
void DrumHitLane::followScroll(int movedPx, juce::Point<int> pointer) {
    if (!dragging_ || movedPx == 0)
        return;
    lastX_ -= movedPx;
    applyPoint(std::max(pointer.x, mapping_.gutterWidth), pointer.y);
}

void DrumHitLane::mouseUp(const juce::MouseEvent&) { endGesture(true); }

void DrumHitLane::endGesture(bool commit) {
    if (!dragging_)
        return;
    dragging_ = false;
    if (mapping_.onDragEnd)
        mapping_.onDragEnd();
    std::vector<Hit> changed;
    for (size_t i = 0; i < hits_.size() && i < preview_.size(); ++i)
        if (preview_[i] != hits_[i].value)
            changed.push_back({hits_[i].step, preview_[i]});
    if (!commit)
        preview_.clear();
    repaint();
    if (commit && !changed.empty() && onCommit)
        onCommit(changed); // the owner rewrites the notes and hands the lane its hits back
    preview_.clear();
}

//==============================================================================
bool DrumHitLane::keyPressed(const juce::KeyPress& key) {
    // Esc mid-drag drops the ramp (nothing written) instead of reaching the drum machine, which would close.
    if (key == juce::KeyPress::escapeKey && dragging_) {
        endGesture(false);
        return true;
    }
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown() || hits_.empty())
        return false;
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) {
        setFocusedHit(focusedHit_ + (code == juce::KeyPress::rightKey ? 1 : -1));
        return true;
    }
    if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey)
        return false;
    if (focusedHit_ < 0)
        return true;
    const int steps = (mods.isShiftDown() ? spec_.shiftStep : spec_.keyStep) * (code == juce::KeyPress::upKey ? 1 : -1);
    const auto& hit = hits_[(size_t)focusedHit_];
    const int next = spec_.stepped(hit.value, steps);
    if (next != hit.value && onCommit)
        onCommit({Hit{hit.step, next}});
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
    return true;
}

juce::String DrumHitLane::getAccessibilityValueText() const {
    if (focusedHit_ < 0 || focusedHit_ >= static_cast<int>(hits_.size()))
        return rowName_ + ", no hits";
    const auto& hit = hits_[(size_t)focusedHit_];
    return rowName_ + ", step " + juce::String(hit.step + 1) + ", " + spec_.word + " " + spec_.textOf(hit.value);
}

void DrumHitLane::focusGained(FocusChangeType) {
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void DrumHitLane::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> DrumHitLane::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

} // namespace synth::ui
