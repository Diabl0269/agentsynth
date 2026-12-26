#include "FormulaPanel.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "Modules/Shapes/ShapeFormulaGrid.h"
#include "Modules/Shapes/ShapeLibrary.h"
#include "UI/Layout/ButtonTooltip.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/ModuleViews/ShapeEditor/ShapeSaveFlow.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

using synth::shapes::ShapeFormula;

namespace {

constexpr int kPad = 10;
constexpr int kGap = 7;
constexpr int kTitleHeight = 16;
constexpr int kPictureHeight = 80;
constexpr int kHintHeight = 13;
constexpr int kButtonHeight = 22;

juce::String useLabel(FormulaTarget target) {
    switch (target) {
    case FormulaTarget::Lane:
        return "Use on lane";
    case FormulaTarget::Lfo:
        return "Use in the LFO";
    case FormulaTarget::Wavetable:
        return "Use as wavetable";
    }
    return "Use";
}

juce::String useTooltip(FormulaTarget target) {
    switch (target) {
    case FormulaTarget::Lane:
        return "Draw with this shape: it fills the selected range now, or the next box you drag on a lane (Return)";
    case FormulaTarget::Lfo:
        return "Replace the selected shape's curve with this one. One undo step (Return)";
    case FormulaTarget::Wavetable:
        return "Play this as the oscillator's wavetable. One undo step (Return)";
    }
    return {};
}

} // namespace

const std::vector<FormulaExample>& formulaExamples(FormulaTarget target) {
    static const std::vector<FormulaExample> shapes{
        {"Sine", "sin(pi*x)"},
        {"Wobble that grows from the middle", "sin(3*pi*x)*x"},
        {"Ramp up", "x"},
        {"Slow start, fast end", "2*((x+1)/2)^3-1"},
        {"Dip", "2*abs(x)-1"},
        {"Four steps", "floor(2*x+2)/1.5-1"},
        {"Ringing out", "cos(6*pi*x)*exp(-2*(x+1))"},
        {"Two pulses", "sign(sin(2*pi*x))"},
    };
    static const std::vector<FormulaExample> tables{
        {"Sine that speeds up", "sin(pi*x*(1+4*w))"},
        {"Sine to square", "sin(pi*x)*(1+12*w)"},
        {"Saw to triangle", "x*(1-w)+(2*abs(x)-1)*w"},
        {"Bell harmonics", "sin(pi*x)*(1-w)+sin(7*pi*x)*w"},
        {"Narrowing pulse", "sign(x+0.9*w)"},
        {"Folded sine", "sin(pi*sin(pi*x)*(0.5+3*w))"},
        {"Sine", "sin(pi*x)"},
    };
    return target == FormulaTarget::Wavetable ? tables : shapes;
}

FormulaPanel::FormulaPanel(FormulaSetup setup)
    : setup_(std::move(setup)) {
    setComponentID("formulaPanel");
    setTitle("Formula");
    title_.setFont(theme::AppLookAndFeel::uiSemiBoldFont(12.0f));
    title_.setBorderSize({});
    hint_.setFont(theme::AppLookAndFeel::uiFont(10.0f));
    hint_.setBorderSize({});
    hint_.setComponentID("formulaHint");
    for (auto* label : {&title_, &hint_}) {
        label->setInterceptsMouseClicks(false, false);
        label->setAccessible(false); // the panel carries the title, the field the hint
        addAndMakeVisible(*label);
    }
    addAndMakeVisible(picture_);

    field_.setComponentID("formulaField");
    field_.setTitle("Formula");
    field_.setTooltip("Maths with x: + - * / ^, brackets, sin cos tan abs sqrt exp log min max floor sign, and pi");
    field_.setSelectAllWhenFocused(false);
    field_.onTextChange = [this] { read(); };
    field_.onReturnKey = [this] { use(); };
    bubbleEscapeToParents(field_);

    examples_.setComponentID("formulaExamples");
    examples_.setButtonText(juce::String::fromUTF8("Examples \xe2\x96\xbe"));
    examples_.setTitle("Examples");
    setButtonTooltip(examples_, "Start from a ready-made formula");
    examples_.onClick = [this] { openExamples(); };
    save_.setComponentID("formulaSave");
    save_.setTitle("Save");
    save_.onClick = [this] { save(); };
    setButtonTooltip(save_, setup_.target == FormulaTarget::Wavetable
                                ? "Add the pictured wave to your saved shapes, for the LFO and other shape lists"
                                : "Add this curve to your saved shapes");
    use_.setComponentID("formulaUse");
    use_.setButtonText(useLabel(setup_.target));
    use_.setTitle(use_.getButtonText());
    setButtonTooltip(use_, useTooltip(setup_.target));
    use_.onClick = [this] { use(); };

    int order = 1;
    for (juce::Component* c : std::initializer_list<juce::Component*>{&field_, &examples_, &save_, &use_}) {
        c->setExplicitFocusOrder(order++);
        c->setWantsKeyboardFocus(true);
        addAndMakeVisible(*c);
    }
    for (auto* b : {&examples_, &save_, &use_})
        b->getProperties().set(theme::AppLookAndFeel::kTextFontHeightProperty, 11);
    removeHiddenTabStops(field_);
    setFocusContainerType(juce::Component::FocusContainerType::focusContainer);
    setSize(kWidth, kHeight);
    applyFonts();
    applyColours();
    field_.setFormula(setup_.text);
    field_.moveCaretToEnd();
    read();
}

