#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/Layout/KeyGlide/RestoreGlidingSlider.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {

constexpr KeyedPointTween::Key kValue = 0;
constexpr double kMovedBy = 1.0e-4; // of the travel: a smaller change is not one anyone sees
constexpr int kRevealTickMs = 16;
constexpr int kLongestWaitTicks = 125; // two seconds: longer than any card motion
constexpr int kRingMargin = 10;        // a card paints the modulation ring around the knob, outside the slider

// Every live glide, so the undo manager reaches the sliders of the canvas and the mixer without knowing either.
std::vector<SliderValueGlide*>& liveGlides() {
    static std::vector<SliderValueGlide*> glides;
    return glides;
}

std::uint64_t nextId() {
    static std::uint64_t id = 0;
    return ++id;
}

bool forceAll = false;

} // namespace

void SliderValueGlide::forceAllForTest(bool force) { forceAll = force; }

SliderValueGlide::SliderValueGlide(juce::Slider& slider)
    : slider_(slider)
    , id_(nextId()) {
    liveGlides().push_back(this);
}

SliderValueGlide::~SliderValueGlide() {
    auto& live = liveGlides();
    live.erase(std::remove(live.begin(), live.end(), this), live.end());
}

KeyedPointTween& SliderValueGlide::tween() {
    if (tween_ == nullptr) {
        tween_ = std::make_unique<KeyedPointTween>(slider_);
        tween_->forceAnimateForTest(forced_ || forceAll);
        tween_->onDirty = [this](juce::Rectangle<int>) { frame(); };
    }
    return *tween_;
}

// A value that moved on from the one the glide is heading for (a poll or automation writes with dontSendNotification,
// which valueChanged() never hears) ends it: the picture never trails a live change.
bool SliderValueGlide::isActive() const {
    if (!held_.has_value() && (tween_ == nullptr || !tween_->isAnimating()))
        return false;
    return std::abs(resting_ - slider_.valueToProportionOfLength(slider_.getValue())) < kMovedBy;
}

double SliderValueGlide::drawnProportion() const {
    if (!isActive())
        return slider_.valueToProportionOfLength(slider_.getValue());
    if (held_.has_value())
        return *held_;
    return juce::jlimit(0.0, 1.0, (double)tween_->drawnAt(kValue, {(float)resting_, 0.0f}).x);
}

float SliderValueGlide::alpha() const { return tween_ != nullptr && isActive() ? tween_->alphaFor(kValue) : 1.0f; }

void SliderValueGlide::hold(double from) {
    resting_ = slider_.valueToProportionOfLength(slider_.getValue());
    held_ = from;
    frame();
}

// A card that moves is drawn as a picture while the card itself is hidden (CardGlideAnimator), so a knob on it that
// turned at once would have finished unseen: it keeps its old value, as in the picture, and turns once the card shows.
void SliderValueGlide::release() {
    if (!held_.has_value())
        return;
    if (isHiddenByAncestor()) {
        waited_ = 0;
        startTimer(kRevealTickMs);
        return;
    }
    start();
}

void SliderValueGlide::timerCallback() {
    if (isHiddenByAncestor() && ++waited_ < kLongestWaitTicks)
        return;
    stopTimer();
    start();
}

void SliderValueGlide::start() {
    if (!held_.has_value())
        return;
    const auto from = *held_;
    tween().retarget(kValue, {(float)from, 0.0f}, {(float)resting_, 0.0f}, /*fadeWhenReduced=*/true);
    held_.reset();
    frame();
}

bool SliderValueGlide::isHiddenByAncestor() const {
    for (auto* parent = slider_.getParentComponent(); parent != nullptr; parent = parent->getParentComponent())
        if (parent->getAlpha() <= 0.0f)
            return true;
    return false;
}

void SliderValueGlide::glideFrom(double proportion) {
    stopTimer();
    pointerOnly_ = true;
    hold(juce::jlimit(0.0, 1.0, proportion));
    start();
}

void SliderValueGlide::land() {
    if (!held_.has_value() && (tween_ == nullptr || !tween_->isAnimating()))
        return;
    stopTimer();
    held_.reset();
    if (tween_ != nullptr)
        tween_->clear();
    frame();
}

// Draws the slider, its value box, and what its parent paints around it. The box counts along with the knob; one the
// user is typing in is left alone.
void SliderValueGlide::frame() {
    const bool active = isActive();
    pointerOnly_ = pointerOnly_ && active;
    const double value = active ? slider_.proportionOfLengthToValue(drawnProportion()) : slider_.getValue();
    for (auto* child : slider_.getChildren())
        if (auto* box = dynamic_cast<juce::Label*>(child); box != nullptr && !box->isBeingEdited()) {
            if (active && !pointerOnly_)
                box->setText(slider_.getTextFromValue(value), juce::dontSendNotification);
            else
                slider_.updateText();
            box->setAlpha(alpha());
        }
    if (onDrawnValue)
        onDrawnValue(value);
    slider_.repaint();
    if (auto* parent = slider_.getParentComponent())
        parent->repaint(slider_.getBounds().expanded(kRingMargin));
}

void SliderValueGlide::forceAnimateForTest(bool force) {
    forced_ = force;
    if (tween_ != nullptr)
        tween_->forceAnimateForTest(force);
}

void SliderValueGlide::stepForTest(double ms) {
    if (tween_ != nullptr)
        tween_->stepForTest(ms);
}

