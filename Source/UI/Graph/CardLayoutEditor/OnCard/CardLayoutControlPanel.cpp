// CardLayoutControlPanel.cpp -- the per-control panel's fields, their commits and their keyboard and
// accessibility wiring. docs/layout/module-card-layout.md#editing-a-layout.
#include "CardLayoutControlPanel.h"
#include "UI/Graph/CardLayoutEditor/CardLayoutEditorModel.h"
#include "UI/Layout/DialogKeyboard.h"
#include "UI/ModuleViews/ModCurve/ModCurveBox.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr int kPad = 12;
constexpr int kCaptionH = 16;
constexpr int kFieldH = 24;
constexpr int kSwitchH = 26;
constexpr int kGap = 10;
constexpr int kMinWidth = 260;
constexpr int kMaxWidth = 440;
constexpr int kToWidth = 22;
constexpr int kFocusTries = 60;

// A segmented switch's width for its segment texts.
int switchWidth(const juce::StringArray& names) {
    float widest = 0.0f;
    const juce::Font font{juce::FontOptions(13.0f)};
    for (const auto& name : names)
        widest = std::max(widest, juce::GlyphArrangement::getStringWidth(font, name));
    return (int)widest * names.size() + 20 * names.size();
}

void styleCaption(juce::Label& label) {
    label.setFont(juce::Font(juce::FontOptions(12.0f)));
    label.setInterceptsMouseClicks(false, false);
    label.setAccessible(false);
}

} // namespace

CardLayoutControlPanel::~CardLayoutControlPanel() = default;

ModCurveBox* CardLayoutControlPanel::getCurveBoxForTest() const noexcept { return curveBox_.get(); }

CardLayoutControlPanel::CardLayoutControlPanel(Use use)
    : use_(use) {
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    for (auto* caption :
         {&showAsCaption_, &sizeCaption_, &directionCaption_, &faderSizeCaption_, &labelCaption_, &nameCaption_,
          &polarityCaption_, &yMacroCaption_, &modeCaption_, &axisCaption_, &rangeCaption_, &rangeTo_, &hint_}) {
        styleCaption(*caption);
        addAndMakeVisible(*caption);
    }
    rangeTo_.setJustificationType(juce::Justification::centred);
    styleEditor(label_, "Label", "The control's name on the card. Empty puts the parameter's own name back");
    styleEditor(minimum_, "Minimum", "The lowest value the control reaches, in the parameter's own units");
    styleEditor(maximum_, "Maximum", "The highest value the control reaches, in the parameter's own units");
    buildMacroRows();
    label_.setExplicitFocusOrder(5);
    minimum_.setExplicitFocusOrder(6);
    maximum_.setExplicitFocusOrder(7);
    label_.onReturnKey = [this] { commitLabel(); };
    label_.onFocusLost = [this] { commitLabel(); };
    for (auto* field : {&minimum_, &maximum_}) {
        field->onReturnKey = [this] { commitRange(); };
        field->onFocusLost = [this] { commitRange(); };
    }
    for (auto* fade : {&labelFade_, &rangeFade_, &hintFade_})
        fade->onFrame = [this] { setSize(getWidth(), arrange()); };
    hintFade_.onHidden = [this] {
        if (!hintFade_.isShown())
            hint_.setText({}, juce::dontSendNotification);
    };
    hide_.setTitle("Hide from card");
    hide_.setTooltip("Hide this control from the card. It goes to the More row");
    hide_.setExplicitFocusOrder(9);
    hide_.onClick = [this] {
        if (onHide)
            onHide();
    };
    addChildComponent(hide_);
    hide_.setVisible(!isController());
    applyColours();
}