FormulaPanel::~FormulaPanel() = default;

juce::String FormulaPanel::restingHint() const {
    if (!field_.getText().containsNonWhitespaceChars())
        return "Type a formula, or start from an example";
    return setup_.target == FormulaTarget::Wavetable ? "x is the wave, w is the position in the table (0 to 1)"
                                                     : "x runs from -1 to 1 across the shape";
}

// A mistake keeps the last good picture; an empty field draws a flat line.
void FormulaPanel::read() {
    const auto variables =
        setup_.target == FormulaTarget::Wavetable ? ShapeFormula::Variables::xAndW : ShapeFormula::Variables::x;
    auto parsed = ShapeFormula::parse(field_.getFormula(), variables);
    formula_ = std::move(parsed.formula);
    mistake_ = parsed.problem.isNotEmpty();
    if (!mistake_) {
        std::vector<float> values((size_t)FormulaPicture::kSamples, 0.0f);
        if (formula_.has_value()) {
            std::vector<double> xs((size_t)FormulaPicture::kSamples);
            for (int i = 0; i < FormulaPicture::kSamples; ++i)
                xs[(size_t)i] = -1.0 + 2.0 * i / (FormulaPicture::kSamples - 1);
            values = synth::shapes::ShapeFormulaGrid(*formula_).evaluate(xs, {setup_.pictureW});
        }
        picture_.setCurve(std::move(values));
    }
    hint_.setText(mistake_ ? parsed.problem : restingHint(), juce::dontSendNotification);
    field_.setDescription(hint_.getText());
    save_.setEnabled(formula_.has_value());
    use_.setEnabled(formula_.has_value());
    applyColours();
    fitField();
    repaint();
}

// The box follows the text's lines from where it is now, so typing on never jumps; at once when motion is off or it is
// not on screen yet.
void FormulaPanel::fitField() {
    const int wanted = field_.idealHeight();
    if (wanted == fieldHeightWanted_)
        return;
    fieldHeightWanted_ = wanted;
    const double ms = motionMs(kGrowMs, 0.0);
    if (ms <= 0.0 || !isShowing()) {
        growth_.stop();
        setFieldHeight(wanted);
        return;
    }
    if (!vblank_.has_value())
        vblank_.emplace(this);
    growth_.start(
        *vblank_, ms, easeOutCubic,
        [this, from = (float)fieldHeight_, to = (float)wanted](float t) {
            setFieldHeight(juce::roundToInt(lerp(from, to, t)));
        },
        [this, wanted] { setFieldHeight(wanted); });
}

void FormulaPanel::setFieldHeight(int height) {
    fieldHeight_ = height;
    setSize(kWidth, kHeight + height - FormulaField::kOneLineHeight);
}

void FormulaPanel::setText(const juce::String& text) {
    field_.setFormula(text);
    field_.moveCaretToEnd();
    read();
}

