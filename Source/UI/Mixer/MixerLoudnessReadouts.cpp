// Concern: the Master column's loudness readouts -- their easing, text, tooltips, click-to-reset, screen-reader values
// and the test-mode probe. The unit is painted here, unlike in the other value fields: next to a peak in dB a bare
// "-14.2" would read as a level.
#include "MixerLoudnessReadouts.h"

#include "MixerSections/MixerSectionLayout.h"
#include "MixerValueField.h"
#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"
#include <cmath>

namespace synth::ui {

namespace {
// Seconds for a drawn number to cover about two thirds of the way to the measured one.
constexpr float kEaseSeconds = 0.12f;
// Closer than this the drawn number lands: half of the last digit shown.
constexpr float kLandWithin = 0.05f;
// How often a screen reader's value follows the number; every tick would be ten changes a second.
constexpr float kSpokenEverySeconds = 1.0f;
constexpr float kLabelFontHeight = 10.0f;
// What test mode reads for "nothing measured": the meter's own gate, as a number a scenario can compare.
constexpr double kSilentForTestMode = -70.0;

const char* nameOf(int cell) {
    return cell == MixerLoudnessReadouts::WholeSong ? "Whole song loudness" : "Loudness of the last 3 seconds";
}

float readingOf(const MasterLoudness::Reading& reading, int cell) {
    return cell == MixerLoudnessReadouts::WholeSong ? reading.integrated : reading.shortTerm;
}

// Present for its children only: a screen reader goes straight to the two values.
std::unique_ptr<juce::AccessibilityHandler> passThroughHandler(juce::Component& component) {
    return std::make_unique<juce::AccessibilityHandler>(component, juce::AccessibilityRole::ignored);
}
} // namespace

juce::String loudnessText(float lufs) { return (std::isfinite(lufs) ? juce::String(lufs, 1) : "-inf") + " LUFS"; }

// One readout: the label it paints, the field under it, and the number on its way to the measured one.
class MixerLoudnessReadouts::Readout
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    Readout(MixerLoudnessReadouts& owner, int cell)
        : owner_(owner)
        , cell_(cell) {
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        field_.setTitle(nameOf(cell));
        field_.setFieldTestId(cell == WholeSong ? "Master whole song loudness field"
                                                : "Master last 3 s loudness field");
        addAndMakeVisible(field_);
        refreshText();
    }

    void place(juce::Rectangle<int> label, juce::Rectangle<int> field) {
        setBounds(label.isEmpty() ? field : label.getUnion(field));
        label_ = label.isEmpty() ? label : label - getPosition();
        field_.setBounds(field - getPosition());
        refreshText();
        repaint();
    }

    // Eases a finite number toward a finite one. To or from silence there is nothing between, so it lands.
    void approach(float target, float elapsedSeconds) {
        const float left = target - shown_;
        const bool lands = elapsedSeconds <= 0.0f || prefersReducedMotion() || !std::isfinite(target) ||
                           !std::isfinite(shown_) || std::abs(left) < kLandWithin;
        shown_ = lands ? target : shown_ + left * (1.0f - std::exp(-elapsedSeconds / kEaseSeconds));
        refreshText();
    }

    void paint(juce::Graphics& g) override {
        if (label_.isEmpty())
            return;
        const auto& colors = synth::theme::themeOf(*this).colors;
        g.setColour(synth::theme::nudgeToReadable(colors.textMuted, {colors.surface}));
        g.setFont(synth::theme::AppLookAndFeel::uiFont(kLabelFontHeight));
        g.drawText(cell_ == WholeSong ? "Whole song" : "Last 3 s", label_, juce::Justification::centred, false);
    }

    void mouseUp(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu() || !getLocalBounds().contains(event.getPosition()))
            return;
        if (event.mods.isAltDown()) {
            if (owner_.onResetAllRequested)
                owner_.onResetAllRequested();
        } else if (cell_ == WholeSong && owner_.onResetWholeSong) {
            owner_.onResetWholeSong();
        }
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return passThroughHandler(*this);
    }

    MixerValueField& field() noexcept { return field_; }

private:
    // The unit goes first in a field too narrow for both. Judged on the widest number, so it never comes and goes
    // while the number runs.
    void refreshText() {
        const auto text = loudnessText(shown_);
        field_.setText(field_.hasRoomFor("-88.8 LUFS") ? text : text.upToFirstOccurrenceOf(" ", false, false));
    }

    MixerLoudnessReadouts& owner_;
    const int cell_;
    MixerValueField field_;
    juce::Rectangle<int> label_;
    float shown_ = LoudnessMeter::kSilence;
};

