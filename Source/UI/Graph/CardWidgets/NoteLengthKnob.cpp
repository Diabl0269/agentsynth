// NoteLengthKnob.cpp -- the note-division knob: its travel is the list's lengths, in the parameter's current feel (the
// slider's value is still the parameter's own index), and the S | T | D picker under it writes the feel.
#include "NoteLengthKnob.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include <cmath>

namespace synth::ui {

namespace {

constexpr const char* kFeelTooltip = "Feel: S straight, T triplet, D dotted";
constexpr const char* kLongLengthTooltip = "Triplet and dotted stop at 1/1";
constexpr float kLongNameScale = 0.7f; // "1/128D" fits the knob's value box

} // namespace

NoteLengthKnob::Picker::Picker(NoteLengthKnob& knob)
    : CardSegmentedSwitch("Feel", juce::StringArray{"S", "T", "D"})
    , owner(knob) {
    setTooltip(kFeelTooltip);
}

NoteLengthKnob::NoteLengthKnob()
    : picker_(*this) {
    setValueBoxMinimumScale(kLongNameScale);
}

NoteLengthKnob::~NoteLengthKnob() = default;

// The feel an index asked for ends up in. The parameter's own index, and one shown without an edit, keep the feel they
// have; anything else is a drag, the wheel or a key, which moves within the feel on show. Not the parameter's feel: a
// snapshot blend moves that under a knob that rests.
int NoteLengthKnob::feelFor(int index) const {
    return steps_.feelOf(showing_ || index == param_->getIndex() ? index : juce::roundToInt(getValue()));
}

std::unique_ptr<juce::ParameterAttachment>
NoteLengthKnob::bindTo(juce::AudioParameterChoice& param, const juce::String& name, std::shared_ptr<bool> alive) {
    const auto split = NoteLengthSteps::of(param.choices);
    jassert(split.has_value());
    if (!split.has_value())
        return nullptr;
    steps_ = *split;
    param_ = &param;
    alive_ = alive;
    const auto snap = [this, steps = steps_](double value) {
        const int feel = feelFor(juce::jlimit(0, param_->choices.size() - 1, juce::roundToInt(value)));
        return double(
            juce::jlimit(steps.start[feel], steps.start[feel] + steps.count[feel] - 1, juce::roundToInt(value)));
    };
    juce::NormalisableRange<double> range(
        0.0, double(param.choices.size() - 1),
        [this, steps = steps_](double, double, double proportion) {
            const int length = juce::roundToInt(juce::jlimit(0.0, 1.0, proportion) * (steps.travel() - 1));
            return double(steps.indexOf(steps.feelOf(juce::roundToInt(getValue())), length));
        },
        [steps = steps_](double, double, double value) {
            return double(steps.lengthOf(juce::roundToInt(value))) / (steps.travel() - 1);
        },
        [snap](double, double, double value) { return snap(value); });
    range.interval = 1.0;
    setNormalisableRange(range);
    setValue(double(param.getIndex()), juce::dontSendNotification);
    stepHook = [snap](double current, int direction) -> std::optional<double> { return snap(current + direction); };

    picker_.setComponentID("feel:" + param.paramID);
    picker_.setTitle(name + " feel");
    picker_.onChange = [this](int feel) {
        if (alive_ != nullptr && *alive_ && attachment_ != nullptr && param_ != nullptr)
            attachment_->setValueAsCompleteGesture(
                float(steps_.indexOf(feel, steps_.lengthOf(juce::roundToInt(getValue())))));
    };
    auto attachment = std::make_unique<juce::ParameterAttachment>(param, [this, alive](float index) {
        if (*alive)
            showIndex(juce::roundToInt(index));
    });
    attachment_ = attachment.get();
    attachment->sendInitialUpdate();
    syncPicker();
    return attachment;
}

// The picker, the dimmed feels and the value a double-click returns to (the default length in the feel now shown).
void NoteLengthKnob::showIndex(int index) {
    const int feel = steps_.feelOf(index);
    const bool allFeels = steps_.hasAllFeels(steps_.lengthOf(index));
    picker_.setSelectedIndex(feel, juce::dontSendNotification);
    picker_.setSegmentEnabled(1, allFeels);
    picker_.setSegmentEnabled(2, allFeels);
    picker_.setTooltip(allFeels ? kFeelTooltip : kLongLengthTooltip);
    const int fallback =
        juce::roundToInt(param_->convertFrom0to1(static_cast<juce::RangedAudioParameter*>(param_)->getDefaultValue()));
    setDoubleClickReturnValue(true, double(steps_.indexOf(feel, steps_.lengthOf(fallback))));
}

void NoteLengthKnob::showWithoutEdit(int index) {
    if (param_ == nullptr || index == juce::roundToInt(getValue()))
        return;
    const double from = drawnProportionOf(*this);
    {
        const juce::ScopedValueSetter<bool> showing(showing_, true);
        setValue(double(index), juce::dontSendNotification);
    }
    showIndex(index);
    if (auto* glide = valueGlideOf(*this);
        glide != nullptr && isShowing() && std::abs(from - valueToProportionOfLength(getValue())) > 1.0e-4)
        glide->glideFrom(from);
}

bool NoteLengthKnob::keyPressed(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    if (!key.getModifiers().isAnyModifierKeyDown() &&
        (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey))
        return picker_.keyPressed(key);
    return CardKnobSlider::keyPressed(key);
}

void NoteLengthKnob::syncPicker() {
    const int width = juce::jmin(getWidth(), kPickerWidth);
    picker_.setBounds(getX() + (getWidth() - width) / 2, getBottom() + kPickerGap, width, kPickerHeight);
    picker_.setVisible(isVisible() && param_ != nullptr);
    picker_.setAlpha(getAlpha());
    picker_.setEnabled(isEnabled());
}

void NoteLengthKnob::moved() {
    CardKnobSlider::moved();
    syncPicker();
}

void NoteLengthKnob::resized() {
    CardKnobSlider::resized();
    syncPicker();
}

void NoteLengthKnob::visibilityChanged() {
    CardKnobSlider::visibilityChanged();
    syncPicker();
}

void NoteLengthKnob::alphaChanged() {
    CardKnobSlider::alphaChanged();
    syncPicker();
}

void NoteLengthKnob::enablementChanged() {
    CardKnobSlider::enablementChanged();
    syncPicker();
}

void NoteLengthKnob::parentHierarchyChanged() {
    CardKnobSlider::parentHierarchyChanged();
    if (auto* parent = getParentComponent())
        parent->addChildComponent(picker_);
    else if (auto* old = picker_.getParentComponent())
        old->removeChildComponent(&picker_);
    syncPicker();
}

} // namespace synth::ui
