#pragma once

#include "UI/Layout/FadeAmount.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

class ShortcutManager;

// ClipLoopPreview: the "Play clip" control every clip editor shares (drum machine, piano roll): the button, its words
// and shortcut, the running state, and the cross-fade between the song's playhead line and the loop's. The loop itself
// runs on the audio thread; the owner starts and stops it through ClipLoopHooks. Message thread only.
namespace synth::ui {

/** What a clip editor's owner wires so Play clip can loop the open clip. An editor derives from it. */
struct ClipLoopHooks {
    /** Asks the owner to loop [startBeat, endBeat) (absolute beats) on the clip's track; false when nothing can. */
    std::function<bool(double startBeat, double endBeat)> onStartClipPreview;
    std::function<void()> onStopClipPreview;
    /** The loop's current absolute beat, NaN once it has ended. */
    std::function<double()> clipPreviewBeat;
    /** The loop started or stopped; the owner keeps the playhead's frames running while it plays. */
    std::function<void(bool playing)> onClipPreviewChanged;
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
    void start();
    /** Stops the loop; every way an editor stops showing its clip ends it too. */
    void stop();
    void toggle();
    /** Toggles when `key` is the Play clip chord. */
    bool handleKey(const juce::KeyPress& key);
    /** The clip moved or was resized under a running loop: loop its new range. */
    void clipMayHaveMoved();
    /** Call with each song playhead beat; while looping, replaces it with the loop's. Ends a loop that ended itself. */
    void follow(double& beat);

    /** Draws the playhead: one line at `lineX`, or while the loop's line is fading, the two lines cross-faded. */
    void paintPlayhead(juce::Graphics& g, juce::Rectangle<int> grid, float width, juce::Colour colour, int lineX,
                       const std::function<double(double beat)>& beatToX) const;
    /** How far the loop's line has faded in (0 when stopped, 1 while looping). */
    float fadeValue() const noexcept { return fade_.value(); }

private:
    void refreshTexts();

    juce::Component& editor_;
    ClipLoopHooks& hooks_;
    const ShortcutManager* shortcuts_ = nullptr;
    juce::TextButton button_;
    FadeAmount fade_;
    bool playing_ = false;
    double start_ = 0.0;
    double end_ = 0.0;
    double songBeat_ = 0.0;
    double loopBeat_ = 0.0;
};

} // namespace synth::ui
