#pragma once

#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

/** What the transport's position readout (and the ruler) show: bars and beats, minutes and seconds, or both. */
enum class TimeDisplayMode { Bars, Time, Both };

/** The mode after `mode` in the cycle Bars, Time, Both, Bars. */
TimeDisplayMode nextTimeDisplayMode(TimeDisplayMode mode) noexcept;
/** The stored form of a mode ("bars", "time", "both"); an unknown text reads as Bars. */
juce::String timeDisplayModeToString(TimeDisplayMode mode);
TimeDisplayMode timeDisplayModeFromString(const juce::String& text);
/** The mode in plain words, for tooltips, the screen reader and the hint. */
juce::String timeDisplayModeName(TimeDisplayMode mode);
/** Whether the ruler also labels its bars with their clock time in `mode`. */
bool timeDisplayShowsClock(TimeDisplayMode mode) noexcept;

/** A clock time as "MM:SS" (tenths off) or "MM:SS.t" (tenths on), hours when it reaches one ("H:MM:SS"). Rounded
 *  once, in whole tenths (or seconds), then split, so 59.97 s reads 01:00.0, never 00:60.0. A negative or non-finite
 *  time reads as zero. */
juce::String formatClock(double seconds, bool tenths);

/** The readout's lines for `mode`: the bar position in Bars; "position / song length" in Time; both lines in Both. */
juce::StringArray readoutLinesFor(TimeDisplayMode mode, const juce::String& barBeat, double positionSeconds,
                                  double songLengthSeconds);

/** The transport bar's position readout: a Tab stop that cycles the display mode on a click or Return. Paints one or
 *  two lines of monospaced text in a box of fixed width, so the digits never shift the controls beside it, and
 *  cross-fades the old lines into the new ones when the mode changes. */
class TransportReadout : public juce::Button {
public:
    TransportReadout();
    ~TransportReadout() override;

    /** Replaces the lines (a poll's new position); true when they differ. Repaints only then. */
    bool setLines(const juce::StringArray& lines);
    /** Replaces the lines for a new mode: the old lines fade out as the new ones fade in. */
    void switchLines(const juce::StringArray& lines);
    /** The lines joined with a newline, as painted now. */
    juce::String getText() const { return lines_.joinIntoString("\n"); }
    /** 0 while the old lines still show, 1 once the new ones have landed. */
    float getCrossFadeForTest() const noexcept { return fade_; }
    bool isCrossFadingForTest() const noexcept { return driver_.isRunning(); }
    void completeCrossFadeForTest() { driver_.completeForTest(); }
    void stepCrossFadeForTest(double ms) { driver_.stepForTest(ms); }

    static constexpr double kCrossFadeMs = 160.0;

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void paintLines(juce::Graphics& g, const juce::StringArray& lines, float alpha) const;

    juce::StringArray lines_;
    juce::StringArray outgoing_;
    float fade_ = 1.0f;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver driver_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TransportReadout)
};

} // namespace synth::ui
