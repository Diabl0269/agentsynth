#include "HarmonicBars.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/ModuleViewAccessibility.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

using wavetable::Harmonic;
using wavetable::kShownHarmonics;

namespace {
constexpr double kGlideMs = 160.0;
constexpr float kStep = 0.05f, kFineStep = 0.01f;
constexpr float kPi = juce::MathConstants<float>::pi;
} // namespace

HarmonicBars::HarmonicBars()
    : harmonics_((size_t)kShownHarmonics)
    , drawn_((size_t)kShownHarmonics, 0.0f)
    , from_(drawn_) {
    setComponentID("formulaHarmonics");
    setTitle("Harmonics");
    setTooltip("The wave's first 32 harmonics. Drag over the bars, or choose one with left and right and move it with "
               "up and down (Shift: fine)");
    setWantsKeyboardFocus(true);
}

HarmonicBars::~HarmonicBars() { glide_.stop(vblank_); }

float HarmonicBars::shown(const Harmonic& harmonic) const {
    return phase_ ? harmonic.phase / kPi : std::sqrt(juce::jlimit(0.0f, 1.0f, harmonic.level));
}

Harmonic HarmonicBars::withShown(Harmonic harmonic, float height) const {
    if (phase_)
        harmonic.phase = juce::jlimit(-1.0f, 1.0f, height) * kPi;
    else
        harmonic.level = juce::square(juce::jlimit(0.0f, 1.0f, height));
    return harmonic;
}

void HarmonicBars::setHarmonics(std::vector<Harmonic> harmonics) {
    harmonics_ = std::move(harmonics);
    harmonics_.resize((size_t)kShownHarmonics);
    aim();
}

void HarmonicBars::setShowsPhase(bool phase) {
    phase_ = phase;
    aim();
}

void HarmonicBars::aim() {
    const auto place = [this](float t) {
        for (size_t i = 0; i < drawn_.size(); ++i)
            drawn_[i] = lerp(from_[i], shown(harmonics_[i]), t);
        repaint();
    };
    from_ = drawn_;
    const double ms = motionMs(kGlideMs, 0.0);
    if (ms <= 0.0 || dragging_ || !isShowing()) {
        glide_.stop(vblank_);
        place(1.0f);
        return;
    }
    glide_.start(vblank_, ms, easeOutCubic, place, [place] { place(1.0f); });
}

juce::Rectangle<float> HarmonicBars::plot() const {
    return getLocalBounds().toFloat().reduced(focusRingInset(theme::themeOf(*this)));
}

void HarmonicBars::paint(juce::Graphics& g) {
    const auto& theme = theme::themeOf(*this);
    const auto& c = theme.colors;
    g.setColour(c.bg0);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 4.0f);
    const auto area = plot();
    const float slot = area.getWidth() / (float)kShownHarmonics;
    const float base = phase_ ? area.getCentreY() : area.getBottom();
    const float reach = phase_ ? area.getHeight() * 0.5f : area.getHeight();
    g.setColour(c.border);
    g.fillRect(area.getX(), base - 0.5f, area.getWidth(), 1.0f);
    for (int i = 0; i < kShownHarmonics; ++i) {
        const float top = base - drawn_[(size_t)i] * reach;
        const auto bar = juce::Rectangle<float>::leftTopRightBottom(
                             area.getX() + slot * (float)i, juce::jmin(top, base) - (top == base ? 1.0f : 0.0f),
                             area.getX() + slot * (float)(i + 1), juce::jmax(top, base))
                             .reduced(slot * 0.16f, 0.0f);
        const bool marked = i == chosen_ && showsFocusRing(*this);
        g.setColour(marked ? c.textPrimary : c.accent.withAlpha(0.85f));
        g.fillRect(bar);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, 4.0f);
}

void HarmonicBars::choose(int index) {
    chosen_ = juce::jlimit(0, kShownHarmonics - 1, index);
    repaint();
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

void HarmonicBars::change(int index, float height) {
    harmonics_[(size_t)index] = withShown(harmonics_[(size_t)index], height);
    if (onChange)
        onChange(index, harmonics_[(size_t)index]);
}

void HarmonicBars::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) {
        choose(barAt(e.position.x));
        return;
    }
    if (onGestureStart)
        onGestureStart();
    dragging_ = true;
    last_.reset();
    dragTo(e.position);
}

void HarmonicBars::mouseDrag(const juce::MouseEvent& e) {
    if (dragging_)
        dragTo(e.position);
}

void HarmonicBars::mouseUp(const juce::MouseEvent&) {
    if (!std::exchange(dragging_, false))
        return;
    if (onGestureEnd)
        onGestureEnd();
}

int HarmonicBars::barAt(float x) const {
    const auto area = plot();
    return juce::jlimit(0, kShownHarmonics - 1, (int)((x - area.getX()) / area.getWidth() * kShownHarmonics));
}

// A quick drag passes several bars between two events: each takes the height of the line between them.
void HarmonicBars::dragTo(juce::Point<float> at) {
    const auto area = plot();
    const auto heightAt = [&](float y) {
        return phase_ ? (area.getCentreY() - y) / (area.getHeight() * 0.5f) : (area.getBottom() - y) / area.getHeight();
    };
    const auto from = last_.value_or(at);
    const int first = barAt(from.x), last = barAt(at.x);
    const int side = last >= first ? 1 : -1;
    for (int i = first;; i += side) {
        const float along = first == last ? 1.0f : (float)(i - first) / (float)(last - first);
        if (i != first || first == last)
            change(i, heightAt(lerp(from.y, at.y, along)));
        if (i == last)
            break;
    }
    last_ = at;
    choose(last);
}

bool HarmonicBars::keyPressed(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    const auto set = [this](float height) {
        if (onGestureStart)
            onGestureStart();
        change(chosen_, height);
        if (onGestureEnd)
            onGestureEnd();
        choose(chosen_);
    };
    const float now = shown(harmonics_[(size_t)chosen_]);
    const float step = key.getModifiers().isShiftDown() ? kFineStep : kStep;
    if (key.getModifiers().isCommandDown() || key.getModifiers().isAltDown())
        return false;
    if (code == juce::KeyPress::leftKey)
        choose(chosen_ - 1);
    else if (code == juce::KeyPress::rightKey)
        choose(chosen_ + 1);
    else if (code == juce::KeyPress::homeKey)
        choose(0);
    else if (code == juce::KeyPress::endKey)
        choose(kShownHarmonics - 1);
    else if (code == juce::KeyPress::upKey)
        set(now + step);
    else if (code == juce::KeyPress::downKey)
        set(now - step);
    else if (code == juce::KeyPress::backspaceKey || code == juce::KeyPress::deleteKey)
        set(0.0f);
    else
        return false;
    return true;
}

juce::String HarmonicBars::getAccessibilityValueText() const {
    const auto& harmonic = harmonics_[(size_t)chosen_];
    const auto value = phase_ ? "phase " + juce::String(juce::roundToInt(harmonic.phase / kPi * 180.0f)) + " degrees"
                              : "level " + juce::String(juce::roundToInt(harmonic.level * 100.0f)) + " %";
    return "Harmonic " + juce::String(chosen_ + 1) + " of " + juce::String(kShownHarmonics) + ", " + value;
}

std::unique_ptr<juce::AccessibilityHandler> HarmonicBars::createAccessibilityHandler() {
    return makeValueTextHandler(*this, [this] { return getAccessibilityValueText(); });
}

} // namespace synth::ui
