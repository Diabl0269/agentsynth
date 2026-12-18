// ClipFadeGainHandles.h
//
// What an audio clip shows while it is selected: two square handles for the fades (fade in top left, fade out top
// right) and the clip volume line, a thin horizontal line across the whole clip that is dragged up or down from any
// point along it, its height showing the clip gain. A drag keeps its values here, apart from the document: the lane
// paints the clip from them (the fade shading, the volume line, the waveform height) and the release commits exactly
// them through the doc's own
// setClipFades and setClipGainDb as ONE undo step, so what the drag shows is what plays. Esc abandons it. The fade is
// the linear one the audio engine plays; there is no curve field.
//
// Two surfaces show them: the clip lane (every selected audio clip; its adapter, LaneHost, is a friend of the lane so
// the lane's header stays small) and the audio clip editor (the open clip, larger). Each answers the Host questions
// below. An undo or redo that changes a clip's fades or gain glides the drawn values from the old to the new ones
// (syncGlide) instead of jumping.
#pragma once

#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <array>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <vector>

class AppUndoManager;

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

    // The clip gain range the line can reach, and its resolution. Playback accepts any dB (it is silent at -100 and
    // below); the line keeps to a range a person can use: -96 is far below hearing, +36 is sixty-three times the level.
    static constexpr double kMinGainDb = -96.0;
    static constexpr double kMaxGainDb = 36.0;
    static constexpr double kGainStepDb = 0.1;
    static constexpr double kGainDbPerPixel = 0.25; // a drag of 4 px is 1 dB
    static constexpr double kFineDragFactor = 0.1;  // Shift: a tenth of the normal movement
    static constexpr double kKeyGainStepDb = 0.5;
    static constexpr int kHandleSize = 10;     // on the lane; the editor draws them larger
    static constexpr int kGainHitHeight = 16;  // the volume line's grab band, centred on the line
    static constexpr int kGainBandHeight = 12; // the faint accent band drawn behind the line
    static constexpr int kGainLineThickness = 2;

    struct Rects {
        // `gain` is the volume line's grab band: the clip's width, kGainHitHeight tall, centred on the line at
        // `gainLineY`.
        juce::Rectangle<int> fadeIn, fadeOut, gain;
        int gainLineY = 0;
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
    // The fade handles are squares on top of the line's band, so a press where they meet takes the fade.
    static Handle handleAt(const Rects& rects, juce::Point<int> pos);
    // The line's height in a clip drawn in `clipRect`: -96 dB at the bottom, +36 at the top, kGainHitHeight / 2 in from
    // each edge so the grab band stays inside the clip.
    static int gainLineY(juce::Rectangle<int> clipRect, double gainDb);
    // The pointer movement a gain drag counts: `dyPx` scaled by kFineDragFactor when `fine` (Shift is held).
    static double gainDragStepPx(double dyPx, bool fine) noexcept;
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
    // fade handles and the centre of the volume line of the first selected audio clip so a test-mode scenario can press
    // them by id. They take no clicks.
    void addAnchors();
    void syncAnchors();

    // ---- Undo and redo glide ----
    // Reads every audio clip's stored fades and gain from the document: a change that an undo or redo made glides
    // (160 ms, the shared KeyedTween), any other change lands at once. The lane calls it at the end of each refresh
    // from the document, the editor at the start of its paint.
    void syncGlide();
    bool isGliding() const noexcept;
    void forceGlideForTest(bool on);
    void stepGlideForTest(double ms);

    // ---- Test hooks ----
    Rects rectsForClipForTest(synth::ClipId id) const;
    Rects rectsFor(const synth::Clip& clip, juce::Rectangle<int> rect) const;
    Handle getActiveHandleForTest() const noexcept { return active_; }
    Values getPreviewForTest() const noexcept { return preview_; }
    int handleSize() const noexcept { return size_; }

private:
    class LaneHost;
    struct GlideState;
    bool commit(synth::ClipId id, const Values& values);
    const synth::Clip* clipWithHandles(synth::ClipId id) const;
    void paintVolumeLine(juce::Graphics& g, juce::Rectangle<int> clipRect, const Rects& rects,
                         juce::Colour accent) const;
    void paintReadout(juce::Graphics& g, juce::Rectangle<int> clipRect, const Rects& rects) const;
    const std::vector<synth::CrossfadeFades>& crossfadeOf(const synth::Track& track);

    std::unique_ptr<Host> ownedHost_; // the lane's adapter; null for a surface that is its own host
    Host& host_;
    int size_ = kHandleSize;
    std::array<const char*, 3> anchorIds_{};
    std::array<std::unique_ptr<juce::Component>, 3> anchors_;
    Handle active_ = Handle::None;
    synth::ClipId clip_;
    Values start_, preview_;
    int pressY_ = 0;
    int lastY_ = 0;
    double effectivePx_ = 0.0; // the gain drag's counted movement (Shift makes some of it count less)
    juce::Point<int> pointer_; // the last drag position, where the gain readout sits
    std::unique_ptr<GlideState> glide_;
    std::map<std::int64_t, std::vector<synth::CrossfadeFades>> crossfades_; // per track, rebuilt each paint
};

} // namespace synth::ui
