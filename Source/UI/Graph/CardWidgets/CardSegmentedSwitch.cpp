// CardSegmentedSwitch.cpp -- a choice as joined segments: selection, keys, clicks and the accessibility
// tree (a group of radio buttons). The segments are plain TextButtons with connected edges, so they
// draw exactly like the ADSR MS|BPM switch; they take no clicks or focus themselves, the switch does.
#include "CardSegmentedSwitch.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/TooltipHelpHandler.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/IconGlyphs.h"
#include "UI/Theme/ReadableText.h"

#include <limits>

namespace synth::ui {

namespace {

// Shared by every segment of one switch; JUCE's radio grouping makes each report as a radio button.
constexpr int kSegmentRadioGroup = 0x53454731; // 'SEG1'

constexpr float kLabelFontHeight = 13.0f;
constexpr int kLabelPadding = 12;     // between a segment's edge and its label, left and right
constexpr double kDotGlideMs = 140.0; // a word glides aside for (or back from) a parked dot
constexpr double kDotGlideReducedMs = 80.0;
constexpr double kFillGlideMs = 160.0; // the chosen segment's fill slides to the new choice
constexpr double kFillFadeReducedMs = 80.0;
constexpr double kCompactFadeMs = 140.0;
constexpr double kHoverFadeMs = 90.0;
constexpr float kHoverWash = 0.07f; // how much of the text colour a hovered segment takes
constexpr float kGlyphSize = 14.0f;
constexpr float kChosenAccentMix = 0.16f;  // how much accent the chosen segment's fill takes from the surface
constexpr int kLabelTextInset = 4;         // the look-and-feel's own inset on each side of a button's label
constexpr int kRingClear = 4;              // from a tight strip's end to its outer words, clear of its ring
constexpr int kTightPadding = 6;           // less padding than this and a stepped-in ring's corner can reach a word
constexpr float kTightRingRounding = 2.0f; // how much less than the pill radius a tight strip's ring curves

float stripBorder(const juce::Component& strip) {
    return juce::jmax(1.0f, synth::theme::themeOf(strip).metrics.borderWidth);
}

} // namespace

CardSegmentedSwitch::CardSegmentedSwitch(const juce::String& name, const juce::StringArray& values) {
    setTitle(name);
    setWantsKeyboardFocus(true);
    for (int i = 0; i < values.size(); ++i) {
        auto* segment = segments_.add(new juce::TextButton(values[i]));
        segment->setTitle(values[i]);
        segment->setTooltip(name + ": " + values[i]);
        segment->setRadioGroupId(kSegmentRadioGroup);
        segment->setWantsKeyboardFocus(false);
        segment->setInterceptsMouseClicks(false, false);
        segment->getProperties().set(synth::theme::AppLookAndFeel::kStripSegmentProperty, true);
        segment->getProperties().set(synth::theme::AppLookAndFeel::kTextFontHeightProperty, (int)kLabelFontHeight);
        int edges = 0;
        if (i > 0)
            edges |= juce::Button::ConnectedOnLeft;
        if (i < values.size() - 1)
            edges |= juce::Button::ConnectedOnRight;
        segment->setConnectedEdges(edges);
        // An accessibility press (the only way a segment is clicked: it takes no mouse) selects it.
        segment->onClick = [this, i] {
            if (isSegmentEnabled(i))
                setSelectedIndex(i, juce::sendNotificationSync);
        };
        addAndMakeVisible(segment);
    }
    glyphs_.resize((size_t)segments_.size());
    setLabelClearRight(0);
}

void CardSegmentedSwitch::setSegmentGlyph(int index, synth::theme::Glyph glyph) {
    if (index >= 0 && index < segments_.size())
        glyphs_[(size_t)index] = glyph;
}

void CardSegmentedSwitch::setCompact(bool compact) {
    if (compact_ == compact)
        return;
    compact_ = compact;
    const float target = compact ? 1.0f : 0.0f;
    const float from = compactNow_;
    if (!glides()) {
        compactGlide_.stop();
        compactNow_ = target;
        repaint();
        return;
    }
    compactGlide_.start(
        vblank_, motionMs(kCompactFadeMs, kDotGlideReducedMs), easeOutCubic,
        [this, from, target](float t) {
            compactNow_ = from + t * (target - from);
            repaint();
        },
        [this, target] { compactNow_ = target; });
}

void CardSegmentedSwitch::slideFrom(int index) {
    if (index < 0 || index >= segments_.size() || index == selected_ || selected_ < 0)
        return;
    fillGlide_.stop();
    fillNow_ = {(float)index, 1.0f};
    moveFill();
}

void CardSegmentedSwitch::setHovered(int index) {
    pointerSegment_ = index;
    if (index >= 0 && (!isSegmentEnabled(index) || !isEnabled()))
        index = -1;
    if (hovered_ == index)
        return;
    hovered_ = index;
    const float target = index >= 0 ? 1.0f : 0.0f;
    if (index >= 0 && index != hoverShown_) {
        hoverShown_ = index;
        hoverNow_ = 0.0f;
    }
    const float from = hoverNow_;
    if (!glides()) {
        hoverGlide_.stop();
        hoverNow_ = target;
        repaint();
        return;
    }
    hoverGlide_.start(
        vblank_, kHoverFadeMs, easeOutCubic,
        [this, from, target](float t) {
            hoverNow_ = from + t * (target - from);
            repaint();
        },
        [this, target] { hoverNow_ = target; });
}

void CardSegmentedSwitch::mouseMove(const juce::MouseEvent& e) { setHovered(segmentAt(e.getPosition())); }
void CardSegmentedSwitch::mouseEnter(const juce::MouseEvent& e) { setHovered(segmentAt(e.getPosition())); }
void CardSegmentedSwitch::mouseExit(const juce::MouseEvent&) { setHovered(-1); }

// A picture has no words to read, so the hovered segment's word leads the tooltip.
juce::String CardSegmentedSwitch::getTooltip() {
    const auto tip = juce::SettableTooltipClient::getTooltip();
    if (disabledTooltip_.isNotEmpty() && pointerSegment_ >= 0 && !isSegmentEnabled(pointerSegment_))
        return disabledTooltip_;
    if (!compact_ || hovered_ < 0)
        return tip;
    return segments_[hovered_]->getButtonText() + (tip.isEmpty() ? juce::String() : ". " + tip);
}

juce::Rectangle<float> CardSegmentedSwitch::segmentArea(float position) const {
    const int low = juce::jlimit(0, segments_.size() - 1, (int)position);
    const int high = juce::jmin(low + 1, segments_.size() - 1);
    const float t = juce::jlimit(0.0f, 1.0f, position - (float)low);
    const auto a = segments_[low]->getBounds().toFloat();
    const auto b = segments_[high]->getBounds().toFloat();
    return {a.getX() + t * (b.getX() - a.getX()), a.getY(), a.getWidth() + t * (b.getWidth() - a.getWidth()),
            a.getHeight()};
}

void CardSegmentedSwitch::setSegmentEnabled(int index, bool enabled) {
    if (index < 0 || index >= segments_.size() || segments_[index]->isEnabled() == enabled)
        return;
    segments_[index]->setEnabled(enabled);
    repaint();
}

int CardSegmentedSwitch::liveSegment(int from, int step) const {
    for (int i = from; i >= 0 && i < segments_.size(); i += step)
        if (segments_[i]->isEnabled())
            return i;
    return selected_;
}

void CardSegmentedSwitch::setLabelClearRight(int px) {
    labelClearRight_ = px;
    fitLabelPadding();
    repaint();
}

// Padding is what is left once the widest label fits its segment: the full 12 px each side where there is room, shared
// out (down to none) where there is not, as in the note-division picker's 13 px segments. Both sides are equal, so a
// word rests centred in its segment. Where a parked cable's dot stands on a segment too narrow to keep its centred
// word clear of it, the word moves aside by the dot's room (setSegmentDotParked), glided by the dot's shift amount.
// The inset properties are added to the look-and-feel's own inset, so a padding smaller than that is written as a
// negative inset.
void CardSegmentedSwitch::fitLabelPadding() {
    int widest = 0;
    int narrowest = std::numeric_limits<int>::max();
    for (auto* segment : segments_) {
        widest = juce::jmax(widest,
                            synth::theme::AppLookAndFeel::uiTextWidth(segment->getButtonText(), kLabelFontHeight) + 1);
        narrowest = juce::jmin(narrowest, segment->getWidth());
    }
    const int spare = juce::jmax(0, narrowest - widest);
    const int pad = juce::jmin(kLabelPadding, spare / 2);
    const int left = pad;
    const int right = pad;
    tight_ = pad < kTightPadding;
    for (int i = 0; i < segments_.size(); ++i) {
        auto* segment = segments_[i];
        int segmentLeft = left;
        int segmentRight = right;
        const int wordWidth = synth::theme::AppLookAndFeel::uiTextWidth(segment->getButtonText(), kLabelFontHeight);
        const int room = juce::jmax(0, segment->getWidth() - wordWidth);
        // An outer segment of a tight strip keeps its word off the end the ring runs round, as far as it has room. A
        // word that stands clear when centred stays centred.
        if (tight_) {
            const bool crowded = room < 2 * kRingClear;
            if (crowded && i == 0) {
                segmentLeft = juce::jmax(left, juce::jmin(kRingClear, room));
                segmentRight = juce::jlimit(0, right, room - segmentLeft);
            } else if (crowded && i == segments_.size() - 1) {
                segmentRight = juce::jmax(right, juce::jmin(kRingClear, room));
                segmentLeft = juce::jlimit(0, left, room - segmentRight);
            }
        }
        // The word's right edge when centred is room / 2 from the segment's edge: a dot's room beyond that moves it.
        const float shift = i < (int)dotNow_.size() && room / 2 < labelClearRight_ ? dotNow_[(size_t)i] : 0.0f;
        if (shift > 0.0f) {
            const int asideRight =
                juce::jmax(segmentRight, labelClearRight_); // a longer word is cut, never moved onto the dot
            const int asideLeft = juce::jmax(0, room - asideRight);
            segmentLeft = juce::roundToInt((float)segmentLeft + shift * (float)(asideLeft - segmentLeft));
            segmentRight = juce::roundToInt((float)segmentRight + shift * (float)(asideRight - segmentRight));
        }
        auto& props = segment->getProperties();
        props.set(synth::theme::AppLookAndFeel::kTextInsetLeftProperty, segmentLeft - kLabelTextInset);
        props.set(synth::theme::AppLookAndFeel::kTextInsetRightProperty, segmentRight - kLabelTextInset);
    }
}

void CardSegmentedSwitch::setSegmentDotParked(int index, bool parked) {
    if (index < 0 || index >= segments_.size())
        return;
    if (dotTo_.size() != (size_t)segments_.size()) {
        dotNow_.assign((size_t)segments_.size(), 0.0f);
        dotFrom_ = dotNow_;
        dotTo_ = dotNow_;
    }
    const float target = parked ? 1.0f : 0.0f;
    if (dotTo_[(size_t)index] == target)
        return;
    dotTo_[(size_t)index] = target;
    dotFrom_ = dotNow_;
    if ((!isShowing() && !dotGlideOffScreen_) || animationsOff()) {
        dotGlide_.stop();
        dotNow_ = dotTo_;
        fitLabelPadding();
        repaint();
        return;
    }
    // Several dots changing in one pass restart one glide from where each word is now, so nothing jumps.
    dotGlide_.start(
        vblank_, motionMs(kDotGlideMs, kDotGlideReducedMs), easeOutCubic,
        [this](float t) {
            for (size_t k = 0; k < dotNow_.size(); ++k)
                dotNow_[k] = dotFrom_[k] + t * (dotTo_[k] - dotFrom_[k]);
            fitLabelPadding();
            repaint();
        },
        [this] {
            dotNow_ = dotTo_;
            fitLabelPadding();
        });
}

// The strip is one bordered control: the chosen segment's fill is painted here, clipped to the strip's rounded outline;
// the segments paint their labels only (their text colours follow the theme), and the border, dividers and focus ring
// are drawn over them.
void CardSegmentedSwitch::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    // Muted text, nudged where the theme's muted grey would fall short of readable on its card (a light theme).
    const auto unchosenTitleColour =
        synth::theme::nudgeToContrast(theme.colors.textMuted, {theme.colors.surface, theme.colors.surfaceHi},
                                      synth::theme::kReadableTextContrast + 0.1);
    for (int i = 0; i < segments_.size(); ++i) {
        // A word gives way to its picture as the switch turns compact.
        const float wordAlpha = glyphs_[(size_t)i].has_value() ? 1.0f - compactNow_ : 1.0f;
        segments_[i]->setColour(juce::TextButton::textColourOffId, unchosenTitleColour.withMultipliedAlpha(wordAlpha));
        segments_[i]->setColour(juce::TextButton::textColourOnId,
                                theme.colors.textPrimary.withMultipliedAlpha(wordAlpha));
    }
    if (segments_.isEmpty() || fillNow_.alpha <= 0.0f)
        return;
    const float border = stripBorder(*this);
    const auto inner = getLocalBounds().toFloat().reduced(border);
    juce::Path outline;
    outline.addRoundedRectangle(inner, juce::jmax(0.0f, theme.metrics.pillRadius - border));
    g.saveState();
    g.reduceClipRegion(outline);
    if (hoverShown_ >= 0 && hoverShown_ != selected_ && hoverNow_ > 0.0f) {
        g.setColour(theme.colors.textPrimary.withAlpha(kHoverWash * hoverNow_));
        g.fillRect(segmentArea((float)hoverShown_).getIntersection(inner));
    }
    g.setColour(theme.colors.surface.interpolatedWith(theme.colors.accent, kChosenAccentMix)
                    .withMultipliedAlpha((isEnabled() ? 1.0f : 0.5f) * fillNow_.alpha));
    g.fillRect(segmentArea(fillNow_.position).getIntersection(inner));
    g.restoreState();
}

