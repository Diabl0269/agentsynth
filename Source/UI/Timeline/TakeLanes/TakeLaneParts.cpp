// Concern: the take lane's header cell and lane row (TakeLaneParts.h): painting, the swipe drag and its keys.
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ButtonStyles.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kMinSwipeBeats = 1.0 / 64.0;
} // namespace

TakeSoloButton::TakeSoloButton()
    : juce::TextButton("S") {
    setComponentID("takeSoloButton");
    setClickingTogglesState(false); // the doc is the truth; the lane sets the state
    setToggleable(true);            // so the screen reader says on or off
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false); // a click never pulls the keys off the row
}

// Return and Space press at once, like the Takes button: juce::Button posts Return's click to the message queue and
// has no Space handling.
bool TakeSoloButton::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey)) {
        if (isEnabled() && onClick)
            onClick();
        return true;
    }
    return juce::TextButton::keyPressed(key);
}

void TakeSoloButton::focusGained(FocusChangeType type) {
    juce::TextButton::focusGained(type);
    if (onFocused)
        onFocused();
}

// U+2726, the four-pointed star.
TakeSparkButton::TakeSparkButton() {
    setComponentID("takeSparkButton");
    setButtonText(juce::String(juce::CharPointer_UTF8("\xe2\x9c\xa6")));
    setToggleable(false);
}

TakeHeader::TakeHeader() {
    setComponentID("takeLaneHeader");
    addAndMakeVisible(solo_);
    addChildComponent(spark_);
    spark_.onClick = [this] {
        if (onMakeSound)
            onMakeSound(spark_);
    };
    solo_.onClick = [this] {
        if (onSolo)
            onSolo();
    };
    setWantsKeyboardFocus(false); // a lane's own stop is its row in the lanes region
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TakeHeader::setContent(const juce::String& label, const juce::String& title, const juce::String& tooltip,
                            juce::Colour trackColour, bool playing) {
    label_ = label;
    colour_ = trackColour;
    playing_ = playing;
    setTitle(title);
    setTooltip(tooltip);
    repaint();
}

void TakeHeader::setSolo(bool soloed, const juce::String& title, const juce::String& tooltip) {
    lookAndFeelChanged(); // the lane may be built before it has a parent, so its colours are set whenever it is told
    solo_.setToggleState(soloed, juce::dontSendNotification);
    solo_.setTitle(title);
    solo_.setTooltip(tooltip);
}

void TakeHeader::setMakeSound(bool shown, const juce::String& title, const juce::String& tooltip) {
    lookAndFeelChanged();
    spark_.setTitle(title);
    spark_.setTooltip(tooltip);
    if (spark_.isVisible() != shown) {
        spark_.setVisible(shown);
        repaint();
    }
}

// The same on-fill and ink the track header's S takes from the theme.
void TakeHeader::lookAndFeelChanged() {
    const auto& colors = synth::theme::themeOf(*this).colors;
    synth::theme::applyChipStyle(spark_, colors, {colors.bg1});
    solo_.setColour(juce::TextButton::buttonOnColourId, colors.trackSoloOn);
    solo_.setColour(juce::TextButton::textColourOnId, colors.bg0);
}

void TakeHeader::resized() {
    const int h = std::min(18, std::max(0, getHeight() - 6));
    solo_.setBounds(juce::Rectangle<int>(kSoloWidth, h).withCentre({getWidth() - 4 - kSoloWidth / 2, getHeight() / 2}));
    // Left of the S, with a gap: the chip never adds a row, it sits in the name column's right end.
    spark_.setBounds(
        juce::Rectangle<int>(kSoloWidth, h).withCentre({solo_.getX() - 4 - kSoloWidth / 2, getHeight() / 2}));
}

void TakeHeader::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(colors.bg1);
    g.fillRect(bounds);
    g.setColour(colors.border);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());
    g.setColour(colour_.withAlpha(playing_ ? 1.0f : 0.35f));
    g.fillRoundedRectangle(
        juce::Rectangle<float>(4.0f, bounds.getHeight() - 10.0f).withCentre({16.0f, bounds.getCentreY()}), 2.0f);
    g.setColour(playing_ ? colors.textPrimary : colors.textMuted);
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    const int buttons = spark_.isVisible() ? 2 * kSoloWidth + 12 : kSoloWidth + 8;
    g.drawText(label_, getLocalBounds().withTrimmedLeft(26).withTrimmedRight(buttons), juce::Justification::centredLeft,
               true);
}

void TakeHeader::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isPopupMenu() && onPress)
        onPress();
}

TakeBody::TakeBody(TimelineViewState& view, std::function<double()> beatsPerBar, std::function<double()> secondsPerBeat)
    : view_(view)
    , beatsPerBar_(std::move(beatsPerBar))
    , secondsPerBeat_(std::move(secondsPerBeat)) {
    setComponentID("takeLaneBody");
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::IBeamCursor);
}

void TakeBody::setModel(TakeLaneModel model, const juce::String& title) {
    model_ = std::move(model);
    setTitle(title);
    repaint();
}

double TakeBody::unit() const { return std::max(0.25, beatsPerBar_ ? beatsPerBar_() : 4.0); }

double TakeBody::beatAt(int x) const {
    const double snapped = view_.snapBeat(view_.xToBeat((double)x), unit());
    return std::clamp(snapped, model_.take.startBeat, model_.take.endBeat());
}

