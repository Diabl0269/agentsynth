#include "UI/Assistant/AIChatComponent/UsageCard.h"
#include "UI/Assistant/ChatPalette.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth {

namespace {

constexpr int kUsageGap = 6;

int wrappedHeight(const juce::Label& label, int width) {
    juce::AttributedString text;
    text.append(label.getText(), label.getFont(), juce::Colours::white);
    text.setWordWrap(juce::AttributedString::byWord);
    juce::TextLayout layout;
    layout.createLayout(text, (float)width);
    return juce::roundToInt(std::ceil(layout.getHeight())) + 2;
}

void setUpLabel(juce::Label& label, const juce::String& id, const juce::String& text, juce::Font font,
                juce::Colour colour) {
    label.setComponentID(id);
    label.setText(text, juce::dontSendNotification);
    label.setFont(font);
    label.setColour(juce::Label::textColourId, colour);
    label.setJustificationType(juce::Justification::topLeft);
    label.setMinimumHorizontalScale(1.0f);
    label.setBorderSize({});
    label.setInterceptsMouseClicks(false, false);
}

} // namespace

UsageCard::UsageCard(const UsageSummary& summary, std::function<void()> onGetPro) {
    setComponentID("aiUsageCard");
    setTitle("Usage details");
    const auto& colours = synth::theme::themeOf(*this).colors;
    const auto palette = synth::ui::chatPaletteFor(*this);
    setUpLabel(headline_, "aiUsageHeadline", summary.headline(), synth::theme::AppLookAndFeel::uiSemiBoldFont(14.0f),
               colours.textPrimary);
    setUpLabel(detail_, "aiUsageDetail", summary.detail(), synth::theme::AppLookAndFeel::uiFont(12.0f),
               palette.mutedText);
    setUpLabel(note_, "aiUsageNote", UsageSummary::costNote(), synth::theme::AppLookAndFeel::uiFont(12.0f),
               palette.mutedText);
    for (auto* label : {&headline_, &detail_, &note_}) {
        label->setTitle(label->getText());
        addAndMakeVisible(*label);
    }
    if (!summary.pro) {
        getPro_ = std::make_unique<synth::ui::TextLinkButton>(UsageSummary::getProText(), juce::Justification::centred,
                                                              synth::ui::TextLinkRole::Primary);
        getPro_->setComponentID("aiUsageGetPro");
        getPro_->setTitle(UsageSummary::getProText());
        getPro_->setTooltip("Open the upgrade page in your browser");
        getPro_->setWantsKeyboardFocus(true);
        getPro_->onClick = [onGetPro = std::move(onGetPro)] {
            if (onGetPro)
                onGetPro();
        };
        addAndMakeVisible(*getPro_);
    }
    setSize(kWidth, layoutHeight(false));
}

int UsageCard::layoutHeight(bool apply) {
    const int inner = kWidth - 2 * kPad;
    int y = kPad;
    const auto place = [&](juce::Component& c, int h) {
        if (apply)
            c.setBounds(kPad, y, inner, h);
        y += h + kUsageGap;
    };
    place(headline_, 20);
    place(detail_, wrappedHeight(detail_, inner));
    place(note_, wrappedHeight(note_, inner));
    if (getPro_ != nullptr)
        place(*getPro_, synth::ui::kTextLinkPrimaryHeight);
    return y - kUsageGap + kPad;
}

void UsageCard::resized() { layoutHeight(true); }

} // namespace synth