// A Macros controller's own rows: Axis (a pad, in the controller's settings), Name, Polarity, Y macro and Mode. The
// controller's settings start with the name; Edit Layout starts with Show as.
void CardLayoutControlPanel::buildMacroRows() {
    styleEditor(name_, "Name", "This knob's name: its caption on the card, its output jack and what the AI sees");
    name_.setExplicitFocusOrder(isController() ? 2 : 5);
    name_.setInputRestrictions(24);
    name_.onReturnKey = [this] { commitName(); };
    name_.onFocusLost = [this] { commitName(); };
    nameFade_.onFrame = [this] { setSize(getWidth(), arrange()); };
    nameFade_.setShown(false);

    yMacro_.setTitle("Y macro");
    yMacro_.setTooltip("The macro the pad's vertical axis drives. Its own knob is replaced by the pad");
    yMacro_.setExplicitFocusOrder(isController() ? 5 : 4);
    removeHiddenTabStops(yMacro_);
    addAndMakeVisible(yMacro_);
    yMacro_.onChange = [this] {
        const int index = yMacro_.getSelectedId() - 1;
        if (!options_.xyPartner.has_value() || index < 0 || index >= (int)options_.xyPartner->ids.size())
            return;
        const auto id = options_.xyPartner->ids[(size_t)index]; // a pending name's write refills the list
        commitPending();
        if (onXYPartner)
            onXYPartner(id);
    };
    yMacroFade_.onFrame = [this] { setSize(getWidth(), arrange()); };
    yMacroFade_.setShown(false);

    mode_ = std::make_unique<CardSegmentedSwitch>("Mode", juce::StringArray{"Toggle", "Momentary"});
    mode_->setTooltip("Toggle: each click switches it on or off. Momentary: on while held, off when let go");
    mode_->setExplicitFocusOrder(isController() ? 5 : 4);
    mode_->onChange = [this](int index) {
        commitPending();
        if ((index == 0 || index == 1) && onButtonMode)
            onButtonMode(index == 1);
    };
    modeFade_ = makeRow(modeCaption_, *mode_);

    polarity_ = std::make_unique<CardSegmentedSwitch>("Polarity", juce::StringArray{"Uni", "Bi"});
    polarity_->setTooltip("Uni sends 0 to 1; Bi sends -1 to 1, so a centred knob means no change");
    polarity_->setExplicitFocusOrder(isController() ? 3 : 5);
    polarity_->onChange = [this](int index) {
        commitPending();
        if ((index == 0 || index == 1) && onMacroPolarity)
            onMacroPolarity(index == 1);
    };
    polarityFade_ = makeRow(polarityCaption_, *polarity_);

    axis_ = std::make_unique<CardSegmentedSwitch>("Axis", juce::StringArray{"X", "Y"});
    axis_->setTooltip("Which of the pad's two controllers the name, polarity and curve belong to");
    axis_->setExplicitFocusOrder(1);
    axis_->onChange = [this](int index) {
        commitPending();
        if ((index == 0 || index == 1) && onAxis)
            onAxis(index == 1);
    };
    axisFade_ = makeRow(axisCaption_, *axis_);
}

// A caption and its switch as one row that fades, hidden until setOptions says it applies.
std::unique_ptr<synth::ui::FadeVisibility> CardLayoutControlPanel::makeRow(juce::Label& caption,
                                                                           juce::Component& field) {
    addChildComponent(field);
    auto fade = std::make_unique<synth::ui::FadeVisibility>(std::initializer_list<juce::Component*>{&caption, &field});
    fade->onFrame = [this] { setSize(getWidth(), arrange()); };
    fade->setShown(false);
    return fade;
}

void CardLayoutControlPanel::styleEditor(juce::TextEditor& editor, const juce::String& title,
                                         const juce::String& tooltip) {
    editor.setTitle(title);
    editor.setTooltip(tooltip);
    editor.setMultiLine(false);
    editor.setSelectAllWhenFocused(true);
    removeHiddenTabStops(editor);
    bubbleEscapeToParents(editor);
    addAndMakeVisible(editor);
}

// Show as lists the kinds only (Knob, Fader, ...): a knob's size and a fader's direction have their own rows.
void CardLayoutControlPanel::buildShowAs() {
    juce::StringArray names;
    for (auto kind : kinds_)
        names.add(widgetKindName(kind));
    showAs_ = std::make_unique<CardSegmentedSwitch>("Show as", names);
    showAs_->setTooltip("How this control is drawn on the card");
    showAs_->setExplicitFocusOrder(isController() ? 4 : 1);
    showAs_->onChange = [this](int index) {
        commitPending();
        if (index >= 0 && index < (int)kinds_.size() && onShowAs)
            onShowAs(widgetForKind(kinds_[(size_t)index], options_.widget, options_.widgetChoices));
    };
    addAndMakeVisible(*showAs_);
    showAsWidth_ = std::max(showAsWidth_, switchWidth(names));
}

