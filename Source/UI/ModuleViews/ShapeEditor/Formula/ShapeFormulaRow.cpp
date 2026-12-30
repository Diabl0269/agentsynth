#include "ShapeFormulaRow.h"
#include "UI/Layout/AppShortcutRelay.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr std::size_t kRemembered = 32;
constexpr const char* kTip =
    "The curve as maths with x from -1 to 1: + - * / ^, brackets, sin cos tan abs sqrt exp log min max floor sign, pi";
} // namespace

ShapeFormulaRow::ShapeFormulaRow() {
    setComponentID("shapeFormulaRow");
    field_.setComponentID("shapeFormula");
    field_.setTitle("Formula of the curve");
    field_.setTooltip(kTip);
    field_.setPrefix(1.0f);
    field_.setMaxLines(kLines);
    field_.setSelectAllWhenFocused(false);
    field_.onTextChange = [this] { read(); };
    field_.onReturnKey = [this] {
        finish();
        if (shape_.getProblem().isNotEmpty() && onProblem)
            onProblem(shape_.getProblem());
    };
    field_.onFocusLost = [this] { finish(); };
    field_.leavesToOwner = [this](const juce::KeyPress& key) {
        if (!historyKeyFor(shortcutsReachableFrom(anchor_), key).has_value())
            return false;
        finish();
        return true;
    };
    bubbleEscapeToParents(field_);
    removeHiddenTabStops(field_);
    addAndMakeVisible(field_);
    lookAndFeelChanged();
}

void ShapeFormulaRow::setWave(const LfoCustomWave& wave) {
    if ((shape_.isUsable() && shape_.getPicture() == wave) || typing_)
        return;
    field_.setEnabled(true);
    const auto known =
        std::find_if(typed_.begin(), typed_.end(), [&wave](const auto& typed) { return typed.getPicture() == wave; });
    if (known != typed_.end())
        shape_ = *known;
    else
        shape_.draw(wave);
    if (field_.getFormula() != shape_.getText())
        field_.setFormula(shape_.getText());
    describe();
    field_.idealHeight(); // shows or hides the scroll bar
}

void ShapeFormulaRow::showNone(const juce::String& why) {
    if (typing_)
        return;
    shape_ = {};
    if (field_.getFormula().isNotEmpty())
        field_.setFormula({});
    field_.setEnabled(false);
    describe();
    field_.setDescription(why);
    field_.setTooltip(why);
    field_.idealHeight(); // shows or hides the scroll bar
}

// The field reports a change in a later message, so what needs the text now asks here first.
void ShapeFormulaRow::read() {
    const auto text = field_.getFormula();
    if (text == shape_.getText())
        return;
    if (!typing_) {
        typing_ = true;
        if (onStart)
            onStart();
    }
    shape_.type(text);
    if (shape_.isUsable() && onWave)
        onWave(shape_.getPicture());
    describe();
    field_.idealHeight(); // shows or hides the scroll bar
}

void ShapeFormulaRow::finish() {
    read();
    if (!typing_)
        return;
    typing_ = false;
    if (shape_.isUsable()) {
        typed_.push_back(shape_);
        if (typed_.size() > kRemembered)
            typed_.erase(typed_.begin());
    }
    if (onEnd)
        onEnd();
}

void ShapeFormulaRow::describe() {
    const auto& problem = shape_.getProblem();
    const auto match = shape_.isDrawn() ? shape_.getMatchText() : juce::String();
    field_.setDescription(problem.isNotEmpty() ? problem : match);
    field_.setTooltip(match.isNotEmpty() ? match + ". " + kTip : juce::String(kTip));
    repaint();
}

void ShapeFormulaRow::resized() {
    field_.setBounds(getLocalBounds().withSizeKeepingCentre(getWidth(), juce::jmax(1, getHeight() - 4)));
    field_.idealHeight(); // shows or hides the scroll bar
}

// A height that followed the text would move the curve's grid under the pointer after every stroke.
int ShapeFormulaRow::getWantedHeight() const { return field_.heightOf(kLines) + 4; }

void ShapeFormulaRow::lookAndFeelChanged() {
    const auto& theme = theme::themeOf(*this);
    field_.setTextFont(juce::FontOptions(theme.type.monoFamily, 11.0f, juce::Font::plain));
    field_.setColour(juce::TextEditor::backgroundColourId, theme.colors.bg0);
    field_.setColour(juce::TextEditor::outlineColourId, theme.colors.border);
    field_.setTextColour(theme.colors.textPrimary);
    field_.idealHeight(); // shows or hides the scroll bar
}

void ShapeFormulaRow::paintOverChildren(juce::Graphics& g) {
    if (shape_.getProblem().isEmpty())
        return;
    const auto& theme = theme::themeOf(*this);
    g.setColour(theme.colors.error);
    g.drawRoundedRectangle(field_.getBounds().toFloat().reduced(0.75f), theme.metrics.pillRadius, 1.5f);
}

} // namespace synth::ui
