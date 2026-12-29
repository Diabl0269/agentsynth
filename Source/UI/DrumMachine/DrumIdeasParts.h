#pragma once

#include "DrumIdeas.h"
#include "UI/Layout/SpaceClaimingButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

// The pieces the drum Ideas popover is built from: the starter chip, the small picture of a take, and the one-pass
// audition of a take. docs/timeline/drum-machine.md#ideas.
namespace synth::ui {

/** A starter chip. Once chosen it stays lit: an accent wash, an accent border and semibold text, eased with the
 *  shared button ease. It is a toggle for the screen reader (its state is "selected") but a press never clears it. */
class DrumStarterChip : public juce::TextButton {
public:
    explicit DrumStarterChip(const juce::String& name);
    void paintButton(juce::Graphics& g, bool over, bool down) override;
    /** Lit or not; the accessible title follows ("House starter, selected"). */
    void setSelected(bool selected);
    bool isSelected() const noexcept { return getToggleState(); }

private:
    juce::String baseTitle_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumStarterChip)
};

/** One small picture of a take: a few pixels per step, a row per drum. A button, so a take is a Tab stop and Space or
 *  a click plays it. */
class DrumMiniGrid : public SpaceClaimingButton<juce::Button> {
public:
    DrumMiniGrid();
    void setNotes(std::vector<synth::MidiNote> notes, const drumideas::Grid& grid);
    bool isEmptyTake() const noexcept { return notes_.empty(); }
    const std::vector<synth::MidiNote>& getNotes() const noexcept { return notes_; }
    /** What an empty picture says ("Take 2"). */
    void setEmptyText(const juce::String& text) { emptyText_ = text; }
    void setPlaying(bool playing);
    bool isPlaying() const noexcept { return playing_; }
    /** Where the pass has got to, 0..1; the line is drawn while playing. */
    void setPlayhead(float fraction);
    float getPlayhead() const noexcept { return playhead_; }
    void paintButton(juce::Graphics& g, bool over, bool down) override;

private:
    std::vector<synth::MidiNote> notes_;
    drumideas::Grid grid_;
    juce::String emptyText_;
    bool playing_ = false;
    float playhead_ = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumMiniGrid)
};

/** Plays a take once, in time, outside the transport: each hit is handed to `onHit` when its moment comes. */
class DrumTakeAudition : private juce::Timer {
public:
    static constexpr int kTickMs = 10;
    DrumTakeAudition() = default;
    ~DrumTakeAudition() override { stop(); }

    std::function<void(int pitch, int velocity)> onHit;
    std::function<void()> onFinished;
    /** How far the pass has got, 0..1. */
    std::function<void(float)> onProgress;

    void start(const std::vector<synth::MidiNote>& notes, double lengthBeats, double secondsPerBeat);
    void stop();
    bool isPlaying() const noexcept { return isTimerRunning(); }
    /** Fires every hit due by `elapsedSeconds` (the timer's own tick, callable by a test). */
    void advanceTo(double elapsedSeconds);

private:
    void timerCallback() override;

    std::vector<synth::MidiNote> notes_;
    size_t next_ = 0;
    double spb_ = 0.5;
    double totalSeconds_ = 0.0;
    double startedMs_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumTakeAudition)
};

/** The Ideas panel's keys: bare Up/Down step to the neighbouring control (a panel of controls takes Up/Down, a bar
 * takes Left/Right: docs/development/accessibility.md#key-rings), stopping at both ends. Escape is not claimed: it
 * reaches the popover, which closes it. A slider and the side switch give their Up/Down up here and keep
 * Left/Right. Attached to every control, hidden and greyed ones too, since both come and go. */
class DrumIdeasKeys : public juce::KeyListener {
public:
    explicit DrumIdeasKeys(juce::Component& root)
        : root_(root) {}

    bool keyPressed(const juce::KeyPress& key, juce::Component* origin) override;
    /** Where the last Up or Down asked focus to go (null: nowhere, an end of the panel); a test reads it because focus
     *  calls do nothing without a native window. */
    juce::Component* getLastStepForTest() const noexcept { return lastStep_; }

private:
    juce::Component& root_;
    juce::Component* lastStep_ = nullptr;
};

} // namespace synth::ui
