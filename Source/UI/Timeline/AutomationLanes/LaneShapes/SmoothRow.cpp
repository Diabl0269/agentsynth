// Concern: the Smooth row's bar, its percent readout and its keys.
#include "SmoothRow.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kEdge = 10;
constexpr int kNameWidth = 56;
constexpr int kPercentWidth = 36;
constexpr double kStep = 0.05;
constexpr double kFineStep = 0.01;
} // namespace

class SmoothRow::Bar : public juce::Slider {
public:
    explicit Bar(SmoothRow& row)
        : juce::Slider(juce::Slider::LinearHorizontal, juce::Slider::NoTextBox)
        , row_(row) {}

    bool keyPressed(const juce::KeyPress& key) override { return row_.nudge(key); }
    void focusGained(FocusChangeType) override {
        if (row_.onFocus)
            row_.onFocus();
        row_.repaint();
    }
    void focusLost(FocusChangeType) override { row_.repaint(); }

private:
    SmoothRow& row_;
};

SmoothRow::SmoothRow(double value)
    : bar_(std::make_unique<Bar>(*this)) {
    setComponentID("smoothRow");
    bar_->setComponentID("smoothSlider");
    bar_->setTitle("Smooth");
    bar_->setTooltip("Smooth: how far each step glides into its value");
    bar_->setRange(0.0, 1.0, kFineStep);
    bar_->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + "%"; };
    bar_->setValue(value, juce::dontSendNotification);
    bar_->setWantsKeyboardFocus(true);
    bar_->onValueChange = [this] {
        repaint();
        if (onChange)
            onChange(bar_->getValue());
    };
    bar_->onDragStart = [this] {
        if (onDragStart)
            onDragStart();
    };
    bar_->onDragEnd = [this] {
        if (onDragEnd)
            onDragEnd();
    };
    addAndMakeVisible(*bar_);
    setSize(200, kHeight);
}

SmoothRow::~SmoothRow() = default;

juce::Slider& SmoothRow::getSlider() noexcept { return *bar_; }
double SmoothRow::getValue() const { return bar_->getValue(); }
juce::String SmoothRow::percentText() const { return bar_->getTextFromValue(bar_->getValue()); }

bool SmoothRow::nudge(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    const auto mods = key.getModifiers();
    if ((code != juce::KeyPress::leftKey && code != juce::KeyPress::rightKey) || mods.isCommandDown() ||
        mods.isCtrlDown() || mods.isAltDown())
        return false;
    const double step = mods.isShiftDown() ? kFineStep : kStep;
    bar_->setValue(bar_->getValue() + (code == juce::KeyPress::rightKey ? step : -step), juce::sendNotificationSync);
    return true;
}

void SmoothRow::setKeyed(bool keyed) {
    if (keyed_ == keyed)
        return;
    keyed_ = keyed;
    repaint();
}

void SmoothRow::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    auto area = getLocalBounds().reduced(kEdge, 0);
    g.setFont(juce::Font(juce::FontOptions(theme.type.uiFamily, theme.type.label + 1.0f, juce::Font::plain)));
    g.setColour(theme.colors.textPrimary);
    g.drawText("Smooth", area.removeFromLeft(kNameWidth), juce::Justification::centredLeft, false);
    g.setColour(theme.colors.textMuted);
    g.drawText(percentText(), area.removeFromRight(kPercentWidth), juce::Justification::centredRight, false);
}

void SmoothRow::paintOverChildren(juce::Graphics& g) {
    const auto ring = getLocalBounds().toFloat().reduced(1.0f);
    if (keyed_) {
        g.setColour(synth::theme::themeOf(*this).colors.accent);
        g.drawRoundedRectangle(ring, 4.0f, 1.5f);
        return;
    }
    paintFocusRing(g, ring, *bar_, 4.0f);
}

void SmoothRow::resized() {
    bar_->setBounds(getLocalBounds().reduced(kEdge, 3).withTrimmedLeft(kNameWidth).withTrimmedRight(kPercentWidth));
}

} // namespace synth::ui
