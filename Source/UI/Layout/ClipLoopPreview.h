#pragma once

#include "UI/Layout/FadeAmount.h"
#include "UI/Timeline/TimelinePlayheadOverlay.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

class ShortcutManager;

// ClipLoopPreview: the "Play clip" control every clip editor shares (drum machine, piano roll): the button, its words
// and shortcut, the running state, and the cross-fade between the song's playhead line and the loop's. The loop itself
// runs on the audio thread; the owner starts and stops it through ClipLoopHooks. Message thread only.
namespace synth::ui {

/** The Play clip button: its words, or the play / stop icon when a header is too narrow for them. */
class ClipLoopButton : public juce::TextButton {
public:
    static constexpr int kMinTextWidth = 40;
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    /** Icon only, the tooltip starts with the name. */
    juce::String getTooltip() override;
};

class ClipLoopPreview {
public:
    /** Adds the button to `editor`. `hooks` must outlive this object (the editor itself). */
    ClipLoopPreview(juce::Component& editor, ClipLoopHooks& hooks, const juce::String& buttonId);

    juce::TextButton& button() noexcept { return button_; }
    /** The open clip's absolute beat range; false when there is no clip. */
    std::function<bool(double& startBeat, double& endBeat)> clipRange;
    /** The shortcut manager the tooltip's key is read from (may be null: the default key). */
    void setShortcutManager(const ShortcutManager* manager);

    bool isPlaying() const noexcept { return playing_; }
    /** Whether the audio side runs the loop now (the owner's loop beat is a number); false with no owner hook. */
    bool isLoopRunning() const;
    /** Play clip was pressed while the song played: the loop starts once the song has stopped. */
    bool isWaitingForSongStop() const noexcept { return startAfterSongStops_; }
    void start();
    /** Stops the loop; every way an editor stops showing its clip ends it too. */
    void stop();
    void toggle();
    /** A non-empty `reason` greys the button (the reason its tooltip) and stops the loop; empty makes it live. */
    void setUnavailable(const juce::String& reason);
    /** The chord was pressed while unavailable. */
    std::function<void()> onRefused;
    /** Toggles when `key` is the Play clip chord. */
    bool handleKey(const juce::KeyPress& key);
    /** The clip moved or was resized under a running loop: loop its new range. */
    void clipMayHaveMoved();
    /** Call with each song playhead beat; while looping, replaces it with the loop's. Ends a loop that ended itself. */
    void follow(double& beat);
    /** Call on every transport poll: the song playing ends the loop; stopped, it starts one pressed while it played. */
    void transportChanged(bool songPlaying);

    /** The editor's area of the playhead line at `beat`; a fade frame repaints only the two lines' strips. */
    std::function<juce::Rectangle<int>(double beat)> lineStrip;

    /** Draws the playhead: one line at `lineX`, or while the loop's line is fading, the two lines cross-faded. */
    void paintPlayhead(juce::Graphics& g, juce::Rectangle<int> grid, float width, juce::Colour colour, int lineX,
                       const std::function<double(double beat)>& beatToX) const;
    /** How far the loop's line has faded in (0 when stopped, 1 while looping). */
    float fadeValue() const noexcept { return fade_.value(); }

private:
    void refreshTexts();
    void forgetLoopThatEnded();

    juce::Component& editor_;
    ClipLoopHooks& hooks_;
    const ShortcutManager* shortcuts_ = nullptr;
    ClipLoopButton button_;
    FadeAmount fade_;
    bool playing_ = false;
    bool startAfterSongStops_ = false;
    juce::String unavailable_;
    double start_ = 0.0;
    double end_ = 0.0;
    double songBeat_ = 0.0;
    double loopBeat_ = 0.0;
};

} // namespace synth::ui