// Size, Direction and a fader's Size pick between two widgets of one kind: segment 0 is `first`, segment 1 `second`.
void CardLayoutControlPanel::buildPairSwitch(std::unique_ptr<CardSegmentedSwitch>& target, const juce::String& title,
                                             const juce::String& tooltip, const juce::StringArray& values,
                                             int focusOrder, CardWidget first, CardWidget second) {
    target = std::make_unique<CardSegmentedSwitch>(title, values);
    target->setTooltip(tooltip);
    target->setExplicitFocusOrder(focusOrder);
    target->onChange = [this, first, second](int index) {
        if ((index == 0 || index == 1) && onShowAs)
            onShowAs(index == 0 ? first : second);
    };
    addChildComponent(*target);
}

void CardLayoutControlPanel::buildPairRows() {
    buildPairSwitch(size_, "Size", "How big this knob is drawn. A large knob takes a bigger dial", {"Small", "Large"},
                    2, CardWidget::Knob, CardWidget::KnobLarge);
    buildPairSwitch(direction_, "Direction", "Whether this fader stands up or lies down", {"Vertical", "Horizontal"}, 3,
                    CardWidget::FaderV, CardWidget::FaderH);
    buildPairSwitch(faderSize_, "Fader size", "How tall this fader is drawn. A long fader has more travel",
                    {"Short", "Long"}, 4, CardWidget::FaderV, CardWidget::FaderVLong);
    faderSizeFade_ = makeRow(faderSizeCaption_, *faderSize_);
    sizeFade_ = makeRow(sizeCaption_, *size_);
    directionFade_ = makeRow(directionCaption_, *direction_);
}

void CardLayoutControlPanel::setOptions(const ControlOptions& options) {
    const auto kinds = widgetKinds(options.widgetChoices);
    const bool rebuild = (showAs_ == nullptr && kinds.size() >= 2) || kinds != kinds_;
    options_ = options;
    setTitle(isController() && options_.macroKnob.has_value() ? options_.macroKnob->name + " settings"
                                                              : options_.caption + " options");
    if (rebuild) {
        showAs_.reset();
        showAsWidth_ = switchWidth({"Vertical", "Horizontal"}); // the widest pair row
        kinds_ = kinds;
        if (kinds_.size() >= 2)
            buildShowAs();
    }
    if (size_ == nullptr)
        buildPairRows();
    if (showAs_ != nullptr)
        for (int i = 0; i < (int)kinds_.size(); ++i)
            if (kinds_[(size_t)i] == widgetKindOf(options_.widget))
                showAs_->setSelectedIndex(i, juce::dontSendNotification);
    showAsCaption_.setVisible(showAs_ != nullptr);
    size_->setSelectedIndex(options_.widget == CardWidget::KnobLarge ? 1 : 0, juce::dontSendNotification);
    direction_->setSelectedIndex(options_.widget == CardWidget::FaderH ? 1 : 0, juce::dontSendNotification);
    faderSize_->setSelectedIndex(options_.widget == CardWidget::FaderVLong ? 1 : 0, juce::dontSendNotification);
    yMacro_.clear(juce::dontSendNotification);
    if (options_.xyPartner.has_value()) {
        yMacro_.addItemList(options_.xyPartner->names, 1);
        yMacro_.setSelectedId(options_.xyPartner->selected + 1, juce::dontSendNotification);
    }
    mode_->setSelectedIndex(options_.momentary ? 1 : 0, juce::dontSendNotification);
    axis_->setSelectedIndex(options_.editsYAxis.value_or(false) ? 1 : 0, juce::dontSendNotification);
    showRows();
    fillFields();
    const int width = preferredWidth();
    setSize(width, 0);
    setSize(width, arrange());
}

// Which rows the options call for. A controller's settings leave out what belongs to Edit Layout: Size, Direction,
// Range (and Hide, which has no row to fade).
void CardLayoutControlPanel::showRows() {
    const auto& choices = options_.widgetChoices;
    const bool inLayout = !isController();
    const bool isMacro = options_.macroKnob.has_value();
    sizeFade_->setShown(inLayout && offersKnobSize(choices, options_.widget));
    directionFade_->setShown(inLayout && offersFaderDirection(choices, options_.widget));
    faderSizeFade_->setShown(inLayout && offersFaderSize(choices, options_.widget));
    axisFade_->setShown(options_.editsYAxis.has_value());
    yMacroFade_.setShown(options_.xyPartner.has_value());
    modeFade_->setShown(options_.widget == CardWidget::Button);
    labelFade_.setShown(!isMacro);
    nameFade_.setShown(isMacro);
    polarityFade_->setShown(isMacro);
    rangeFade_.setShown(inLayout && options_.fullRange.has_value());
    hintFade_.setShown(false);
}

