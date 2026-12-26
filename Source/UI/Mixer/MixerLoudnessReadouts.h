#pragma once

#include "Mixer/MasterLoudness.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// MixerLoudnessReadouts.h (docs/mixer/loudness.md): the Master column's two loudness readouts, "Last 3 s" and "Whole
// song", side by side in the row where a strip shows its pan. Each is a MixerValueField under a small label. They are
// told the engine's numbers and never ask for them; the numbers drawn ease toward the ones given.
namespace synth::ui {

class MixerValueField;

class MixerLoudnessReadouts : public juce::Component {
public:
    enum Cell { LastSeconds = 0, WholeSong = 1 };
    static constexpr int kNumCells = 2;

    MixerLoudnessReadouts();
    ~MixerLoudnessReadouts() override;

    /** One meter tick, `elapsedSeconds` after the last. Zero shows the numbers at once, without easing. */
    void update(const MasterLoudness::Reading& reading, float elapsedSeconds);

    /** The key that resets the whole-song number, for its tooltip; empty when unbound. */
    void setResetShortcutText(const juce::String& key);

    /** False when the row is too short for the numbers: nothing is drawn and the keys skip them. */
    bool areShown() const noexcept;
    /** Label and field of `cell`, in this component's coordinates. */
    juce::Rectangle<int> getCellBounds(int cell) const;
    /** What a screen reader says for `cell` when the keys reach it. */
    juce::String describeCell(int cell) const;

    /** A click on the whole-song readout. */
    std::function<void()> onResetWholeSong;
    /** An Option/Alt-click on either readout: every meter of the mixer. */
    std::function<void()> onResetAllRequested;

    MixerValueField& getFieldForTest(int cell);
    juce::Component& getCellForTest(int cell);

    void resized() override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    class Readout;
    class StateProbe;

    void refreshAccessibleValues();

    std::array<std::unique_ptr<Readout>, kNumCells> cells_;
    std::unique_ptr<juce::Component> stateProbe_;
    MasterLoudness::Reading reading_;
    float sinceSpoken_ = 0.0f; // seconds since the accessible values were last brought up to date

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MixerLoudnessReadouts)
};

/** Where the two readouts sit in the Master column's pan row: a label over each field, the fields alone in a row too
 *  short for both, and nothing (all empty) in one too short for a legible number. */
struct MixerLoudnessBounds {
    std::array<juce::Rectangle<int>, MixerLoudnessReadouts::kNumCells> label;
    std::array<juce::Rectangle<int>, MixerLoudnessReadouts::kNumCells> field;
    bool isEmpty() const noexcept { return field[0].isEmpty(); }
};
MixerLoudnessBounds mixerLoudnessBounds(juce::Rectangle<int> row);

/** "-14.2 LUFS", "-inf LUFS": a loudness with its unit. */
juce::String loudnessText(float lufs);

} // namespace synth::ui
