#include "EQSuggestBar.h"
#include "UI/Controls/FineDrag/FineDragSlider.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/ActionGlyphs.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kGap = 8;
constexpr int kValueWidth = 42;
constexpr int kPhonesWidth = 16;
constexpr int kSwitchWidth = 118;
constexpr int kDismissWidth = 66;
constexpr int kApplyWidth = 58;
constexpr int kLongestSlider = 220;
constexpr const char* kHearTip = "Before plays your EQ as it is, After plays it with the suggestion";

juce::Font labelFont() { return synth::theme::AppLookAndFeel::uiFont(12.0f); }

class AmountSlider : public FineDragSlider {
public:
    AmountSlider()
        : FineDragSlider(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox) {
        setRange(0.0, 100.0, 1.0);
        setTextValueSuffix(" %");
        setWantsKeyboardFocus(true); // a slider without a text box is no Tab stop by itself
    }
    bool keyPressed(const juce::KeyPress& key) override {
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
            return false;
        const double step = mods.isShiftDown() ? 1.0 : 5.0;
        const int code = key.getKeyCode();
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::downKey)
            setValue(getValue() - step, juce::sendNotificationSync);
        else if (code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey)
            setValue(getValue() + step, juce::sendNotificationSync);
        else if (code == juce::KeyPress::homeKey)
            setValue(0.0, juce::sendNotificationSync);
        else if (code == juce::KeyPress::endKey)
            setValue(100.0, juce::sendNotificationSync);
        else
            return false;
        return true;
    }
};
} // namespace

EQSuggestBar::EQSuggestBar()
    : amount_(std::make_unique<AmountSlider>())
    , hear_(std::make_unique<CardSegmentedSwitch>("Hear", juce::StringArray{"Before", "After"})) {
    setComponentID("eqSuggestBar");
    setInterceptsMouseClicks(false, true); // its empty parts are the window's
    amount_->setComponentID("eqSuggestAmount");
    amount_->setTitle("Amount");
    amount_->setTooltip("How much of the suggestion to use. At 0 % your curve stays as it is");
    amount_->setDoubleClickReturnValue(true, 100.0);
    amount_->onValueChange = [this] { amountChanged(); };
    hear_->setComponentID("eqSuggestHear");
    hear_->setTooltip(kHearTip);
    hear_->onChange = [this](int index) {
        if (onHear)
            onHear(index == 1);
    };
    dismiss_.setComponentID("eqSuggestDismiss");
    dismiss_.setTooltip("Drop the suggestion and leave your curve as it is");
    dismiss_.onClick = [this] {
        if (onDismiss)
            onDismiss();
    };
    apply_.setComponentID("eqSuggestApply");
    apply_.setTooltip("Add these bands to your EQ. One undo takes them all out again");
    apply_.onClick = [this] {
        if (onApply)
            onApply();
    };
    for (juce::Component* child :
         std::initializer_list<juce::Component*>{amount_.get(), hear_.get(), &dismiss_, &apply_})
        addAndMakeVisible(child);
    for (auto* button : {&dismiss_, &apply_}) {
        button->setWantsKeyboardFocus(true);
        button->getProperties().set(synth::theme::AppLookAndFeel::kTextFontHeightProperty, 12);
    }
    setValues(1.0f, true);
    applyColours();
}

EQSuggestBar::~EQSuggestBar() = default;

void EQSuggestBar::setValues(float amount, bool after) {
    amount_->setValue((double)amount * 100.0, juce::dontSendNotification);
    hear_->setSelectedIndex(after ? 1 : 0, juce::dontSendNotification);
    followAmount();
}

void EQSuggestBar::followAmount() {
    amountText_ = juce::String((int)amount_->getValue()) + " %";
    apply_.setEnabled(amount_->getValue() > 0.0); // nothing to add, and no empty undo step
    repaint();
}

bool EQSuggestBar::setCanHear(bool canHear) {
    if (canHear == hear_->isEnabled())
        return false;
    hear_->setEnabled(canHear);
    hear_->setTooltip(canHear ? kHearTip : "The EQ does not play now, so both sound the same");
    repaint();
    return true;
}

void EQSuggestBar::amountChanged() {
    const float amount = (float)(amount_->getValue() / 100.0);
    followAmount();
    if (onAmount)
        onAmount(amount, amount_->isMouseButtonDown());
}

void EQSuggestBar::applyColours() {
    const auto& colors = synth::theme::themeOf(*this).colors;
    apply_.setColour(juce::TextButton::buttonColourId, colors.accent);
    apply_.setColour(juce::TextButton::textColourOffId, colors.bg0);
}

bool EQSuggestBar::keyPressed(const juce::KeyPress& key) {
    if (!key.isKeyCode(juce::KeyPress::returnKey) || !hear_->hasKeyboardFocus(false) || !hear_->isEnabled())
        return false;
    hear_->setSelectedIndex(1 - hear_->getSelectedIndex(), juce::sendNotificationSync);
    return true;
}

void EQSuggestBar::resized() {
    auto area = getLocalBounds();
    apply_.setBounds(area.removeFromRight(kApplyWidth));
    area.removeFromRight(kGap);
    dismiss_.setBounds(area.removeFromRight(kDismissWidth));
    area.removeFromRight(kGap);
    labelArea_ = area.removeFromLeft((int)std::ceil(juce::GlyphArrangement::getStringWidth(labelFont(), "Amount")) + 6);
    const int afterSlider = kValueWidth + 2 * kGap + kPhonesWidth + kSwitchWidth;
    amount_->setBounds(area.removeFromLeft(juce::jlimit(0, kLongestSlider, area.getWidth() - afterSlider)));
    valueArea_ = area.removeFromLeft(kValueWidth);
    area.removeFromLeft(kGap);
    iconArea_ = area.removeFromLeft(kPhonesWidth);
    area.removeFromLeft(kGap / 2);
    hear_->setBounds(area.removeFromLeft(kSwitchWidth));
}

void EQSuggestBar::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.setFont(labelFont());
    g.setColour(colors.textMuted);
    g.drawText("Amount", labelArea_, juce::Justification::centredLeft, false);
    g.setColour(colors.textPrimary);
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::plain)));
    g.drawText(amountText_, valueArea_, juce::Justification::centredRight, false);
    paintHeadphonesGlyph(g, iconArea_.toFloat().withSizeKeepingCentre(14.0f, 14.0f),
                         colors.textMuted.withMultipliedAlpha(hear_->isEnabled() ? 1.0f : 0.5f));
}

} // namespace synth::ui
