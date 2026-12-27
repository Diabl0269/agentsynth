// ClipFadeGainHandles.h
//
// The three drag handles an audio clip shows while it is selected: fade in (top left), fade out (top right) and clip
// gain (in the flat part between the fades). A drag keeps its values here, apart from the document: the lane paints the
// clip from them (the fade shading, the waveform height) and the release commits exactly them through the doc's own
// setClipFades and setClipGainDb as ONE undo step, so what the drag shows is what plays. Esc abandons it. The fade is
// the linear one the audio engine plays; there is no curve field.
//
// Two surfaces show them: the clip lane (every selected audio clip; its adapter, LaneHost, is a friend of the lane so
// the lane's header stays small) and the audio clip editor (the open clip, larger). Each answers the Host questions
// below.
#pragma once

#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

class AppUndoManager;

namespace synth {
struct ClipEdgeRamps; // Timeline/AudioClipEdgeDeclick.h
}

namespace synth::ui {

class TimelineClipLaneArea;

class ClipFadeGainHandles {
public:
    enum class Handle { None, FadeIn, FadeOut, Gain };

    struct Values {
        double fadeInBeats = 0.0;
        double fadeOutBeats = 0.0;
        double gainDb = 0.0;
        bool operator==(const Values& o) const noexcept {
            return fadeInBeats == o.fadeInBeats && fadeOutBeats == o.fadeOutBeats && gainDb == o.gainDb;
        }
    };

    // The clip gain range a handle can reach, and its resolution. Playback accepts any dB; the handle keeps to a
    // range a person can use (-60 is silent to the ear, +12 is four times the level).
    static constexpr double kMinGainDb = -60.0;
    static constexpr double kMaxGainDb = 12.0;
    static constexpr double kGainStepDb = 0.1;
    static constexpr double kGainDbPerPixel = 0.25; // a drag of 4 px is 1 dB
    static constexpr double kKeyGainStepDb = 0.5;
    static constexpr int kHandleSize = 10; // on the lane; the editor draws them larger

    struct Rects {
        juce::Rectangle<int> fadeIn, fadeOut, gain;
        bool shown = false;
    };

    // What a surface showing the handles answers. Rects are in surface() coordinates.
    struct Host {
        virtual ~Host() = default;
        virtual juce::Component& surface() = 0; // painted on, takes the mouse, holds the anchors
        virtual synth::TimelineDoc* doc() const = 0;
        virtual AppUndoManager* undoManager() const = 0;
        virtual double pixelsPerBeat() const = 0;
        virtual double snappedBeatAtX(int x) const = 0;
        virtual std::vector<synth::ClipId> clipsWithHandles() const = 0; // audio or not; MIDI clips are skipped
        virtual juce::Rectangle<int> clipRect(synth::ClipId id) const = 0;
        virtual juce::Rectangle<int> drawnClipRect(synth::ClipId id) const { return clipRect(id); }
        // The automatic edge ramps the clip plays (AudioClipEdgeDeclick.h), drawn like fades.
        virtual synth::ClipEdgeRamps edgeRamps(const synth::Track&, const synth::Clip&) = 0;
        virtual synth::ClipId keyTarget() const = 0;
        virtual bool keyMatches(const juce::KeyPress& key, const char* action,
                                const juce::KeyPress& fallback) const = 0;
        virtual double keyStepBeats() const = 0;
        virtual void dragStarted(synth::ClipId, juce::Point<int>) {}
        virtual void dragMoved(juce::Point<int>) {}
        virtual bool editRefused(synth::ClipId) { return false; } // true: the clip's track is locked; says why itself
    };

    explicit ClipFadeGainHandles(TimelineClipLaneArea& lane);
    // `anchorIds` name the three test-mode anchors (fade in, fade out, gain); `handleSize` is the handles' side in px.
    ClipFadeGainHandles(Host& host, int handleSize, std::array<const char*, 3> anchorIds);
    ~ClipFadeGainHandles();