void TakeBody::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds();
    g.setColour(colors.bg1);
    g.fillRect(bounds);
    g.setColour(colors.border);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float)getWidth());

    const auto& take = model_.take;
    const int x1 = (int)std::floor(view_.beatToX(take.startBeat));
    const int x2 = (int)std::ceil(view_.beatToX(take.endBeat()));
    const auto span = juce::Rectangle<int>(x1, 1, x2 - x1, getHeight() - 2).getIntersection(bounds);
    if (!span.isEmpty()) {
        g.setColour(model_.colour.withAlpha(0.22f));
        g.fillRect(span);
        if (paintWaveform) {
            Clip clip;
            clip.assetRef = take.assetRef;
            const double first = std::max(take.startBeat, view_.xToBeat((double)span.getX()));
            const double last = std::min(take.endBeat(), view_.xToBeat((double)span.getRight()));
            clip.startBeat = first;
            clip.lengthBeats = std::max(0.0, last - first);
            clip.sourceStartSeconds =
                take.sourceStartSeconds + (first - take.startBeat) * (secondsPerBeat_ ? secondsPerBeat_() : 0.5);
            paintWaveform(g, clip, span.reduced(0, 2), model_.colour);
        }
        // What the comp does not play from this take is dimmed, so the played stretches read as lit.
        {
            juce::Graphics::ScopedSaveState state(g);
            for (const auto& [from, to] : model_.played) {
                const int a = (int)std::floor(view_.beatToX(from));
                const int b = (int)std::ceil(view_.beatToX(to));
                g.excludeClipRegion(juce::Rectangle<int>(a, 0, b - a, getHeight()));
            }
            g.setColour(colors.bg1.withAlpha(0.55f));
            g.fillRect(span);
        }
        for (const auto& [from, to] : model_.played) {
            const int a = (int)std::floor(view_.beatToX(from));
            const int b = (int)std::ceil(view_.beatToX(to));
            g.setColour(colors.accent.withAlpha(0.9f));
            g.drawRect(juce::Rectangle<int>(a, 1, b - a, getHeight() - 2).getIntersection(bounds), 1);
        }
    }
    if (pending_) {
        const int a = (int)std::floor(view_.beatToX(pending_->first));
        const int b = (int)std::ceil(view_.beatToX(pending_->second));
        const auto r = juce::Rectangle<int>(a, 1, std::max(1, b - a), getHeight() - 2);
        g.setColour(colors.accent.withAlpha(0.3f));
        g.fillRect(r);
        g.setColour(colors.accent);
        g.drawRect(r, 2);
    }
    synth::ui::paintFocusRing(g, bounds.toFloat().reduced(1.0f), *this, 0.0f);
}

void TakeBody::mouseDown(const juce::MouseEvent& e) {
    if (!e.mods.isLeftButtonDown())
        return;
    grabKeyboardFocus();
    anchor_ = beatAt(e.x);
    dragging_ = true;
    keyboardRange_ = false;
    pending_ = std::make_pair(anchor_, anchor_);
}

void TakeBody::mouseDrag(const juce::MouseEvent& e) {
    if (!dragging_)
        return;
    const double here = beatAt(e.x);
    pending_ = std::make_pair(std::min(anchor_, here), std::max(anchor_, here));
    repaint();
}

void TakeBody::mouseUp(const juce::MouseEvent&) {
    if (!dragging_)
        return;
    dragging_ = false;
    const auto range = pending_;
    pending_.reset();
    repaint();
    if (range && range->second - range->first >= kMinSwipeBeats && onSwipe)
        onSwipe(range->first, range->second);
}

void TakeBody::startKeyboardRange() {
    const double bar = unit();
    double at = playheadBeat ? playheadBeat() : model_.take.startBeat;
    at = std::clamp(at, model_.take.startBeat, std::max(model_.take.startBeat, model_.take.endBeat() - bar));
    const double from = std::floor(at / bar) * bar;
    pending_ = std::make_pair(std::max(from, model_.take.startBeat), std::min(from + bar, model_.take.endBeat()));
    keyboardRange_ = true;
}

void TakeBody::focusGained(FocusChangeType) {
    if (onFocused)
        onFocused();
    repaint();
}

void TakeBody::focusLost(FocusChangeType) {
    if (keyboardRange_) {
        keyboardRange_ = false;
        pending_.reset();
    }
    repaint();
}

// Left and Right slide the bar range, Shift stretches its end, Enter swipes it into the composite, Esc drops it, and
// Up and Down hand the focus to the next lane. The range starts as the bar under the playhead.
bool TakeBody::keyPressed(const juce::KeyPress& key) {
    if (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey)) {
        if (onMoveFocus)
            onMoveFocus(key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    const bool left = key.isKeyCode(juce::KeyPress::leftKey);
    const bool right = key.isKeyCode(juce::KeyPress::rightKey);
    if (left || right) {
        if (!keyboardRange_)
            startKeyboardRange();
        const double step = unit() * (left ? -1.0 : 1.0);
        auto range = *pending_;
        const double lo = model_.take.startBeat;
        const double hi = model_.take.endBeat();
        if (key.getModifiers().isShiftDown())
            range.second = std::clamp(range.second + step, range.first + unit() * 0.25, hi);
        else if (range.first + step >= lo - 1e-9 && range.second + step <= hi + 1e-9)
            range = {range.first + step, range.second + step};
        pending_ = range;
        repaint();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey)) {
        if (!keyboardRange_)
            startKeyboardRange();
        const auto range = *pending_;
        if (range.second - range.first >= kMinSwipeBeats && onSwipe)
            onSwipe(range.first, range.second);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::escapeKey) && pending_) {
        pending_.reset();
        keyboardRange_ = false;
        dragging_ = false;
        repaint();
        return true;
    }
    return false;
}

} // namespace synth::ui
