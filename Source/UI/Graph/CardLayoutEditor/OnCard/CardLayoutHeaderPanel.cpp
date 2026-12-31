// CardLayoutHeaderPanel.cpp -- the Header panel's rows, keys and focus. docs/macros/custom-module-design.md#the-header.
#include "CardLayoutHeaderPanel.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {

constexpr int kHeaderPanelWidth = 280;
constexpr int kHeaderPanelPad = 12;
constexpr int kHeaderCaptionH = 16;
constexpr int kHeaderSwitchH = 26;
constexpr int kHeaderRowGap = 10;
constexpr int kHeaderFocusTries = 60;

using Header = MacroFaceHeader;

} // namespace

CardLayoutHeaderPanel::CardLayoutHeaderPanel() {
    setTitle("Header");
    setComponentID("cardHeaderPanel"); // the button that opens it is named Header too
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    for (auto* line : {&iconCaption_, &titleCaption_, &betweenCaption_, &hint_}) {
        line->setFont(juce::Font(juce::FontOptions(12.0f)));
        line->setInterceptsMouseClicks(false, false);
        line->setAccessible(false);
        line->setBorderSize({});
        addAndMakeVisible(*line);
    }
    hint_.setVisible(false);
    icon_.setTooltip("An icon before the name (Left and Right arrows)");
    title_.setTooltip("How large the name is. The title strip grows with it (Left and Right arrows)");
    between_.setTooltip("What stands between the input and output jacks (Left and Right arrows)");
    int order = 0;
    for (auto* row : {&icon_, &title_, &between_}) {
        row->onChange = [this](int) { changed(); };
        row->setExplicitFocusOrder(++order);
        addAndMakeVisible(*row);
    }
    colour_.setTitle("Colour");
    colour_.setTooltip("Choose the module's colour");
    colour_.setExplicitFocusOrder(++order);
    colour_.onClick = [this] {
        if (const auto open = onColour) // closes this panel
            open();
    };
    addAndMakeVisible(colour_);
    lookAndFeelChanged();
    setSize(kHeaderPanelWidth, arrange(kHeaderPanelWidth));
}

void CardLayoutHeaderPanel::setChoices(const MacroFaceHeader& header, bool knobsAvailable, bool waveAvailable) {
    icon_.setSelectedIndex((int)header.icon, juce::dontSendNotification);
    title_.setSelectedIndex((int)header.title, juce::dontSendNotification);
    between_.setSelectedIndex((int)header.between, juce::dontSendNotification);
    between_.setSegmentEnabled((int)Header::Between::Knobs, knobsAvailable);
    between_.setSegmentEnabled((int)Header::Between::Wave, waveAvailable);
    const juce::String hint = !knobsAvailable && !waveAvailable ? "Needs a knob of your own, or an audio output"
                              : !knobsAvailable                 ? macro_face::kNoKnobReason
                              : !waveAvailable                  ? macro_face::kNoWaveReason
                                                                : "";
    hint_.setText(hint, juce::dontSendNotification);
    hint_.setVisible(hint.isNotEmpty());
    between_.setDescription(hint);
    setSize(kHeaderPanelWidth, arrange(kHeaderPanelWidth));
}

void CardLayoutHeaderPanel::changed() {
    MacroFaceHeader wanted;
    wanted.icon = (Header::Icon)juce::jmax(0, icon_.getSelectedIndex());
    wanted.title = (Header::Title)juce::jmax(0, title_.getSelectedIndex());
    wanted.between = (Header::Between)juce::jmax(0, between_.getSelectedIndex());
    if (onChange)
        onChange(wanted);
}

// Lays the rows out for `width` and answers the height they need.
int CardLayoutHeaderPanel::arrange(int width) {
    const int inner = width - 2 * kHeaderPanelPad;
    int y = kHeaderPanelPad;
    const auto row = [&](juce::Label& caption, juce::Component& control) {
        caption.setBounds(kHeaderPanelPad, y, inner, kHeaderCaptionH);
        y += kHeaderCaptionH + 2;
        control.setBounds(kHeaderPanelPad, y, inner, kHeaderSwitchH);
        y += kHeaderSwitchH + kHeaderRowGap;
    };
    row(iconCaption_, icon_);
    row(titleCaption_, title_);
    row(betweenCaption_, between_);
    if (hint_.isVisible()) {
        y -= kHeaderRowGap - 4; // it belongs to the row above
        hint_.setBounds(kHeaderPanelPad, y, inner, kHeaderCaptionH);
        y += kHeaderCaptionH + kHeaderRowGap;
    }
    colour_.setBounds(kHeaderPanelPad, y, inner, kHeaderSwitchH);
    return y + kHeaderSwitchH + kHeaderPanelPad;
}

void CardLayoutHeaderPanel::resized() { arrange(getWidth()); }

void CardLayoutHeaderPanel::paint(juce::Graphics& g) { synth::theme::fillPopoverContent(g, *this); }

void CardLayoutHeaderPanel::lookAndFeelChanged() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto* line : {&iconCaption_, &titleCaption_, &betweenCaption_, &hint_})
        line->setColour(juce::Label::textColourId, colours.textMuted);
}

bool CardLayoutHeaderPanel::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (const auto close = onRequestClose)
        close();
    return true;
}

bool CardLayoutHeaderPanel::focusIsInside() const {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && (focused == this || isParentOf(focused));
}

// A call-out only becomes the key window a moment after it is shown, so the first row takes the keyboard as soon as the
// window can give it.
void CardLayoutHeaderPanel::timerCallback() {
    auto* peer = getPeer();
    if (peer != nullptr && isShowing() && !focusIsInside()) {
        if (peer->isFocused())
            icon_.grabKeyboardFocus();
        else if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->toFront(true);
    }
    if (focusIsInside() || ++focusTries_ > kHeaderFocusTries)
        stopTimer();
}

void CardLayoutHeaderPanel::awaitFocus() {
    if (focusIsInside() || isTimerRunning())
        return;
    focusTries_ = 0;
    startTimerHz(30);
}

void CardLayoutHeaderPanel::parentHierarchyChanged() {
    lookAndFeelChanged();
    if (getParentComponent() != nullptr)
        awaitFocus();
}

void CardLayoutHeaderPanel::visibilityChanged() {
    if (isShowing())
        awaitFocus();
}

} // namespace synth::ui