SliderGlideBracket::SliderGlideBracket() {
    for (auto* glide : liveGlides()) {
        const double drawn = glide->drawnProportion();
        byId_[glide->id_] = {glide->key_, drawn};
        if (glide->key_.isNotEmpty())
            byKey_[glide->key_] = drawn;
    }
}

void SliderGlideBracket::hold() {
    refreshPolledSliders();
    const auto live = liveGlides(); // a frame may rebuild a readout
    for (auto* glide : live) {
        std::optional<double> from;
        // A slider the restore bound to something else (a mixer column reused for another channel) is not the same one.
        if (const auto same = byId_.find(glide->id_); same != byId_.end() && same->second.key == glide->key_)
            from = same->second.proportion;
        else if (const auto rebuilt = byKey_.find(glide->key_); glide->key_.isNotEmpty() && rebuilt != byKey_.end())
            from = rebuilt->second;
        auto& slider = glide->slider_;
        if (!from.has_value() || (!glide->forced_ && !forceAll && !slider.isShowing()) || slider.isMouseButtonDown())
            continue;
        if (std::abs(*from - slider.valueToProportionOfLength(slider.getValue())) < kMovedBy)
            continue;
        glide->pointerOnly_ = false;
        glide->hold(*from);
        held_.push_back(glide->id_);
    }
}

// By id, looked up again each time: a re-read may destroy another slider.
void SliderGlideBracket::refreshPolledSliders() {
    std::vector<std::uint64_t> ids;
    for (const auto* glide : liveGlides())
        if (glide->refreshFromModel)
            ids.push_back(glide->id_);
    for (const auto id : ids)
        for (auto* glide : liveGlides())
            if (glide->id_ == id) {
                if (glide->forced_ || forceAll || glide->slider_.isShowing())
                    // A copy: the re-read may set the hook again while it runs.
                    std::function<void()>(glide->refreshFromModel)();
                break;
            }
}

void SliderGlideBracket::release() {
    const auto live = liveGlides();
    for (auto* glide : live)
        if (std::find(held_.begin(), held_.end(), glide->id_) != held_.end())
            glide->release();
}

// ---- The slider ----

RestoreGlidingSlider::RestoreGlidingSlider() = default;
RestoreGlidingSlider::RestoreGlidingSlider(SliderStyle style, TextEntryBoxPosition textBox)
    : juce::Slider(style, textBox) {}
RestoreGlidingSlider::~RestoreGlidingSlider() = default;

void RestoreGlidingSlider::glideOnRestore(const juce::String& key) {
    if (glide_ == nullptr)
        glide_ = std::make_unique<SliderValueGlide>(*this);
    glide_->setKey(key);
}

void RestoreGlidingSlider::stopGlidingOnRestore() { glide_.reset(); }

void RestoreGlidingSlider::landGlide() {
    if (glide_ != nullptr)
        glide_->land();
}

void RestoreGlidingSlider::mouseDown(const juce::MouseEvent& e) {
    landGlide(); // the pointer takes hold of the value, not of its picture
    juce::Slider::mouseDown(e);
}

// juce::Slider asks valueToProportionOfLength() where to draw its thumb, so only the answer it gets while painting
// trails; a drag, a key and a screen reader get the real one.
void RestoreGlidingSlider::paint(juce::Graphics& g) {
    const juce::ScopedValueSetter<bool> painting(painting_, glide_ != nullptr && glide_->isActive());
    const float alpha = painting_ ? glide_->alpha() : 1.0f;
    if (alpha < 1.0f)
        g.beginTransparencyLayer(alpha);
    juce::Slider::paint(g);
    if (alpha < 1.0f)
        g.endTransparencyLayer();
}

double RestoreGlidingSlider::valueToProportionOfLength(double value) {
    if (painting_) {
        const juce::ScopedValueSetter<bool> asked(painting_, false);
        return glide_->drawnProportion();
    }
    return juce::Slider::valueToProportionOfLength(value);
}

void RestoreGlidingSlider::valueChanged() {
    if (glide_ != nullptr)
        glide_->land();
}

namespace {
SliderValueGlide* glideOf(const juce::Slider& slider) {
    const auto* gliding = dynamic_cast<const RestoreGlidingSlider*>(&slider);
    return gliding != nullptr ? gliding->valueGlide() : nullptr;
}
} // namespace

SliderValueGlide* valueGlideOf(const juce::Slider& slider) { return glideOf(slider); }

void glideOnRestore(juce::Slider& slider, const juce::String& key, std::function<void(double)> onDrawnValue) {
    if (auto* gliding = dynamic_cast<RestoreGlidingSlider*>(&slider)) {
        gliding->glideOnRestore(key);
        gliding->valueGlide()->onDrawnValue = std::move(onDrawnValue);
    }
}

void refreshBeforeGlide(juce::Slider& slider, std::function<void()> refresh) {
    if (auto* glide = glideOf(slider))
        glide->refreshFromModel = std::move(refresh);
}

double drawnProportionOf(juce::Slider& slider) {
    if (auto* glide = glideOf(slider))
        return glide->drawnProportion();
    return slider.valueToProportionOfLength(slider.getValue());
}

double drawnValueOf(juce::Slider& slider) {
    return isValueGliding(slider) ? slider.proportionOfLengthToValue(drawnProportionOf(slider)) : slider.getValue();
}

bool isValueGliding(const juce::Slider& slider) {
    const auto* glide = glideOf(slider);
    return glide != nullptr && glide->isActive();
}

float drawnAlphaOf(const juce::Slider& slider) {
    const auto* glide = glideOf(slider);
    return glide != nullptr ? glide->alpha() : 1.0f;
}

} // namespace synth::ui