int CardLayoutControlPanel::preferredWidth() const {
    const int box = curveBox_ != nullptr ? ModCurveBox::kWidth + 2 * kPad : 0;
    return juce::jlimit(kMinWidth, kMaxWidth, std::max({kMinWidth, showAsWidth_ + 2 * kPad, box}));
}

// The Macros knob's curve: the shared small box, in a row of its own between Range and Hide.
void CardLayoutControlPanel::setCurveTarget(std::shared_ptr<ModCurveEditTarget> target) {
    if (target != nullptr && curveBox_ != nullptr && target->identity() == curveIdentity_)
        return curveBox_->refresh();
    const bool swapped = curveBox_ != nullptr; // another controller's curve in the same row: the row stays open
    curveFade_.reset();
    curveBox_.reset();
    if (target != nullptr) {
        curveIdentity_ = target->identity();
        curveBox_ = std::make_unique<ModCurveBox>(std::move(target), ModCurvePresetStore::app());
        curveBox_->setTabOrder(8); // after Range, before Hide
        curveBox_->onEnlarge = [this] {
            if (onEnlargeCurve)
                onEnlargeCurve();
        };
        curveBox_->onClose = [this] {
            if (onRequestClose)
                onRequestClose();
        };
        addAndMakeVisible(*curveBox_);
        curveFade_ =
            std::make_unique<synth::ui::FadeVisibility>(std::initializer_list<juce::Component*>{curveBox_.get()});
        curveFade_->onFrame = [this] { setSize(getWidth(), arrange()); };
        if (swapped)
            curveFade_->snapTo(true);
        else
            curveFade_->setShown(true);
    }
    const int width = preferredWidth();
    setSize(width, 0);
    setSize(width, arrange());
}

void CardLayoutControlPanel::fillFields() {
    label_.setText(options_.caption, false);
    if (options_.macroKnob.has_value()) {
        name_.setText(options_.macroKnob->name, false);
        polarity_->setSelectedIndex(options_.macroKnob->bipolar ? 1 : 0, juce::dontSendNotification);
    }
    const auto& range = options_.range;
    minimum_.setText(range.has_value() ? formatRangeValue(range->getStart()) : juce::String(), false);
    maximum_.setText(range.has_value() ? formatRangeValue(range->getEnd()) : juce::String(), false);
    const auto full = options_.fullRange.value_or(juce::Range<double>());
    minimum_.setTextToShowWhenEmpty(formatRangeValue(full.getStart()), juce::Colours::grey);
    maximum_.setTextToShowWhenEmpty(formatRangeValue(full.getEnd()), juce::Colours::grey);
}

// Lays the rows out top to bottom for the current width and answers the height they need.
int CardLayoutControlPanel::arrange() {
    int y = kPad;
    if (isController()) {
        y = placeRow(axisCaption_, *axis_, kSwitchH, axisFade_->progress(), y);
        y = placeMacroRows(y);
        y = placeShowAs(y);
        y = placeWidgetRows(y);
        y = placeCurve(y);
        return y - kGap + kPad;
    }
    y = placeShowAs(y);
    if (sizeFade_ != nullptr)
        y = placeSizeRows(y);
    y = placeWidgetRows(y);
    // Label (any other control) and Name then Polarity (a Macros knob) fade in each other's place.
    y = placeRow(labelCaption_, label_, kFieldH, labelFade_.progress(), y);
    y = placeMacroRows(y);
    y = placeRange(y);
    y = placeCurve(y);
    hide_.setBounds(kPad, y, getWidth() - 2 * kPad, kSwitchH);
    return y + kSwitchH + kPad;
}

// A caption over its field, as much of it as its fade shows; answers where the next row starts.
int CardLayoutControlPanel::placeRow(juce::Label& caption, juce::Component& field, int fieldHeight, float shown,
                                     int y) {
    const int width = getWidth() - 2 * kPad;
    const int slot = scaled(kCaptionH + fieldHeight, shown);
    squeeze(caption, kPad, y, width, 0, kCaptionH, slot);
    squeeze(field, kPad, y, width, kCaptionH, fieldHeight, slot);
    return y + slot + scaled(kGap, shown);
}

