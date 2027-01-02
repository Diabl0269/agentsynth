// PerNoteBar.cpp -- the per-note settings row: wiring each control to the adapter as live, undoable edits, and
// the key row's fade.
#include "PerNoteBar.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ScrolledOutOfView.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {
std::unique_ptr<juce::Slider> makeFineDragSlider(); // FineDragSlider.h, whose reach is capped
}

namespace synth::ui {

namespace {
using Mode = synth::MorphPerNote::Mode;

constexpr int kLabelWidth = 150;
constexpr int kModeWidth = 300;
constexpr int kEndLabelWidth = 48;
constexpr int kSliderWidth = 150;
constexpr int kOctaveButtonWidth = 28;
constexpr int kKeyStripWidth = 420;

// Stacked, top to bottom: the label, the switch, Smoothness, the hint and the keys.
constexpr int kStackedLabel = 18;
constexpr int kStackedSwitch = 24;
constexpr int kStackedSmoothness = 24;
constexpr int kStackedLine = 16; // one of the hint's one or two
constexpr int kStackedKeys = 62;
constexpr int kStackedGap = 6;
constexpr int kStackedOctave = 22;

/** The share of its room a row takes while it fades; Reduce Motion fades it in room that is there at once. */
float roomOf(const FadeVisibility& fade) {
    return prefersReducedMotion() ? (fade.isShown() ? 1.0f : 0.0f) : easeInOutCubic(fade.progress());
}

juce::StringArray modeLabels() {
    juce::StringArray out;
    for (int i = 0; i < synth::MorphPerNote::kNumModes; ++i)
        out.add(synth::MorphPerNote::modeLabel(static_cast<Mode>(i)));
    return out;
}

/** "Hard" at 0, otherwise the glide time a new note takes to reach its shape. */
juce::String smoothnessText(double value) {
    if (value <= 0.0005)
        return "Hard";
    const double ms = value * synth::MorphPerNote::kMaxGlideSeconds * 1000.0;
    return juce::String(juce::roundToInt(ms)) + " ms glide";
}
} // namespace

PerNoteBar::PerNoteBar(ShapeListAdapter& adapter, Look look)
    : adapter_(adapter)
    , look_(std::move(look))
    , mode_("Notes move the " + look_.mover, modeLabels()) {
    setTitle("Per-note settings");
    setWantsKeyboardFocus(false);

    mode_.setGlidesSelection(true);
    mode_.setTooltip("Notes move the " + look_.mover + ": by hand, by pitch or at random (Off: every note shares it)");
    mode_.setExplicitFocusOrder(1);
    mode_.onChange = [this](int index) {
        auto p = adapter_.getPerNote();
        p.mode = static_cast<Mode>(index);
        adapter_.setPerNoteConnectingPitch(p);
        showKeyRow(index == (int)Mode::ByHand);
        updateHint(p);
        if (onEdited)
            onEdited();
    };
    addAndMakeVisible(mode_);

    smoothness_ = synth::ui::makeFineDragSlider();
    smoothness_->setSliderStyle(juce::Slider::LinearHorizontal);
    smoothness_->setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    smoothness_->setRange(0.0, 1.0, 0.01); // an arrow key steps 5 ms of glide
    smoothness_->textFromValueFunction = smoothnessText;
    smoothness_->setTitle("Smoothness");
    smoothness_->setWantsKeyboardFocus(true);
    smoothness_->setTooltip("Smoothness: how a new note reaches its " + look_.thing +
                            ", from a hard jump to a 500 ms glide");
    smoothness_->setExplicitFocusOrder(2);
    // The editor follows an undo on its next tick; the restore asks for the value before the bar is drawn.
    glideOnRestore(*smoothness_, look_.glideKey, {});
    refreshBeforeGlide(*smoothness_, [this] {
        if (!dragging_)
            smoothness_->setValue(adapter_.getPerNote().smoothness, juce::dontSendNotification);
    });
    smoothness_->onDragStart = [this] {
        dragging_ = true;
        adapter_.beginEdit();
    };
    smoothness_->onValueChange = [this] {
        const float value = (float)smoothness_->getValue();
        write([value](MorphPerNote& p) { p.smoothness = value; }, !dragging_);
    };
    smoothness_->onDragEnd = [this] {
        dragging_ = false;
        adapter_.endEdit();
        if (onEdited)
            onEdited();
    };
    addAndMakeVisible(*smoothness_);

    octaveDown_.setTitle("Octave down");
    octaveDown_.setTooltip("Octave down: show the keys an octave lower (Page Down on the keys)");
    octaveDown_.setExplicitFocusOrder(3);
    octaveDown_.onClick = [this] { keys_.shiftOctave(-1); };
    keys_.setThing(look_.thing);
    keys_.setExplicitFocusOrder(4);
    keys_.onKeyChanged = [this](int note, int shape) {
        write([note, shape](MorphPerNote& p) { p.keys[(size_t)note] = (int8_t)shape; }, true);
    };
    octaveUp_.setTitle("Octave up");
    octaveUp_.setTooltip("Octave up: show the keys an octave higher (Page Up on the keys)");
    octaveUp_.setExplicitFocusOrder(5);
    octaveUp_.onClick = [this] { keys_.shiftOctave(1); };
    for (juce::Component* c : {(juce::Component*)&octaveDown_, (juce::Component*)&keys_, (juce::Component*)&octaveUp_})
        addChildComponent(c);
    keyRowFade_ =
        std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&octaveDown_, &keys_, &octaveUp_});

    hint_.setFont(juce::Font(juce::FontOptions(12.0f)));
    hint_.setJustificationType(look_.stacked ? juce::Justification::topLeft : juce::Justification::centredLeft);
    hint_.setBorderSize(look_.stacked ? juce::BorderSize<int>(0) : hint_.getBorderSize());
    if (look_.stacked)
        hint_.setMinimumHorizontalScale(1.0f); // wraps instead of squeezing
    hint_.setInterceptsMouseClicks(false, false);
    hint_.setTitle("Per-note hint");
    addChildComponent(hint_);
    hintFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&hint_});
    addChildComponent(secondLine_);
    secondLine_.setInterceptsMouseClicks(false, false);
    secondLine_.setAccessible(false);
    secondLineFade_ = std::make_unique<FadeVisibility>(std::initializer_list<juce::Component*>{&secondLine_});
    for (auto* fade : {keyRowFade_.get(), hintFade_.get(), secondLineFade_.get()})
        fade->onFrame = [this] { heightMoved(); };
    startTimerHz(10);
}

