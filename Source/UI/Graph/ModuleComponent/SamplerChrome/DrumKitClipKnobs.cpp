// DrumKitClipKnobs.cpp -- making and placing the two clip knobs, and dimming them while no track plays the kit.
#include "UI/Graph/ModuleComponent/SamplerChrome/DrumKitClipKnobs.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/RestoreGlideKey.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr double kGlideMs = 160.0;
constexpr double kReducedMs = 80.0;
constexpr int kLineGap = 2;
constexpr int kLineHeight = 16;
constexpr const char* kNoTrackTooltip = "No track plays this kit yet, so this has nothing to change";

struct KnobWords {
    const char* paramId;
    const char* caption;
    const char* title;
    const char* tooltip;
};
constexpr std::array<KnobWords, 2> kWords{
    {{DrumKitModule::kClipDensityId, "Density", "Density, clips on this kit",
      "Density of every clip that plays this kit"},
     {DrumKitModule::kClipVariationId, "Variation", "Variation, clips on this kit",
      "Variation of every clip that plays this kit"}}};

} // namespace

int DrumKitClipKnobs::height() {
    return synth::cardbody::kLabelHeight + synth::cardbody::kKnobHeight + kLineGap + kLineHeight +
           synth::cardbody::kBlockGap;
}

DrumKitClipKnobs::DrumKitClipKnobs(const InstrumentChrome::Host& host, DrumKitModule& kit)
    : clipsPlay_(host.clipsPlay)
    , rebindLearnable_(host.rebindLearnable)
    , updater_(&knobs_[0]) {
    for (size_t i = 0; i < knobs_.size(); ++i) {
        auto& knob = knobs_[i];
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&kit, kWords[i].paramId));
        jassert(param != nullptr);
        knob.setComponentID(param->getName(100));
        knob.setTitle(kWords[i].title);
        knob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 50, 20);
        knob.setTooltip(kWords[i].tooltip);
        captions_[i].setText(kWords[i].caption, juce::dontSendNotification);
        captions_[i].setJustificationType(juce::Justification::centred);
        host.card->addAndMakeVisible(captions_[i]);
        host.card->addAndMakeVisible(knob);
        if (host.addControl)
            host.addControl(knob, knob, *param, captions_[i]);
        attachments_[i] = std::make_unique<juce::SliderParameterAttachment>(*param, knob);
        knob.glideOnRestore(restoreGlideKey(kit, *param));
        params_[i] = param;
    }
    line_.setComponentID("drumKitClipsLine");
    line_.setJustificationType(juce::Justification::centred);
    line_.setFont(synth::theme::AppLookAndFeel::uiFont(11.0f));
    line_.setMinimumHorizontalScale(0.7f);
    host.card->addAndMakeVisible(line_);
    refresh();
}

DrumKitClipKnobs::~DrumKitClipKnobs() { dimDriver_.stop(updater_); }

void DrumKitClipKnobs::releaseBindings() {
    for (auto& attachment : attachments_)
        (void)attachment.release();
}

int DrumKitClipKnobs::layout(int y, int contentX, int contentW, bool apply) {
    namespace cb = synth::cardbody;
    if (apply) {
        const int cell = contentW / cb::kKnobColumns; // the pads' knobs under it are as wide
        const int left = contentX + (contentW - cell * (int)knobs_.size()) / 2;
        for (size_t i = 0; i < knobs_.size(); ++i) {
            const int x = left + (int)i * cell;
            captions_[i].setBounds(x, y, cell, cb::kCaptionBoxHeight);
            knobs_[i].setBounds(x, y + cb::kLabelHeight, cell, cb::kKnobHeight);
        }
        line_.setBounds(contentX, y + cb::kLabelHeight + cb::kKnobHeight + kLineGap, contentW, kLineHeight);
    }
    return y + height();
}

void DrumKitClipKnobs::refresh() {
    const bool plays = clipsPlay_ && clipsPlay_();
    const juce::String words(plays ? kPlaysLine : kNoTrackLine);
    if (line_.getText() == words)
        return;
    line_.setText(words, juce::dontSendNotification);
    for (size_t i = 0; i < knobs_.size(); ++i) {
        knobs_[i].setTooltip(plays ? kWords[i].tooltip : kNoTrackTooltip);
        if (rebindLearnable_) // the MIDI Learn registry keeps the control's own tooltip
            rebindLearnable_(knobs_[i], params_[i]);
    }
    dimTo(plays ? 1.0f : kDimmedAlpha);
}

void DrumKitClipKnobs::dimTo(float target) {
    if (juce::exactlyEqual(target, dimTarget_))
        return;
    dimTarget_ = target;
    dimDriver_.stop(updater_);
    const float from = knobs_[0].getAlpha();
    const auto apply = [this](float alpha) {
        for (size_t i = 0; i < knobs_.size(); ++i) {
            knobs_[i].setAlpha(alpha);
            captions_[i].setAlpha(alpha);
        }
    };
    if (animationsOff() || !knobs_[0].isShowing()) {
        apply(target);
        return;
    }
    dimDriver_.start(
        updater_, prefersReducedMotion() ? kReducedMs : kGlideMs, easeOutCubic,
        [apply, from, target](float t) { apply(from + (target - from) * t); }, [apply, target] { apply(target); });
}

} // namespace synth::ui