int CardLayoutControlPanel::placeShowAs(int y) {
    return showAs_ != nullptr ? placeRow(showAsCaption_, *showAs_, kSwitchH, 1.0f, y) : y;
}

int CardLayoutControlPanel::placeSizeRows(int y) {
    // Size and Direction share one slot, so a swap between them keeps it; a lone arrival or exit grows or
    // shrinks it with the fade (the rows are squeezed, not moved) and the rows below slide.
    const float pairShown = std::min(1.0f, sizeFade_->progress() + directionFade_->progress());
    placeRow(sizeCaption_, *size_, kSwitchH, pairShown, y);
    y = placeRow(directionCaption_, *direction_, kSwitchH, pairShown, y);
    // A vertical fader's Size row sits under its Direction row and fades in and out on its own.
    return placeRow(faderSizeCaption_, *faderSize_, kSwitchH, faderSizeFade_->progress(), y);
}

// Under Show as: an XY pad's Y macro and a Button's Mode, each fading in and out on its own.
int CardLayoutControlPanel::placeWidgetRows(int y) {
    y = placeRow(yMacroCaption_, yMacro_, kFieldH, yMacroFade_.progress(), y);
    return placeRow(modeCaption_, *mode_, kSwitchH, modeFade_->progress(), y);
}

int CardLayoutControlPanel::placeMacroRows(int y) {
    y = placeRow(nameCaption_, name_, kFieldH, nameFade_.progress(), y);
    return placeRow(polarityCaption_, *polarity_, kSwitchH, polarityFade_->progress(), y);
}

int CardLayoutControlPanel::placeRange(int y) {
    const int width = getWidth() - 2 * kPad;
    const float shown = rangeFade_.progress();
    const int slot = scaled(kCaptionH + kFieldH, shown);
    const int field = (width - kToWidth) / 2;
    squeeze(rangeCaption_, kPad, y, width, 0, kCaptionH, slot);
    squeeze(minimum_, kPad, y, field, kCaptionH, kFieldH, slot);
    squeeze(rangeTo_, kPad + field, y, kToWidth, kCaptionH, kFieldH, slot);
    squeeze(maximum_, kPad + width - field, y, field, kCaptionH, kFieldH, slot);
    y += slot;
    const int hintSlot = scaled(kCaptionH + 2, hintFade_.progress());
    squeeze(hint_, kPad, y, width, 2, kCaptionH, hintSlot);
    return y + hintSlot + scaled(kGap, shown);
}

int CardLayoutControlPanel::placeCurve(int y) {
    if (curveBox_ == nullptr)
        return y;
    const int width = getWidth() - 2 * kPad;
    const float shown = curveFade_ != nullptr ? curveFade_->progress() : 1.0f;
    const int slot = scaled(ModCurveBox::kHeight, shown);
    squeeze(*curveBox_, kPad + (width - ModCurveBox::kWidth) / 2, y, ModCurveBox::kWidth, 0, ModCurveBox::kHeight,
            slot);
    return y + slot + scaled(kGap, shown);
}

// `value` times a fade's progress, in whole pixels.
int CardLayoutControlPanel::scaled(int value, float progress) { return juce::roundToInt((float)value * progress); }

// Puts a row's component at `offset` inside a slot of `slotHeight` starting at `top`, cut off where the slot ends,
// so a row that is fading in or out is squeezed into the room it has instead of overlapping its neighbours.
void CardLayoutControlPanel::squeeze(juce::Component& c, int x, int top, int w, int offset, int height,
                                     int slotHeight) {
    c.setBounds(x, top + offset, w, juce::jlimit(0, height, slotHeight - offset));
}

void CardLayoutControlPanel::resized() { arrange(); }

void CardLayoutControlPanel::commitLabel() {
    if (labelOverrideFor(label_.getText(), options_.displayName) ==
        labelOverrideFor(options_.caption, options_.displayName))
        return;
    if (onLabel)
        onLabel(label_.getText());
}