PerNoteBar::~PerNoteBar() = default;

void PerNoteBar::refresh(const std::vector<ShapeItem>& shapes, bool glide) {
    const auto p = adapter_.getPerNote();
    mode_.setSelectedIndex((int)p.mode, juce::dontSendNotification);
    if (!dragging_)
        smoothness_->setValue(p.smoothness, juce::dontSendNotification);
    juce::StringArray names;
    std::vector<std::optional<juce::uint32>> colours;
    std::vector<int> slots;
    for (const auto& s : shapes) {
        names.add(s.name.isEmpty() ? juce::String("unnamed") : s.name);
        colours.push_back(s.colour);
        slots.push_back(s.colourIndex);
    }
    keys_.setKeys(p.keys, names, colours, slots, glide);
    showKeyRow(p.mode == Mode::ByHand);
    updateHint(p);
    refreshed_ = true;
}

void PerNoteBar::timerCallback() {
    if (!isShowing() || synth::ui::isScrolledOutOfView(*this))
        return;
    if (!refreshed_)
        return;
    const auto p = adapter_.getPerNote();
    if (p.mode != Mode::Off || hintFade_->isShown())
        updateHint(p);
}

void PerNoteBar::lookAndFeelChanged() {
    hint_.setColour(juce::Label::textColourId, synth::theme::themeOf(*this).colors.textMuted);
}