    // ---- Pure maths (no component state) ----
    // Where the three handles sit on a clip drawn in `clipRect`; `shown` false when the clip is too small for them.
    static Rects rectsFor(juce::Rectangle<int> clipRect, double pixelsPerBeat, const Values& values,
                          int handleSize = kHandleSize);
    // Where a clip's pitch tag is drawn: its bottom right, under both rows the handles can take, so nothing covers it
    // and it does not move on selection. Empty when the clip is too small to hold it there.
    static juce::Rectangle<int> pitchTagBounds(juce::Rectangle<int> clipRect, int tagWidth);
    static Handle handleAt(const Rects& rects, juce::Point<int> pos);
    // The values a drag of `handle` reaches: `snappedBeat` is the pointer's beat (already snapped), `dy` the pointer's
    // pixels moved down since the press. Fades are clamped to the clip and cannot cross each other.
    static Values dragged(Handle handle, const Values& start, double clipStart, double clipLength, double snappedBeat,
                          double dy);
    static double clampGainDb(double db);
    static juce::String gainText(double db);
    static juce::String fadeText(const char* name, double beats);

    // ---- The lane's calls ----
    bool press(const juce::MouseEvent& e);
    void drag(const juce::MouseEvent& e);
    /** drag() for a pointer that has not moved while the view scrolled under it. */
    void dragTo(juce::Point<int> pos);
    bool isDraggingFade() const noexcept { return active_ == Handle::FadeIn || active_ == Handle::FadeOut; }
    void release();
    void cancel();
    bool handleKey(const juce::KeyPress& key);
    bool isDragging() const noexcept { return active_ != Handle::None; }

    // What the clip shows now: the drag's values for the dragged clip, else the stored ones.
    Values valuesFor(const synth::Clip& clip) const;
    // The text the drag shows beside its handle, empty when none.
    juce::String readout() const;
    juce::String tooltipAt(juce::Point<int> pos) const;
    bool setCursorAt(juce::Point<int> pos);

    // ---- Painting ----
    void beginPaint();
    // Dark shading over the faded stretches and the handles of a selected clip; `clipRect` is where the clip is drawn.
    void paintOver(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track, juce::Rectangle<int> clipRect,
                   bool selected);
    // Scales what is drawn next in the waveform, vertically about the clip's middle, by the clip's gain.
    void applyWaveformGain(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> clipRect) const;
    // How far in from its left edge the clip's name starts so the fade-in handle does not cover it.
    int nameInset(juce::Rectangle<int> clipRect, bool selected, const synth::Clip& clip) const;

    // Three invisible children of the lane, ids clipHandleFadeIn / clipHandleFadeOut / clipHandleGain, laid over the
    // handles of the first selected audio clip so a test-mode scenario can press them by id. They take no clicks.
    void addAnchors();
    void syncAnchors();

    // ---- Test hooks ----
    Rects rectsForClipForTest(synth::ClipId id) const;
    Rects rectsFor(const synth::Clip& clip, juce::Rectangle<int> rect) const;
    Handle getActiveHandleForTest() const noexcept { return active_; }
    Values getPreviewForTest() const noexcept { return preview_; }
    int handleSize() const noexcept { return size_; }

private:
    class LaneHost;
    bool commit(synth::ClipId id, const Values& values);
    const synth::Clip* clipWithHandles(synth::ClipId id) const;
    const std::vector<synth::CrossfadeFades>& crossfadeOf(const std::vector<synth::Clip>& row);

    std::unique_ptr<Host> ownedHost_; // the lane's adapter; null for a surface that is its own host
    Host& host_;
    int size_ = kHandleSize;
    std::array<const char*, 3> anchorIds_{};
    std::array<std::unique_ptr<juce::Component>, 3> anchors_;
    Handle active_ = Handle::None;
    synth::ClipId clip_;
    Values start_, preview_;
    int pressY_ = 0;
    int grabDx_ = 0; // px from the grabbed fade's end to the pointer at the press
    std::map<const synth::Clip*, std::vector<synth::CrossfadeFades>> crossfades_; // per row, rebuilt each paint
};

} // namespace synth::ui
