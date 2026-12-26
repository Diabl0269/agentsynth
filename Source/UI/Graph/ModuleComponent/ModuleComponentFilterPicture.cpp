// ModuleComponentFilterPicture.cpp -- the Filter card's picture: a row of the Show Spectrum and Show Response icon
// toggles on top of the card, then the response view under it. Hiding the picture folds it away and leaves the row
// (so it can be shown again), fading with the card's block fade and height. The picture is card
// chrome, not a layout item: its choice is the module's CardViewState (ModuleComponentCardView.cpp).
// docs/layout/filter-picture.md.
#include "ModuleComponent.h"
#include "Modules/FilterModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Graph/CardWidgets/CardIconToggle.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Layout/KeyGlide/RestoreGlidingSlider.h"
#include "UI/ModuleViews/FrequencyResponseComponent.h"

namespace {
constexpr int kPictureHeight = synth::cardbody::kFilterPictureHeight;
constexpr int kStripHeight = synth::cardbody::kFilterPictureStripHeight;
constexpr int kIconGap = 4;
} // namespace

void ModuleComponent::createFilterPicture() {
    auto* filter = dynamic_cast<FilterModule*>(module);
    if (filter == nullptr)
        return;
    freqResponseComponent = std::make_unique<FrequencyResponseComponent>(*filter);
    freqResponseComponent->drawnControl = [this](const char* paramId) -> std::optional<synth::ui::DrawnControl> {
        const auto* body = getCardBody();
        auto* knob = body != nullptr ? dynamic_cast<juce::Slider*>(body->findWidget(paramId)) : nullptr;
        if (knob == nullptr || !synth::ui::isValueGliding(*knob))
            return std::nullopt;
        return synth::ui::DrawnControl{synth::ui::drawnProportionOf(*knob),
                                       knob->valueToProportionOfLength(knob->getValue()),
                                       (float)synth::ui::drawnValueOf(*knob), synth::ui::drawnAlphaOf(*knob)};
    };
    addAndMakeVisible(freqResponseComponent.get()); // shown by default; restoreCardView() hides it for a card that was

    freqResponseToggle = std::make_unique<synth::ui::CardIconToggle>(synth::ui::CardIconToggle::Glyph::response,
                                                                     synth::cardbody::kShowResponseText,
                                                                     synth::ui::actiontext::kShowResponseTip);
    freqResponseToggle->setToggleState(true, juce::dontSendNotification);
    freqResponseToggle->onClick = [this] { setResponseShown(freqResponseToggle->getToggleState()); };
    addAndMakeVisible(freqResponseToggle.get());

    spectrumToggle = std::make_unique<synth::ui::CardIconToggle>(synth::ui::CardIconToggle::Glyph::spectrum,
                                                                 synth::ui::actiontext::kShowSpectrum,
                                                                 synth::ui::actiontext::kShowSpectrumFilterTip);
    spectrumToggle->setToggleState(false, juce::dontSendNotification);
    spectrumToggle->onClick = [this] { setSpectrumShown(spectrumToggle->getToggleState()); };
    addAndMakeVisible(spectrumToggle.get()); // fades with the picture
    attachBlockFade(responseFade_, {freqResponseComponent.get(), spectrumToggle.get()});
    responseFade_.get()->snapTo(true); // a new card starts with the picture shown, no fade-in
    // The icons sit over the picture, so they paint after it.
    spectrumToggle->toFront(false);
    freqResponseToggle->toFront(false);
}

int ModuleComponent::layoutFilterPicture(int y, int contentX, int contentW, bool apply) {
    if (freqResponseComponent == nullptr)
        return y;
    const int height = blockHeight(responseFade_, kPictureHeight);
    if (apply) {
        freqResponseComponent->setBounds(contentX, y + kStripHeight, contentW, height);
        // The icons stand in a row above the picture, flush with its right edge, so they cover nothing of it. Response
        // is at the end whether the picture is shown or folded; Spectrum beside it, only while shown.
        constexpr int kSize = synth::ui::CardIconToggle::kSize;
        const int right = contentX + contentW;
        const int top = y + (kStripHeight - kSize) / 2;
        const auto room = synth::ui::kCardChipRoom;
        freqResponseToggle->setBounds(juce::Rectangle<int>(right - kSize, top, kSize, kSize).expanded(room));
        spectrumToggle->setBounds(juce::Rectangle<int>(right - 2 * kSize - kIconGap, top, kSize, kSize).expanded(room));
    }
    return y + kStripHeight + height;
}
