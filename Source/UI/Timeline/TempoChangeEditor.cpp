#include "TempoChangeEditor.h"

#include "Transport/BarSpan.h"
#include "Transport/TransportService.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kWidth = 250;
constexpr int kRowHeight = 24;
constexpr int kGap = 6;
constexpr int kPad = 8;
constexpr int kCaptionWidth = 96;
constexpr const char* kSignatureTitle = "Time signature from this bar, as N/D";

juce::String formatTempo(double bpm) {
    const auto text = juce::String(bpm, 2);
    return text.endsWith(".00") ? text.dropLastCharacters(3) : text;
}
} // namespace

TempoChangeEditor::TempoChangeEditor(synth::TransportService& transport, synth::TempoPosition position)
    : transport_(transport)
    , openedAt_(position)
    , openedText_(synth::bars::positionText(transport.getTempoMap(), transport.getTempoMap().beatOf(position), true)) {
    auto setUp = [this](juce::Label& caption, const juce::String& text, juce::TextEditor& field,
                        const juce::String& title) {
        caption.setText(text, juce::dontSendNotification);
        field.setTitle(title);
        field.setTooltip(title);
        field.setSelectAllWhenFocused(true);
        field.onReturnKey = [this] {
            if (apply())
                done();
        };
        addAndMakeVisible(caption);
        addAndMakeVisible(field);
    };
    setUp(barCaption_, "Bar", barField_, "Bar the change starts at");
    setUp(tempoCaption_, "Tempo (BPM)", tempoField_, {}); // its title says from where, see load
    setUp(signatureCaption_, "Time signature", signatureField_, kSignatureTitle);
    // A place inside a bar can be typed back, but only a change that is already there has one.
    barField_.setInputRestrictions(position.onBarLine() ? 6 : 16, position.onBarLine() ? "0123456789" : "0123456789.");
    tempoField_.setInputRestrictions(7, "0123456789.");
    signatureField_.setInputRestrictions(5, "0123456789/");
    barField_.onTextChange = [this] {
        if (const auto shown = shownPosition())
            load(*shown);
        else
            removeButton_.setEnabled(false);
    };

    rampToggle_.setTitle("Ramp into this tempo");
    rampToggle_.setTooltip("Glide gradually from the tempo before to this one, arriving here, instead of jumping");
    addAndMakeVisible(rampToggle_);

    applyButton_.setTitle("Apply tempo and time signature");
    applyButton_.onClick = [this] {
        if (apply())
            done();
    };
    removeButton_.setTitle("Remove this tempo change");
    removeButton_.onClick = [this] {
        remove();
        done();
    };
    addAndMakeVisible(applyButton_);
    addAndMakeVisible(removeButton_);
    error_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(error_);

    barField_.setText(openedText_, false);
    load(position);
    setTitle("Tempo and time signature change");
    setSize(kWidth, 2 * kPad + 6 * kRowHeight + 5 * kGap);
}

std::optional<synth::TempoPosition> TempoChangeEditor::shownPosition() const {
    const auto text = barField_.getText().trim();
    if (text == openedText_)
        return openedAt_;
    if (text.containsChar('.') || text.getIntValue() < 1)
        return std::nullopt;
    return synth::TempoPosition(juce::jmin(synth::kMaxTempoChangeBar, text.getIntValue() - 1));
}

void TempoChangeEditor::load(synth::TempoPosition position) {
    const bool songStart = position == synth::TempoPosition();
    const auto& state = transport_.getDocumentState();
    const auto& map = transport_.getTempoMap();
    const auto& before = map.segmentAtBar(position.onBarLine() ? std::max(0, position.bar - 1) : position.bar);
    // The tempo arriving there, so a ramp before it shows where it has got to.
    const double arriving = map.bpmAtBeat(std::max(0.0, map.beatOf(position) - 1.0e-6));
    bool ramp = false;
    juce::String tempo;
    juce::String signature;
    bool removable = false;
    if (songStart) {
        tempo = formatTempo(state.bpm);
        signature = juce::String(state.timeSigNumerator) + "/" + juce::String(state.timeSigDenominator);
    } else if (const auto* change = state.changes.at(position)) {
        removable = true;
        if (change->bpm > 0.0)
            tempo = formatTempo(change->bpm);
        ramp = change->ramp;
        if (change->numerator > 0)
            signature = juce::String(change->numerator) + "/" + juce::String(change->denominator);
    }
    tempoField_.setText(tempo, false);
    signatureField_.setText(signature, false);
    tempoField_.setTextToShowWhenEmpty(formatTempo(arriving), juce::Colours::grey);
    rampToggle_.setToggleState(ramp, juce::dontSendNotification);
    rampToggle_.setEnabled(!songStart); // bar 1 has no tempo before it to glide from
    signatureField_.setTextToShowWhenEmpty(juce::String(before.numerator) + "/" + juce::String(before.denominator),
                                           juce::Colours::grey);
    const juce::String tempoTitle =
        juce::String("Tempo from ") + (position.onBarLine() ? "this bar" : "here") + ", in beats per minute";
    tempoField_.setTitle(tempoTitle);
    tempoField_.setTooltip(tempoTitle);
    signatureCaption_.setEnabled(position.onBarLine());
    signatureField_.setEnabled(position.onBarLine());
    signatureField_.setTooltip(position.onBarLine() ? kSignatureTitle
                                                    : "A time signature can only change on a bar line");
    removeButton_.setEnabled(removable);
    error_.setText({}, juce::dontSendNotification);
}