// The field reports a change in a later message, so Use and Save read the text themselves: what is used is what is
// shown.
void FormulaPanel::use() {
    read();
    if (!formula_.has_value()) {
        juce::AccessibilityHandler::postAnnouncement(hint_.getText(),
                                                     juce::AccessibilityHandler::AnnouncementPriority::medium);
        return;
    }
    // Using can rebuild the opener, so nothing of this panel is read after the call but through the pointer.
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    const auto formula = *formula_;
    if (const auto onUse = setup_.onUse)
        onUse(formula);
    if (safe != nullptr)
        closeHostingWindow(*this);
}

void FormulaPanel::save() {
    read();
    if (formula_.has_value())
        saveShapeAskingForName(synth::shapes::ShapeKind::Lfo, "Formula",
                               synth::shapes::waveFromFormula(*formula_, setup_.pictureW));
}

juce::PopupMenu FormulaPanel::makeExamplesMenu() {
    juce::PopupMenu menu;
    const juce::Component::SafePointer<FormulaPanel> safe(this);
    for (const auto& example : formulaExamples(setup_.target)) {
        juce::PopupMenu::Item item(example.name);
        item.shortcutKeyDescription = example.text;
        item.action = [safe, text = juce::String(example.text)] {
            if (safe == nullptr)
                return;
            safe->setText(text);
            safe->field_.grabKeyboardFocus();
        };
        menu.addItem(std::move(item));
    }
    return menu;
}

void FormulaPanel::openExamples() {
    makeExamplesMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(examples_));
}

bool FormulaPanel::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::returnKey)
        return false;
    use();
    return true;
}

void FormulaPanel::applyColours() {
    const auto& theme = theme::themeOf(*this);
    const auto& c = theme.colors;
    title_.setColour(juce::Label::textColourId, c.textPrimary);
    hint_.setColour(juce::Label::textColourId, mistake_ ? c.error : c.textMuted);
    field_.setColour(juce::TextEditor::backgroundColourId, c.bg0);
    field_.setColour(juce::TextEditor::outlineColourId, c.border);
    if (field_.findColour(juce::TextEditor::textColourId) != c.textPrimary)
        field_.applyColourToAllText(c.textPrimary); // it lays the whole text out again
    for (const auto id : {juce::TextButton::buttonColourId, juce::TextButton::buttonOnColourId})
        use_.setColour(id, c.accent);
    for (const auto id : {juce::TextButton::textColourOffId, juce::TextButton::textColourOnId})
        use_.setColour(id, c.bg0);
}

void FormulaPanel::applyFonts() {
    field_.setTextFont(juce::FontOptions(theme::themeOf(*this).type.monoFamily, 11.0f, juce::Font::plain));
}

void FormulaPanel::lookAndFeelChanged() {
    applyFonts();
    applyColours();
    fitField();
}

void FormulaPanel::paint(juce::Graphics& g) { g.fillAll(theme::themeOf(*this).colors.surface); }

// The field's own outline is the accent while it has the keys; on a mistake it turns red.
void FormulaPanel::paintOverChildren(juce::Graphics& g) {
    if (!mistake_)
        return;
    const auto& theme = theme::themeOf(*this);
    g.setColour(theme.colors.error);
    g.drawRoundedRectangle(field_.getBounds().toFloat().reduced(0.75f), theme.metrics.pillRadius, 1.5f);
}

void FormulaPanel::resized() {
    auto area = getLocalBounds().reduced(kPad);
    title_.setBounds(area.removeFromTop(kTitleHeight));
    area.removeFromTop(kGap);
    picture_.setBounds(area.removeFromTop(kPictureHeight));
    area.removeFromTop(kGap);
    field_.setBounds(area.removeFromTop(fieldHeight_));
    area.removeFromTop(kGap);
    hint_.setBounds(area.removeFromTop(kHintHeight));
    area.removeFromTop(kGap);
    auto buttons = area.removeFromTop(kButtonHeight);
    examples_.setBounds(buttons.removeFromLeft(80));
    use_.setBounds(buttons.removeFromRight(108));
    buttons.removeFromRight(kGap);
    save_.setBounds(buttons.removeFromRight(56));
}

} // namespace synth::ui
