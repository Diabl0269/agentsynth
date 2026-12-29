// ControllerSurfaceCellJob.cpp (docs/control/midi-remote-launch-control-xl3.md#in-the-controllers-panel): a cell whose
// control has a job of its own. The job changes in place, never by a rebuild, so the label can fade into the next one
// and the widget can glide to the next value; the owning surface runs both animations (ControllerSurfaceJobs.cpp).

#include "ControllerSurfaceCell.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BipolarMark.h"
#include "UI/Theme/ReadableText.h"

#include <cmath>

namespace synth::ui {

using State = ControllerCellLook::State;

namespace {
// A step this small is the control moving, drawn as it comes; more is a jump (another channel, an undo).
constexpr float kGlideFrom = 0.02f;
} // namespace

juce::Component* ControllerSurfaceCell::getWidgetForTest() const noexcept {
    if (slider_ != nullptr)
        return slider_.get();
    return button_.get();
}

void ControllerSurfaceCell::showValue(float value) {
    shownValue_ = value;
    if (slider_ != nullptr)
        slider_->setValue((double)value, juce::dontSendNotification);
    else if (button_ != nullptr)
        button_->setToggleState(lastValue_ > 0.5f, juce::dontSendNotification);
}

bool ControllerSurfaceCell::setJob(const juce::String& assignmentLabel, bool isWarningLabel, bool isMapped,
                                   std::optional<ControllerCellLook> look, bool animate) {
    if (assignmentLabel == assignmentLabel_ && isWarningLabel == assignmentIsWarning_ && isMapped == mapped_ &&
        look == look_)
        return false;
    // Restarted part way, the label that is more visible is the one that fades out.
    if (labelMix_ >= 0.5f)
        leaving_ = {assignmentLabel_, assignmentIsWarning_, look_};
    assignmentLabel_ = assignmentLabel;
    assignmentIsWarning_ = isWarningLabel;
    mapped_ = isMapped;
    look_ = std::move(look);
    labelMix_ = labelMixFrom_ = animate ? 0.0f : 1.0f;
    if (!animate)
        showLook(targetLook());
    describe();
    repaint();
    return true;
}

ControllerSurfaceCell::WidgetLook ControllerSurfaceCell::targetLook() const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    if (!look_)
        return {colors.accent, 1.0f, 0.0f};
    const bool idle = look_->state == State::idle;
    return {idle ? colors.textDisabled : look_->valueColour, idle ? 0.0f : 1.0f, look_->centred ? 1.0f : 0.0f};
}

// The widget's own colours, over the theme's: cleared again when the control goes back to having no job. A resting
// widget is a disabled one; on the way there or back it is enabled and see-through by the same amount, so the swap at
// the end of the fade shows nothing.
void ControllerSurfaceCell::showLook(const WidgetLook& look) {
    shownLook_ = look;
    auto* widget = getWidgetForTest();
    if (widget == nullptr)
        return;
    const bool resting = look.presence <= 0.0f;
    const bool ownColour = look_ && !resting;
    if (slider_ != nullptr) {
        auto& properties = slider_->getProperties();
        if (ownColour)
            properties.set(synth::theme::kKnobValueColourProperty, (int)look.colour.getARGB());
        else
            properties.remove(synth::theme::kKnobValueColourProperty);
        synth::theme::setBipolarMark(*slider_, look.centred);
    } else if (ownColour) {
        button_->setColour(juce::TextButton::buttonOnColourId, look.colour);
    } else {
        button_->removeColour(juce::TextButton::buttonOnColourId);
    }
    constexpr float dim = synth::theme::AppLookAndFeel::kDisabledControlAlpha;
    widget->setEnabled(!resting);
    widget->setAlpha(resting ? 1.0f : dim + look.presence * (1.0f - dim));
    widget->repaint();
}

// The inert widget inside is what a screen reader meets, so it carries what the control does; hovering the cell shows
// the same.
void ControllerSurfaceCell::describe() {
    juce::String does = assignmentLabel_;
    if (look_) {
        if (look_->state == State::own)
            does << ", your assignment";
        else if (look_->state == State::idle)
            does = "nothing to do";
        else if (look_->spoken.isNotEmpty())
            does = look_->spoken;
        if (look_->state != State::idle && look_->followsTarget && valueText_.isNotEmpty())
            does << ", " << valueText_;
    }
    if (auto* widget = getWidgetForTest())
        if (widget->getDescription() != does)
            widget->setDescription(does);
    spokenText_ = control_.name + ": " + (does.isNotEmpty() ? does : juce::String("not assigned"));
    setTooltip(spokenText_);
}

bool ControllerSurfaceCell::setJobValue(float value, const juce::String& valueText, bool animate) {
    if (valueText != valueText_) {
        valueText_ = valueText;
        describe();
    }
    const float clamped = juce::jlimit(0.0f, 1.0f, value);
    if (juce::approximatelyEqual(clamped, lastValue_))
        return false;
    lastValue_ = clamped;
    if (slider_ == nullptr || !animate || std::abs(clamped - shownValue_) < kGlideFrom) {
        glideFrom_ = clamped;
        showValue(clamped);
        return false;
    }
    return true;
}

void ControllerSurfaceCell::beginLabelFade() {
    labelMixFrom_ = labelMix_;
    lookFrom_ = shownLook_;
}

void ControllerSurfaceCell::stepLabelFade(float t) {
    const float mix = t >= 1.0f ? 1.0f : labelMixFrom_ + t * (1.0f - labelMixFrom_);
    if (mix == labelMix_)
        return;
    labelMix_ = mix;
    const auto to = targetLook();
    showLook(t >= 1.0f ? to
                       : WidgetLook{lookFrom_.colour.interpolatedWith(to.colour, t),
                                    lookFrom_.presence + t * (to.presence - lookFrom_.presence),
                                    lookFrom_.centred + t * (to.centred - lookFrom_.centred)});
    repaint();
}

void ControllerSurfaceCell::stepValueGlide(float t) {
    const float value = t >= 1.0f ? lastValue_ : glideFrom_ + t * (lastValue_ - glideFrom_);
    if (value != shownValue_)
        showValue(value);
}

void ControllerSurfaceCell::paintLabel(juce::Graphics& g, juce::Rectangle<int> area) const {
    if (labelMix_ < 1.0f)
        paintLabel(g, area, leaving_, 1.0f - labelMix_);
    paintLabel(g, area, {assignmentLabel_, assignmentIsWarning_, look_}, labelMix_);
}

void ControllerSurfaceCell::paintLabel(juce::Graphics& g, juce::Rectangle<int> area, const Label& label,
                                       float alpha) const {
    const auto& colors = synth::theme::themeOf(*this).colors;
    auto colour = colors.textPrimary.withAlpha(0.7f);
    auto font = juce::Font(juce::FontOptions(10.0f));
    if (label.look) {
        const auto readable = [&](juce::Colour c) { return synth::theme::nudgeToReadable(c, {colors.bg1}); };
        if (label.look->state == State::idle)
            colour = colors.textDisabled;
        else if (label.look->state == State::own)
            colour = readable(colors.midiMapped);
        else
            colour = readable(label.look->labelColour);
        if (label.look->state == State::own)
            font = juce::Font(juce::FontOptions(10.0f, juce::Font::bold));
    }
    if (label.warning)
        colour = colors.warning;
    g.setColour(colour.withMultipliedAlpha(alpha));
    g.setFont(font);
    g.drawFittedText(label.text, area, juce::Justification::centred, 1);
}

} // namespace synth::ui