/** Why the settings do nothing: greyed ones say that first, then a missing Pitch cable that has no source to take
    (mono and Poly alike). A Pitch cable that can still be made is made on the next click. */
juce::String PerNoteBar::hintFor(const MorphPerNote& perNote) const {
    if (isBlocked())
        return blocked_;
    if (!adapter_.needsPitch(perNote.mode) || adapter_.pitchInput() == PitchInput::Connected)
        return {};
    // Names the rule in one clause: a Pitch source is any Pitch output (Poly MIDI's, say), and audio alone carries
    // none, so an Oscillator with no Pitch cable gives the module nothing to take.
    return "Needs a Pitch cable: wire a Pitch source (like Poly MIDI) to " + look_.module + "'s Pitch input." +
           (look_.stacked ? "" : " Audio alone carries none.");
}

void PerNoteBar::setBlocked(const juce::String& reason) {
    if (blocked_ == reason)
        return;
    blocked_ = reason;
    for (juce::Component* c : {(juce::Component*)&mode_, (juce::Component*)smoothness_.get(),
                               (juce::Component*)&octaveDown_, (juce::Component*)&keys_, (juce::Component*)&octaveUp_})
        c->setEnabled(!isBlocked());
    updateHint(adapter_.getPerNote());
    repaint();
}

std::vector<juce::Component*> PerNoteBar::getTabStops() {
    if (isBlocked())
        return {};
    std::vector<juce::Component*> stops{&mode_, smoothness_.get()};
    if (isKeyRowShown())
        for (juce::Component* c :
             {(juce::Component*)&octaveDown_, (juce::Component*)&keys_, (juce::Component*)&octaveUp_})
            stops.push_back(c);
    return stops;
}

void PerNoteBar::updateHint(const MorphPerNote& perNote) {
    const auto text = hintFor(perNote);
    if (text.isNotEmpty() && hint_.getText() != text) {
        hint_.setText(text, juce::dontSendNotification);
        hint_.setTitle(text);
        lookAndFeelChanged();
    }
    if (text.isNotEmpty())
        fitHint();
    if (!laidOut_ || !refreshed_)
        hintFade_->snapTo(text.isNotEmpty());
    else
        hintFade_->setShown(text.isNotEmpty());
    heightMoved();
}

/** The first refresh shows what the window opens on, so it lands at once; later changes fade. */
void PerNoteBar::showKeyRow(bool shown) {
    if (!laidOut_ || !refreshed_)
        keyRowFade_->snapTo(shown);
    else
        keyRowFade_->setShown(shown);
    heightMoved();
}

/** `undoStep` false means a slider drag is open and will record one step when it ends. */
void PerNoteBar::write(const std::function<void(MorphPerNote&)>& change, bool undoStep) {
    if (undoStep)
        adapter_.beginEdit();
    auto p = adapter_.getPerNote();
    change(p);
    adapter_.setPerNote(p);
    if (undoStep)
        adapter_.endEdit();
    if (onEdited)
        onEdited();
}

float PerNoteBar::hintRoom() const {
    return roomOf(*hintFade_) * ((float)(kStackedGap + kStackedLine) + roomOf(*secondLineFade_) * (float)kStackedLine);
}

/** The hint takes one line or two; a longer one that replaces it while it shows makes its room smoothly. */
void PerNoteBar::fitHint() {
    const auto width = juce::GlyphArrangement::getStringWidth(hint_.getFont(), hint_.getText());
    const bool two = width > (float)look_.stackedWidth;
    if (hintFade_->isShown() && laidOut_ && refreshed_)
        secondLineFade_->setShown(two);
    else
        secondLineFade_->snapTo(two);
}

float PerNoteBar::getStackedHeight() const {
    return (float)(kStackedLabel + kStackedSwitch + kStackedGap + kStackedSmoothness) + hintRoom() +
           roomOf(*keyRowFade_) * (float)(kStackedGap + kStackedKeys);
}

void PerNoteBar::landRows() {
    for (auto* fade : {keyRowFade_.get(), hintFade_.get(), secondLineFade_.get()})
        fade->snapTo(fade->isShown());
    heightMoved();
}