bool TempoChangeEditor::apply() {
    const auto position = shownPosition();
    const auto tempoText = tempoField_.getText().trim();
    const auto signatureText = signatureField_.getText().trim();
    auto fail = [this](const juce::String& reason) {
        error_.setText(reason, juce::dontSendNotification);
        return false;
    };

    if (!position)
        return fail("Type a whole bar number");
    const bool songStart = *position == synth::TempoPosition();
    synth::TempoChange change;
    change.bar = position->bar;
    change.offset = position->offsetBeats();
    if (tempoText.isNotEmpty()) {
        change.bpm = tempoText.getDoubleValue();
        if (change.bpm < synth::TransportService::kMinBpm || change.bpm > synth::TransportService::kMaxBpm)
            return fail("Tempo must be " + juce::String((int)synth::TransportService::kMinBpm) + " to " +
                        juce::String((int)synth::TransportService::kMaxBpm));
    }
    if (signatureText.isNotEmpty()) {
        change.numerator = signatureText.upToFirstOccurrenceOf("/", false, false).getIntValue();
        change.denominator = signatureText.fromFirstOccurrenceOf("/", false, false).getIntValue();
        synth::TempoChangeList probe;
        probe.put({1, 0.0, change.numerator, change.denominator});
        if (change.numerator <= 0 || !synth::isValidTempoChangeList(probe))
            return fail("Use a signature like 3/4 or 6/8");
    }
    change.ramp = rampToggle_.getToggleState() && change.bpm > 0.0;
    if (!songStart && rampToggle_.getToggleState() && change.bpm <= 0.0)
        return fail("A ramp needs a tempo to arrive at");

    if (songStart) {
        if (change.bpm > 0.0)
            transport_.setBpm(change.bpm);
        if (change.numerator > 0)
            transport_.setTimeSignature(change.numerator, change.denominator);
        return true;
    }
    auto changes = transport_.getDocumentState().changes;
    if (change.bpm <= 0.0 && change.numerator <= 0)
        changes.remove(*position);
    else if (!changes.put(change))
        return fail("The song has no room for more changes");
    if (!transport_.setTempoChanges(changes))
        return fail("That change could not be applied");
    return true;
}

void TempoChangeEditor::remove() {
    const auto position = shownPosition();
    if (!position)
        return;
    auto changes = transport_.getDocumentState().changes;
    changes.remove(*position);
    transport_.setTempoChanges(changes);
}

void TempoChangeEditor::done() {
    if (onDone)
        onDone();
}

// Typing starts in the tempo field as soon as the popover is up.
void TempoChangeEditor::parentHierarchyChanged() {
    if (focusGiven_ || !isShowing())
        return;
    focusGiven_ = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::TextEditor>(&tempoField_)] {
        if (safe != nullptr && safe->isShowing())
            safe->grabKeyboardFocus();
    });
}

void TempoChangeEditor::resized() {
    auto area = getLocalBounds().reduced(kPad);
    auto row = [&area] {
        auto r = area.removeFromTop(kRowHeight);
        area.removeFromTop(kGap);
        return r;
    };
    auto place = [&row](juce::Label& caption, juce::Component& field) {
        auto r = row();
        caption.setBounds(r.removeFromLeft(kCaptionWidth));
        field.setBounds(r);
    };
    place(barCaption_, barField_);
    place(tempoCaption_, tempoField_);
    place(signatureCaption_, signatureField_);
    rampToggle_.setBounds(row());
    error_.setBounds(row());
    auto buttons = row();
    applyButton_.setBounds(buttons.removeFromRight((buttons.getWidth() - kGap) / 2));
    buttons.removeFromRight(kGap);
    removeButton_.setBounds(buttons);
}

void TempoChangeEditor::paint(juce::Graphics& g) {
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel()))
        error_.setColour(juce::Label::textColourId, lf->getTheme().colors.warning);
    juce::Component::paint(g);
}

} // namespace synth::ui