// A hidden child that reports the measured numbers, not the easing ones, to test mode.
class MixerLoudnessReadouts::StateProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit StateProbe(const MixerLoudnessReadouts& readouts)
        : readouts_(readouts) {
        setComponentID("masterLoudness");
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override {
        const auto finite = [](float lufs) { return std::isfinite(lufs) ? (double)lufs : kSilentForTestMode; };
        into.setProperty("momentaryLufs", finite(readouts_.reading_.momentary));
        into.setProperty("shortTermLufs", finite(readouts_.reading_.shortTerm));
        into.setProperty("integratedLufs", finite(readouts_.reading_.integrated));
    }

private:
    const MixerLoudnessReadouts& readouts_;
};

MixerLoudnessReadouts::MixerLoudnessReadouts() {
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(false, true);
    for (int cell = 0; cell < kNumCells; ++cell) {
        cells_[(size_t)cell] = std::make_unique<Readout>(*this, cell);
        addAndMakeVisible(*cells_[(size_t)cell]);
    }
    cells_[LastSeconds]->setTooltip("How loud the mix has sounded over the last 3 seconds. LUFS is loudness as people "
                                    "hear it: closer to 0 is louder.");
    setResetShortcutText({});
    stateProbe_ = std::make_unique<StateProbe>(*this);
    addChildComponent(*stateProbe_);
    refreshAccessibleValues();
}

MixerLoudnessReadouts::~MixerLoudnessReadouts() = default;

void MixerLoudnessReadouts::setResetShortcutText(const juce::String& key) {
    cells_[WholeSong]->setTooltip("Average loudness since you pressed Play, the number streaming services go by "
                                  "(many play songs back at about -14 LUFS). It stays after Stop. Click to start it "
                                  "over" +
                                  (key.isNotEmpty() ? " (" + key + ")" : juce::String()) +
                                  ", Option-click to reset every channel's meter too.");
}

void MixerLoudnessReadouts::update(const MasterLoudness::Reading& reading, float elapsedSeconds) {
    const bool cleared = std::isfinite(reading_.integrated) && !std::isfinite(reading.integrated);
    reading_ = reading;
    for (int cell = 0; cell < kNumCells; ++cell)
        cells_[(size_t)cell]->approach(readingOf(reading_, cell), elapsedSeconds);
    sinceSpoken_ += elapsedSeconds;
    if (cleared || elapsedSeconds <= 0.0f || sinceSpoken_ >= kSpokenEverySeconds)
        refreshAccessibleValues();
}

// The 400 ms loudness has no readout of its own; a screen reader hears it with the 3 second one.
void MixerLoudnessReadouts::refreshAccessibleValues() {
    sinceSpoken_ = 0.0f;
    for (int cell = 0; cell < kNumCells; ++cell) {
        auto value = loudnessText(readingOf(reading_, cell));
        if (cell == LastSeconds)
            value << ", right now " << loudnessText(reading_.momentary);
        cells_[(size_t)cell]->field().setAccessibleValue(value);
    }
}

bool MixerLoudnessReadouts::areShown() const noexcept { return !mixerLoudnessBounds(getLocalBounds()).isEmpty(); }

juce::Rectangle<int> MixerLoudnessReadouts::getCellBounds(int cell) const { return cells_[(size_t)cell]->getBounds(); }

juce::String MixerLoudnessReadouts::describeCell(int cell) const {
    const auto value = juce::String(nameOf(cell)) + ", " + loudnessText(readingOf(reading_, cell));
    return cell == WholeSong ? value + ". Return starts it over" : value;
}

MixerValueField& MixerLoudnessReadouts::getFieldForTest(int cell) { return cells_[(size_t)cell]->field(); }

juce::Component& MixerLoudnessReadouts::getCellForTest(int cell) { return *cells_[(size_t)cell]; }

void MixerLoudnessReadouts::resized() {
    const auto bounds = mixerLoudnessBounds(getLocalBounds());
    for (size_t cell = 0; cell < cells_.size(); ++cell) {
        cells_[cell]->place(bounds.label[cell], bounds.field[cell]);
        cells_[cell]->setVisible(!bounds.isEmpty());
    }
}

std::unique_ptr<juce::AccessibilityHandler> MixerLoudnessReadouts::createAccessibilityHandler() {
    return passThroughHandler(*this);
}

} // namespace synth::ui