void PerNoteBar::heightMoved() {
    if (!look_.stacked || !laidOut_)
        return;
    layOutStacked();
    if (onHeightChanged)
        onHeightChanged();
}

void PerNoteBar::resized() {
    if (look_.stacked)
        layOutStacked();
    else
        layOutWide();
    laidOut_ = true;
}

/** The rows keep their full size and only slide, so nothing is squeezed while the bar grows or shrinks. */
void PerNoteBar::layOutStacked() {
    auto area = getLocalBounds().withHeight(10000);
    labelArea_ = area.removeFromTop(kStackedLabel);
    mode_.setBounds(area.removeFromTop(kStackedSwitch));
    area.removeFromTop(kStackedGap);
    auto row = area.removeFromTop(kStackedSmoothness);
    hardArea_ = row.removeFromLeft(30);
    smoothArea_ = row.removeFromRight(48);
    smoothness_->setBounds(row.reduced(4, 0));
    hint_.setBounds(area.withTrimmedTop(kStackedGap).withHeight(2 * kStackedLine));
    area.removeFromTop(juce::roundToInt(hintRoom()));
    auto keyRow = area.withTrimmedTop(kStackedGap).withHeight(kStackedKeys);
    octaveDown_.setBounds(keyRow.removeFromLeft(kStackedOctave).withSizeKeepingCentre(kStackedOctave, 24));
    octaveUp_.setBounds(keyRow.removeFromRight(kStackedOctave).withSizeKeepingCentre(kStackedOctave, 24));
    keys_.setBounds(keyRow.reduced(5, 0));
}

void PerNoteBar::layOutWide() {
    auto area = getLocalBounds();
    auto row = area.removeFromTop(kRowHeight);
    labelArea_ = row.removeFromLeft(kLabelWidth);
    mode_.setBounds(row.removeFromLeft(kModeWidth).withSizeKeepingCentre(kModeWidth, 26));
    row.removeFromLeft(16);
    hardArea_ = row.removeFromLeft(kEndLabelWidth);
    smoothness_->setBounds(row.removeFromLeft(kSliderWidth));
    smoothArea_ = row.removeFromLeft(kEndLabelWidth + 8);

    hint_.setBounds(area.removeFromTop(kHintHeight).withTrimmedLeft(kLabelWidth));
    area.removeFromTop(kGap);
    auto keyRow = area.removeFromTop(kKeyRowHeight).withTrimmedLeft(kLabelWidth);
    octaveDown_.setBounds(keyRow.removeFromLeft(kOctaveButtonWidth).withSizeKeepingCentre(kOctaveButtonWidth, 26));
    keyRow.removeFromLeft(6);
    keys_.setBounds(keyRow.removeFromLeft(juce::jmin(kKeyStripWidth, keyRow.getWidth() - kOctaveButtonWidth - 6)));
    keyRow.removeFromLeft(6);
    octaveUp_.setBounds(keyRow.removeFromLeft(kOctaveButtonWidth).withSizeKeepingCentre(kOctaveButtonWidth, 26));
}

void PerNoteBar::paint(juce::Graphics& g) {
    const auto& colors = synth::theme::themeOf(*this).colors;
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.setColour(isBlocked() ? colors.textMuted : colors.textPrimary);
    g.drawText("Notes move the " + look_.mover, labelArea_,
               look_.stacked ? juce::Justification::topLeft : juce::Justification::centredLeft, true);
    g.setColour(colors.textMuted.withMultipliedAlpha(isBlocked() ? 0.5f : 1.0f));
    g.drawText("Hard", hardArea_, look_.stacked ? juce::Justification::centredLeft : juce::Justification::centredRight,
               true);
    if (look_.stacked)
        g.drawText("Smooth", smoothArea_, juce::Justification::centredRight, true);
    else
        g.drawText("Smooth", smoothArea_.withTrimmedLeft(8), juce::Justification::centredLeft, true);
}

} // namespace synth::ui
