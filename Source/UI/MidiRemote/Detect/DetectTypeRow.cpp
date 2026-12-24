// Concern: Detect's type chooser and hint row (docs/control/midi-remote-ui.md#detect-mode).

#include "UI/MidiRemote/Detect/DetectTypeRow.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"

namespace synth::ui {

namespace {

constexpr int kControlHeight = 24;
constexpr int kMenuButtonWidth = 110;
constexpr int kTextGap = 10;
constexpr int kTextRoom = 200;       // what the text is given before the segments narrow
constexpr int kMinSegmentWidth = 66; // "Encoders" with its padding
constexpr int kMinTextWidth = 60;    // less than this and the hint is left out
constexpr auto kTouchHint = "Touch each knob, fader and button once. Rename or retype them afterwards.";
constexpr auto kNoteHint = "That was a note. Try Buttons or Pads.";

// Segment order; index 0 is Auto.
constexpr synth::ControlKind kKinds[] = {synth::ControlKind::knob, synth::ControlKind::fader,
                                         synth::ControlKind::button, synth::ControlKind::pad,
                                         synth::ControlKind::encoder};

juce::StringArray typeNames() { return {"Auto", "Knobs", "Faders", "Buttons", "Pads", "Encoders"}; }

int indexOf(std::optional<synth::ControlKind> type) {
    for (int i = 0; i < (int)std::size(kKinds); ++i)
        if (type == kKinds[i])
            return i + 1;
    return 0;
}

} // namespace

DetectTypeRow::~DetectTypeRow() = default;

DetectTypeRow::DetectTypeRow()
    : strip_(std::make_unique<CardSegmentedSwitch>("Control type", typeNames())) {
    setComponentID("detectTypeRow");

    strip_->setComponentID("detectTypeSwitch");
    strip_->setTooltip("Control type: what each control you move is added as");
    strip_->setUpDownSelects(false); // Up/Down stay the panel's focus steps
    strip_->setSelectedIndex(0, juce::dontSendNotification);
    strip_->onChange = [this](int index) { choose(index); };
    addAndMakeVisible(*strip_);

    menuButton_.setComponentID("detectTypeMenuButton");
    menuButton_.setTitle("Control type");
    menuButton_.setTooltip("Control type: what each control you move is added as");
    menuButton_.onClick = [this] {
        makeTypeMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&menuButton_));
    };
    addChildComponent(menuButton_);

    hintLabel_.setComponentID("detectHintLabel");
    hintLabel_.setFont(juce::Font(juce::FontOptions(11.0f)));
    hintLabel_.setMinimumHorizontalScale(0.8f);
    hintLabel_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(hintLabel_);

    setType({});
    setNoteHint(false);
}

juce::PopupMenu DetectTypeRow::makeTypeMenu() {
    juce::PopupMenu menu;
    const auto names = typeNames();
    for (int i = 0; i < names.size(); ++i) {
        juce::Component::SafePointer<DetectTypeRow> safeThis(this);
        menu.addItem(names[i], true, i == indexOf(type_), [safeThis, i] {
            if (safeThis != nullptr)
                safeThis->choose(i);
        });
    }
    return menu;
}

void DetectTypeRow::choose(int index) {
    std::optional<synth::ControlKind> type;
    if (index > 0)
        type = kKinds[index - 1];
    if (type == type_)
        return;
    setType(type);
    if (onTypeChanged)
        onTypeChanged(type);
}

void DetectTypeRow::setType(std::optional<synth::ControlKind> type) {
    type_ = type;
    strip_->setSelectedIndex(indexOf(type), juce::dontSendNotification);
    menuButton_.setButtonText(typeNames()[indexOf(type)] + juce::String::fromUTF8(" \xe2\x96\xbe"));
}

void DetectTypeRow::setNoteHint(bool shown) {
    const juce::String text = shown ? kNoteHint : kTouchHint;
    if (text == hintLabel_.getText())
        return;
    hintLabel_.setText(text, juce::dontSendNotification);
    setTitle(text);
}

void DetectTypeRow::resized() {
    auto row = getLocalBounds().reduced(kSideMargin, 0);
    const bool folded = getWidth() < kFoldWidth;
    strip_->setVisible(!folded);
    menuButton_.setVisible(folded);
    const int stripWidth = juce::jlimit(6 * kMinSegmentWidth, 6 * kSegmentWidth, row.getWidth() - kTextRoom);
    const auto chooser = row.removeFromLeft(folded ? kMenuButtonWidth : stripWidth);
    juce::Component& control = folded ? static_cast<juce::Component&>(menuButton_) : *strip_;
    control.setBounds(chooser.withSizeKeepingCentre(chooser.getWidth(), kControlHeight));
    row.removeFromLeft(kTextGap);
    hintLabel_.setVisible(row.getWidth() >= kMinTextWidth);
    hintLabel_.setBounds(row);
}

} // namespace synth::ui
