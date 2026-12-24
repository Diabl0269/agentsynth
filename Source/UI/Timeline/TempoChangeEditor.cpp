#include "TempoChangeEditor.h"

#include "Transport/TransportService.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr int kWidth = 250;
constexpr int kRowHeight = 24;
constexpr int kGap = 6;
constexpr int kPad = 8;
constexpr int kCaptionWidth = 96;

juce::String formatTempo(double bpm) {
    const auto text = juce::String(bpm, 2);
    return text.endsWith(".00") ? text.dropLastCharacters(3) : text;
}
} // namespace

TempoChangeEditor::TempoChangeEditor(synth::TransportService& transport, int bar)
    : transport_(transport) {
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
    setUp(tempoCaption_, "Tempo (BPM)", tempoField_, "Tempo from this bar, in beats per minute");
    setUp(signatureCaption_, "Time signature", signatureField_, "Time signature from this bar, as N/D");
    barField_.setInputRestrictions(6, "0123456789");
    tempoField_.setInputRestrictions(7, "0123456789.");
    signatureField_.setInputRestrictions(5, "0123456789/");
    barField_.onTextChange = [this] {
        if (barField_.getText().getIntValue() > 0)
            load(shownBar());
    };

    rampToggle_.setTitle("Ramp into this tempo");
    rampToggle_.setTooltip(
        "Glide gradually from the tempo before to this one, arriving at this bar, instead of jumping");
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

    barField_.setText(juce::String(bar + 1), false);
    load(bar);
    setTitle("Tempo and time signature change");
    setSize(kWidth, 2 * kPad + 6 * kRowHeight + 5 * kGap);
}

int TempoChangeEditor::shownBar() const {
    return juce::jlimit(0, synth::kMaxTempoChangeBar, barField_.getText().getIntValue() - 1);
}

void TempoChangeEditor::load(int bar) {
    const auto& state = transport_.getDocumentState();
    const auto& map = transport_.getTempoMap();
    const auto& before = map.segmentAtBar(std::max(0, bar - 1));
    // The tempo arriving at the bar, so a ramp before it shows where it has got to.
    const double arriving = map.bpmAtBeat(std::max(0.0, map.beatOfBar(bar) - 1.0e-6));
    bool ramp = false;
    juce::String tempo;
    juce::String signature;
    bool removable = false;
    if (bar == 0) {
        tempo = formatTempo(state.bpm);
        signature = juce::String(state.timeSigNumerator) + "/" + juce::String(state.timeSigDenominator);
    } else if (const auto* change = state.changes.atBar(bar)) {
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
    rampToggle_.setEnabled(bar > 0); // bar 1 has no tempo before it to glide from
    signatureField_.setTextToShowWhenEmpty(juce::String(before.numerator) + "/" + juce::String(before.denominator),
                                           juce::Colours::grey);
    removeButton_.setEnabled(removable);
    error_.setText({}, juce::dontSendNotification);
}

bool TempoChangeEditor::apply() {
    const int bar = shownBar();
    const auto tempoText = tempoField_.getText().trim();
    const auto signatureText = signatureField_.getText().trim();
    auto fail = [this](const juce::String& reason) {
        error_.setText(reason, juce::dontSendNotification);
        return false;
    };

    synth::TempoChange change;
    change.bar = bar;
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
    if (bar > 0 && rampToggle_.getToggleState() && change.bpm <= 0.0)
        return fail("A ramp needs a tempo to arrive at");

    if (bar == 0) {
        if (change.bpm > 0.0)
            transport_.setBpm(change.bpm);
        if (change.numerator > 0)
            transport_.setTimeSignature(change.numerator, change.denominator);
        return true;
    }
    auto changes = transport_.getDocumentState().changes;
    if (change.bpm <= 0.0 && change.numerator <= 0)
        changes.remove(bar);
    else if (!changes.put(change))
        return fail("The song has no room for more changes");
    if (!transport_.setTempoChanges(changes))
        return fail("That change could not be applied");
    return true;
}

void TempoChangeEditor::remove() {
    auto changes = transport_.getDocumentState().changes;
    changes.remove(shownBar());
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