void CardSegmentedSwitch::setSelectedIndex(int index, juce::NotificationType notification) {
    if (index < 0 || index >= segments_.size())
        return;
    const bool changed = index != selected_;
    choose(index);
    if (changed && notification != juce::dontSendNotification && onChange)
        onChange(index);
}

void CardSegmentedSwitch::clearSelection() { choose(-1); }

void CardSegmentedSwitch::choose(int index) {
    const bool changed = index != selected_;
    selected_ = index;
    for (int i = 0; i < segments_.size(); ++i)
        segments_[i]->setToggleState(i == index, juce::dontSendNotification);
    if (changed)
        moveFill();
}

// A fill already on a segment slides to the next; one that comes from no choice, or any under Reduce Motion, fades in
// where it lands. A change mid-way goes on from where the fill is drawn.
void CardSegmentedSwitch::moveFill() {
    const auto land = [this, to = selected_] {
        fillNow_ = {to < 0 ? fillNow_.position : (float)to, to < 0 ? 0.0f : 1.0f};
        repaint();
    };
    if (!glidesSelection_ || (!isShowing() && !fillGlideOffScreen_) || animationsOff()) {
        fillGlide_.stop();
        land();
        return;
    }
    auto from = fillNow_;
    const bool slides = selected_ >= 0 && from.alpha > 0.0f && !prefersReducedMotion();
    if (selected_ >= 0 && !slides)
        from = {(float)selected_, 0.0f};
    fillNow_ = from;
    const Fill to{selected_ < 0 ? from.position : (float)selected_, selected_ < 0 ? 0.0f : 1.0f};
    fillGlide_.start(
        vblank_, motionMs(kFillGlideMs, kFillFadeReducedMs), easeOutCubic,
        [this, from, to](float t) {
            fillNow_ = {from.position + t * (to.position - from.position), from.alpha + t * (to.alpha - from.alpha)};
            repaint();
        },
        land);
}