// A Macros knob's name: an empty one puts the default back; the editor writes it and hands the state back.
void CardLayoutControlPanel::commitName() {
    if (!options_.macroKnob.has_value() || name_.getText().trim() == options_.macroKnob->name)
        return;
    if (onMacroName)
        onMacroName(name_.getText());
}

void CardLayoutControlPanel::commitPending() {
    if (isController())
        commitName();
}

// Escape pressed on the call-out itself closes the same way as Escape inside the panel.
void CardLayoutControlPanel::onPopoverCancel() {
    if (isController() && onRequestClose)
        onRequestClose();
}

void CardLayoutControlPanel::appUndoneOrRedone() {
    if (onUndone)
        onUndone();
}

// A refused entry puts the stored values back and says why; an accepted one is written, and the editor
// hands the control's new state back through setOptions.
void CardLayoutControlPanel::commitRange() {
    if (!options_.fullRange.has_value())
        return;
    const auto entry = parseRangeEntry(minimum_.getText(), maximum_.getText(), *options_.fullRange);
    // The words stay until the fade-out ends (onHidden clears them); off screen the fade lands at once.
    if (!entry.ok)
        hint_.setText(entry.hint, juce::dontSendNotification);
    hintFade_.setShown(!entry.ok);
    if (entry.ok && !hintFade_.isFading())
        hint_.setText({}, juce::dontSendNotification);
    setSize(getWidth(), arrange());
    if (!entry.ok || entry.range == options_.range) {
        fillFields();
        return;
    }
    if (onRange)
        onRange(entry.range);
}

// In Controller use the call-out takes Escape, so it knows to hand the keys back once it has gone (onPopoverCancel).
bool CardLayoutControlPanel::keyPressed(const juce::KeyPress& key) {
    if (key != juce::KeyPress::escapeKey)
        return false;
    if (isController() && findParentComponentOfClass<juce::CallOutBox>() != nullptr)
        return false;
    if (onRequestClose)
        onRequestClose();
    return true;
}

void CardLayoutControlPanel::applyColours() {
    const auto& colours = synth::theme::themeOf(*this).colors;
    for (auto* caption :
         {&showAsCaption_, &sizeCaption_, &directionCaption_, &faderSizeCaption_, &labelCaption_, &nameCaption_,
          &polarityCaption_, &yMacroCaption_, &modeCaption_, &axisCaption_, &rangeCaption_, &rangeTo_})
        caption->setColour(juce::Label::textColourId, colours.textMuted);
    hint_.setColour(juce::Label::textColourId, colours.warning);
}

// An opaque panel of its own: the call-out's bubble behind it is a translucent dark one in every theme.
void CardLayoutControlPanel::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(synth::theme::windowBackgroundFor(theme));
    g.fillRoundedRectangle(bounds, theme.metrics.cornerRadius);
    g.setColour(theme.colors.border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), theme.metrics.cornerRadius, 1.0f);
}

void CardLayoutControlPanel::lookAndFeelChanged() { applyColours(); }

juce::Component* CardLayoutControlPanel::firstFocusStop() const {
    if (showAs_ != nullptr && !isController())
        return showAs_.get();
    return options_.macroKnob.has_value() ? const_cast<juce::TextEditor*>(&name_)
                                          : const_cast<juce::TextEditor*>(&label_);
}

bool CardLayoutControlPanel::focusIsInside() const {
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return focused != nullptr && (focused == this || isParentOf(focused));
}

// A CallOutBox attaches its content after construction and only becomes the key window a moment after it is
// shown, so focus is taken as soon as the window can give it.
void CardLayoutControlPanel::timerCallback() {
    auto* peer = getPeer();
    if (peer != nullptr && isShowing() && !focusIsInside()) {
        if (!peer->isFocused()) {
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->toFront(true);
        } else {
            firstFocusStop()->grabKeyboardFocus();
        }
    }
    if (focusIsInside() || ++focusTries_ > kFocusTries)
        stopTimer();
}

void CardLayoutControlPanel::parentHierarchyChanged() {
    if (getParentComponent() == nullptr)
        return commitPending(); // the call-out is going, whichever way it was closed
    if (!focusIsInside()) {
        focusTries_ = 0;
        startTimerHz(30);
    }
}

void CardLayoutControlPanel::visibilityChanged() {
    if (isShowing() && !focusIsInside() && !isTimerRunning()) {
        focusTries_ = 0;
        startTimerHz(30);
    }
}

} // namespace synth::ui