bool CardSegmentedSwitch::hitTest(int x, int y) {
    return !(declinesPress && declinesPress({x, y})) && juce::Component::hitTest(x, y);
}

void CardSegmentedSwitch::resized() {
    const int count = segments_.size();
    if (count == 0)
        return;
    const int width = getWidth();
    for (int i = 0; i < count; ++i) {
        const int left = width * i / count;
        const int right = width * (i + 1) / count;
        segments_[i]->setBounds(left, 0, right - left, getHeight());
    }
    fitLabelPadding();
}

void CardSegmentedSwitch::paintOverChildren(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const float border = stripBorder(*this);
    const float alpha = isEnabled() ? 1.0f : 0.5f;
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(synth::theme::controlEdge(theme.colors, theme.colors.surface).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(bounds.reduced(border * 0.5f), theme.metrics.pillRadius, border);
    for (int i = 1; i < segments_.size(); ++i) // a hairline between neighbours, none before the first
        g.fillRect((float)segments_[i]->getX(), border, border, bounds.getHeight() - 2.0f * border);
    for (int i = 0; i < segments_.size() && compactNow_ > 0.0f; ++i) {
        if (!glyphs_[(size_t)i].has_value())
            continue;
        const auto ink = i == selected_ ? theme.colors.textPrimary : theme.colors.textMuted;
        synth::theme::paintGlyph(g, *glyphs_[(size_t)i],
                                 segments_[i]->getBounds().toFloat().withSizeKeepingCentre(kGlyphSize, kGlyphSize),
                                 ink.withMultipliedAlpha(compactNow_ * alpha));
    }
    // The ring stands inside the border, one radius step in, so it never spills past the strip's outline. A strip too
    // narrow to pad its words has no room for that step: its ring lies over the border instead, curving a little less.
    if (tight_)
        paintFocusRing(g, bounds, *this, juce::jmax(0.0f, theme.metrics.pillRadius - kTightRingRounding));
    else
        paintFocusRing(g, bounds.reduced(border), *this, juce::jmax(0.0f, theme.metrics.pillRadius - border));
}

bool CardSegmentedSwitch::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().isAnyModifierKeyDown())
        return false;
    const int code = key.getKeyCode();
    int next = selected_;
    if (!arrowsSelect_) {
        if (code != juce::KeyPress::returnKey) // Space stays the transport's
            return false;
        const int after = liveSegment(selected_ + 1, 1);
        setSelectedIndex(after != selected_ ? after : liveSegment(0, 1), juce::sendNotificationSync);
        return true;
    }
    if (!upDownSelects_ && (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey))
        return false;
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::upKey)
        next = liveSegment(juce::jmax(0, selected_ - 1), -1); // with nothing chosen, Left picks the first
    else if (code == juce::KeyPress::rightKey || code == juce::KeyPress::downKey)
        next = liveSegment(selected_ + 1, 1);
    else if (code == juce::KeyPress::homeKey)
        next = liveSegment(0, 1);
    else if (code == juce::KeyPress::endKey)
        next = liveSegment(segments_.size() - 1, -1);
    else
        return false;
    setSelectedIndex(next, juce::sendNotificationSync);
    return true;
}

int CardSegmentedSwitch::segmentAt(juce::Point<int> local) const {
    for (int i = 0; i < segments_.size(); ++i)
        if (segments_[i]->getBounds().contains(local))
            return i;
    return -1;
}

void CardSegmentedSwitch::mouseDown(const juce::MouseEvent& e) {
    if (!isEnabled() || e.mods.isPopupMenu())
        return; // a right click is the card's control menu
    const int at = segmentAt(e.getPosition());
    if (isSegmentEnabled(at))
        setSelectedIndex(at, juce::sendNotificationSync);
}

void CardSegmentedSwitch::focusGained(FocusChangeType) { repaint(); }
void CardSegmentedSwitch::focusLost(FocusChangeType) { repaint(); }

std::unique_ptr<juce::AccessibilityHandler> CardSegmentedSwitch::createAccessibilityHandler() {
    return std::make_unique<TooltipHelpHandler>(*this, juce::AccessibilityRole::group);
}

} // namespace synth::ui
