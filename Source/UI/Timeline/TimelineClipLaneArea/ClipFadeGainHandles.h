// ClipFadeGainHandles.h
//
// What an audio clip shows while it is selected or the pointer is over it: two square handles for the fades (fade in
// top left, fade out top right), a round dot on each fade's slope that bends it (its curve), and the clip volume line,
// a thin horizontal line across the whole clip that is dragged up or down from any point along it, its height showing
// the clip gain. A drag keeps its values here, apart from the document: the lane paints the clip from them, the doc's
// mix preview plays them (TimelineDoc::setClipMixPreview, so the drag is heard while it moves) and the release commits
// exactly them as ONE undo step, so what the drag shows is what plays. Esc abandons it and puts the old sound back. The
// fade's shape is synth::fadeCurveGain, the same function the audio engine plays.
//
// A clip that is only hovered fades them in, and its volume line answers on a thin strip round the line itself, so a
// press anywhere else still selects and moves the clip; a selected clip's line has the wide band. A press on a hovered
// clip's handle edits that clip and leaves the selection alone; a click that moves nothing selects the clip as a click
// anywhere on it does.
//
// Two surfaces show them: the clip lane (every selected audio clip; its adapter, LaneHost, is a friend of the lane so
// the lane's header stays small) and the audio clip editor (the open clip, larger). Each answers the Host questions
// below. An undo or redo that changes a clip's fades or gain glides the drawn values from the old to the new ones
// (syncGlide) instead of jumping.
#pragma once

#include "Timeline/AudioClipCrossfade.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <array>
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>
#include <optional>
#include <vector>

class AppUndoManager;

namespace synth {
struct ClipEdgeRamps; // Timeline/AudioClipEdgeDeclick.h
struct Track;         // Timeline/TimelineDoc/TimelineDoc.h, as is TimelineDoc
class TimelineDoc;
} // namespace synth

namespace synth::ui {

class TimelineClipLaneArea;

class ClipFadeGainHandles {
public:
    enum class Handle { None, FadeIn, FadeOut, Gain, CurveIn, CurveOut };

    struct Values {
        double fadeInBeats = 0.0;
        double fadeOutBeats = 0.0;
        double gainDb = 0.0;
        double fadeInCurve = 0.0; // -1..1, 0 = straight
        double fadeOutCurve = 0.0;
        bool operator==(const Values& o) const noexcept = default;
        static Values of(const synth::Clip& clip) noexcept;
    };

    // The clip gain range the line can reach, and its resolution. Playback accepts any dB (it is silent at -100 and
    // below); the line keeps to a range a person can use: -96 is far below hearing, +36 is sixty-three times the level.
    static constexpr double kMinGainDb = -96.0;
    static constexpr double kMaxGainDb = 36.0;
    static constexpr double kGainStepDb = 0.1;
    static constexpr double kGainDbPerPixel = 0.25; // a drag of 4 px is 1 dB
    static constexpr double kFineDragFactor = 0.1;  // Shift: a tenth of the normal movement
    static constexpr double kKeyGainStepDb = 0.5;
    static constexpr int kHandleSize = 10;        // on the lane; the editor draws them larger
    static constexpr int kHandleMargin = 3;       // from a clip's edge to a handle
    static constexpr int kNameStripHeight = 13;   // the lane's clip name strip; its fade handles sit below it
    static constexpr int kGainHitHeight = 16;     // the volume line's grab band, centred on the line
    static constexpr int kGainHoverHitHeight = 4; // the same while the clip is only hovered
    // A selected clip shorter than this (one on a take lane) keeps the thin band: the wide one would cover its body.
    static constexpr int kMinWideBandClipHeight = 3 * kGainHitHeight;
    static constexpr int kGainBandHeight = 12; // the faint accent band drawn behind the line
    static constexpr int kGainLineThickness = 2;
    // The curve dot stays this share of the fade in from each end, where a bend still has room to show.
    static constexpr double kDotMinT = 0.1;
    static constexpr double kDotMaxT = 0.9;
    static constexpr double kCurveStep = 0.01;
    static constexpr double kKeyCurveStep = 0.1;
    // The fade out's key chord when no shortcut manager is installed: ShortcutManager's default (Ctrl+Alt on the Mac,
    // Ctrl+Alt+Shift elsewhere, where Cmd is Ctrl and Cmd+Alt+arrows stay free).
    static constexpr int kFadeOutKeyMods =
#if JUCE_MAC
        juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier;
#else
        juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
#endif
    static constexpr int kMinCurveDotFadePx = 30; // a fade narrower than this shows no dot (it would crowd the handle)
    static constexpr double kPreviewIntervalMs = 30.0; // the live sound follows a drag at most this often

    struct Rects {
        // `gain` is the volume line's grab band: the clip's width, kGainHitHeight tall (kGainHoverHitHeight on a clip
        // that is only hovered), centred on the line at `gainLineY`.
        // `curveIn` / `curveOut` are the curve dots, empty when the fade is too short to show one.
        juce::Rectangle<int> fadeIn, fadeOut, gain, curveIn, curveOut;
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
        virtual double beatAtX(double x) const = 0; // unsnapped, for a Shift (fine) fade drag
        // The selected clips that take handles (none on a frozen track); audio or not, MIDI clips are skipped.
        virtual std::vector<synth::ClipId> clipsWithHandles() const = 0;
        // The clip under `pos` that a pointer may edit there (not on a frozen track, only with the Select tool).
        virtual synth::ClipId clipUnder(juce::Point<int> pos) const = 0;
        virtual bool isSelected(synth::ClipId id) const = 0;
        // A handle of an unselected clip was pressed and let go without moving: a plain click on the clip.
        virtual void clicked(synth::ClipId) {}
        virtual juce::Rectangle<int> clipRect(synth::ClipId id) const = 0;
        virtual juce::Rectangle<int> drawnClipRect(synth::ClipId id) const { return clipRect(id); }
        // From the top of a clip to its fade handles.
        virtual int handleTop() const { return kHandleMargin; }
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
    // `anchorIds` name the test-mode anchors (fade in, fade out, gain, fade in curve, fade out curve); `handleSize` is
    // the handles' side in px.
    ClipFadeGainHandles(Host& host, int handleSize, std::array<const char*, 5> anchorIds);
    ~ClipFadeGainHandles();

    // ---- Pure maths (no component state) ----
    // Where the handles sit on a clip drawn in `clipRect`; `shown` false when the clip is too small for them.
    // `dotIn` / `dotOut` put a curve dot that share of the way along its fade (silent end 0); unset, it rests half way.
    static Rects rectsFor(juce::Rectangle<int> clipRect, double pixelsPerBeat, const Values& values,
                          int handleSize = kHandleSize, int handleTop = kHandleMargin, std::optional<double> dotIn = {},
                          std::optional<double> dotOut = {});
    // Where a clip's name is drawn: pinned top left, short of the link mark. No fade, selection or hover moves it.
    static juce::Rectangle<int> nameBounds(juce::Rectangle<int> clipRect, juce::Rectangle<int> linkMark);
    // Where a clip's pitch tag is drawn: its bottom right, clear of the fade handles' row, so it does not move when
    // they show. Only a volume line near silence or a fade bent far down reaches it. Empty when the clip is too small
    // to hold it there.
    static juce::Rectangle<int> pitchTagBounds(juce::Rectangle<int> clipRect, int tagWidth);
    // The fade handles are squares on top of the line's band, so a press where they meet takes the fade.
    static Handle handleAt(const Rects& rects, juce::Point<int> pos);
    // The line's height in a clip drawn in `clipRect`: -96 dB at the bottom, +36 at the top, kGainHitHeight / 2 in from
    // each edge so the grab band stays inside the clip.
    static int gainLineY(juce::Rectangle<int> clipRect, double gainDb);
    // The pointer movement a gain drag counts: `dyPx` scaled by kFineDragFactor when `fine` (Shift is held).
    static double gainDragStepPx(double dyPx, bool fine) noexcept;
    // The values a drag of `handle` reaches: `snappedBeat` is the pointer's beat (already snapped), `dy` the pointer's
    // pixels moved down since the press. A fade reaches the clip's length and shortens the other past it (withFade).
    // `start` with one fade set to `beats` (0 to the clip's length); the other keeps its start length while both fit
    // and gives way when they do not.
    static Values withFade(const Values& start, bool fadeIn, double beats, double clipLength);
    static Values dragged(Handle handle, const Values& start, double clipStart, double clipLength, double snappedBeat,
                          double dy);
    static double clampGainDb(double db);
    static double clampCurve(double curve); // to -1..1 in kCurveStep steps
    // The point of a fade's curve `t` of the way along it. `silentX` / `fullX` are the fade's ends.
    static juce::Point<int> curveDotCentre(juce::Rectangle<int> body, double silentX, double fullX, double curve,
                                           double t);
    // Where a dot rests with no pointer on its fade: half way, moved towards the silent end while that is above
    // `minCentreY` (the clip's name).
    static double restingDotT(juce::Rectangle<int> body, double curve, int minCentreY);
    // The curve that gives `gain` (0..1) at `t` (0..1) along a fade: the inverse of synth::fadeCurveGain.
    static double curveThrough(double t, double gain);
    static juce::String gainText(double db);
    static juce::String fadeText(const char* name, double beats);
    static juce::String curveText(double curve); // "Curve +40%", "Straight" at 0

    // ---- The lane's calls ----
    bool press(const juce::MouseEvent& e);
    void drag(const juce::MouseEvent& e);
    /** drag() for a pointer that has not moved while the view scrolled under it. */
    void dragTo(juce::Point<int> pos);
    bool isDraggingFade() const noexcept { return active_ == Handle::FadeIn || active_ == Handle::FadeOut; }
    void release();
    void cancel();
    // A double-click on a curve dot straightens that fade (one undo step); false anywhere else.
    bool doubleClick(const juce::MouseEvent& e);
    bool handleKey(const juce::KeyPress& key);
    bool isDragging() const noexcept { return active_ != Handle::None; }
    // Hands a held drag's values to the document's mix preview now, as the throttle's trailing timer would.
    void flushPreview();

    // What the clip shows now: the drag's values for the dragged clip, else the stored ones.
    Values valuesFor(const synth::Clip& clip) const;
    // The text the drag shows beside its handle, empty when none.
    juce::String readout() const;
    // Where that text is drawn for a clip at clipRect: never under the pointer.
    juce::Rectangle<int> readoutBounds(juce::Rectangle<int> clipRect, const Rects& rects) const;
    juce::String tooltipAt(juce::Point<int> pos) const;
    bool setCursorAt(juce::Point<int> pos);
    bool isOnHandle(juce::Point<int> pos) const;

    // ---- Hover ----
    // The pointer is at `pos`: the clip under it shows its handles. The place is kept, so a scroll, a zoom, an edit or
    // a tool change under a resting pointer finds its clip again at the next paint.
    void hoverAt(juce::Point<int> pos);
    void clearHover(); // the pointer left the surface
    synth::ClipId hoveredClip() const noexcept;
    // How far in `id`'s handles are drawn, 0 hidden to 1 shown.
    float shownAmount(synth::ClipId id) const;

    // ---- Painting ----
    void beginPaint();
    // Dark shading over the faded stretches and, on a selected or hovered clip, its handles; `clipRect` is where the
    // clip is drawn.
    void paintOver(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track,
                   juce::Rectangle<int> clipRect);
    // The held handle's value, painted after every clip: it may sit past a narrow clip's edge, over the next clip.
    void paintHeldReadout(juce::Graphics& g) const;
    // Clips what is drawn next to the clip's body and, for a gain below 0 dB, scales it vertically about the clip's
    // middle. Returns the gain drawn now, which the painter bends the wave by above 0 dB (WaveformLevel).
    double applyWaveformGain(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> clipRect) const;
    // The fades `clip` plays now: its own (a drag's, a glide's), raised by a crossfade, or an edge's automatic ramp.
    synth::CrossfadeFades playedFades(const synth::Clip& clip, const synth::Track& track);
    // `look`, a picture of `clip` drawn in `clipRect`, with the gain and the fades that play, each fade as long as it
    // is drawn there. What the too-loud mark is worked out from.
    synth::Clip asPlayed(synth::Clip look, const synth::Clip& clip, const synth::Track& track,
                         juce::Rectangle<int> clipRect);
    // Three invisible children of the lane, ids clipHandleFadeIn / clipHandleFadeOut / clipHandleGain, laid over the
    // fade handles and the centre of the volume line of the first selected (else the hovered) audio clip so a test-mode
    // scenario can press them by id. They take no clicks.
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

    // ---- Fade shapes ----
    // A fade under `pos` on a clip with handles: its handle, its curve dot or the shaded area above its slope.
    struct FadeRef {
        synth::ClipId clip;
        bool fadeIn = true;
    };
    std::optional<FadeRef> fadeAt(juce::Point<int> pos) const;
    // The preset shapes of one fade, ticked on the current one, greyed when the fade has no length.
    juce::PopupMenu buildShapeMenu(synth::ClipId id, bool fadeIn);
    // Adds "Fade in shape" and "Fade out shape" submenus to a clip's menu, so Shift+F10 reaches the presets.
    void addShapeMenus(juce::PopupMenu& menu, synth::ClipId id);
    // Opens one fade's presets at the pointer.
    void showShapeMenu(synth::ClipId id, bool fadeIn);
    // A right-click on a fade: selects its clip and opens its presets. False when no fade is under the pointer.
    bool openShapeMenu(juce::Point<int> pos);
    // Sets one fade's curve as one undo step; the drawn curve glides to it. False when nothing changed.
    bool setShape(synth::ClipId id, bool fadeIn, double curve);
    void setShowMenuHookForTest(std::function<void(const juce::PopupMenu&)> hook) { showMenu_ = std::move(hook); }

    // ---- Test hooks ----
    void forceHoverFadeForTest(bool on);
    void stepHoverFadeForTest(double ms);
    Rects rectsForClipForTest(synth::ClipId id) const;
    // The handles as drawn now, and as a pointer at `pos` finds them (a curve dot slides along its fade to it).
    Rects rectsFor(const synth::Clip& clip, juce::Rectangle<int> rect) const;
    Rects rectsAt(const synth::Clip& clip, juce::Rectangle<int> rect, juce::Point<int> pos) const;
    Handle getActiveHandleForTest() const noexcept { return active_; }
    Values getPreviewForTest() const noexcept { return preview_; }
    int handleSize() const noexcept { return size_; }

private:
    class LaneHost;
    struct GlideState;
    struct HoverState;
    class PreviewTimer;
    bool commit(synth::ClipId id, const Values& values);
    bool handleCurveKey(const juce::KeyPress& key, const synth::Clip& clip, Values& v) const;
    Rects placed(const synth::Clip& clip, juce::Rectangle<int> rect, std::optional<double> dotIn,
                 std::optional<double> dotOut) const;
    // `pos` as a share of one fade's way from its silent end, when `pos` is over that fade.
    std::optional<double> dotTAt(const synth::Clip& clip, juce::Rectangle<int> rect, juce::Point<int> pos,
                                 bool fadeIn) const;
    double drawnDotT(const synth::Clip& clip, juce::Rectangle<int> rect, bool fadeIn) const;
    void beginCurveDrag(const synth::Clip& clip, juce::Point<int> pos);
    void dragCurve(const synth::Clip& clip);
    void syncDots();
    void publishPreview();
    void endPreview();
    static bool isCurve(Handle h) noexcept { return h == Handle::CurveIn || h == Handle::CurveOut; }
    const synth::Clip* clipWithHandles(synth::ClipId id) const;
    HoverState& hoverState();
    std::vector<synth::ClipId> shownClips() const;
    void syncShown();
    float bandAmount(synth::ClipId id) const;
    void paintHandles(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> clipRect, const Rects& rects,
                      float amount) const;
    void paintVolumeLine(juce::Graphics& g, juce::Rectangle<int> clipRect, const Rects& rects, juce::Colour line,
                         float band) const;
    void paintReadout(juce::Graphics& g, juce::Rectangle<int> clipRect, const Rects& rects) const;
    const std::vector<synth::CrossfadeFades>& crossfadeOf(const std::vector<synth::Clip>& row);

    std::unique_ptr<Host> ownedHost_; // the lane's adapter; null for a surface that is its own host
    Host& host_;
    int size_ = kHandleSize;
    std::array<const char*, 5> anchorIds_{};
    std::array<std::unique_ptr<juce::Component>, 5> anchors_;
    Handle active_ = Handle::None;
    synth::ClipId clip_;
    Values start_, preview_;
    int pressX_ = 0;
    bool moved_ = false;        // the pointer has left the press point
    bool fineDrag_ = false;     // Shift at the drag's last movement
    double effectivePx_ = 0.0;  // the gain and curve drags' counted movement (Shift makes some of it count less)
    double effectiveXPx_ = 0.0; // the fade drag's, sideways
    double lastPublishMs_ = -1.0e9;
    std::unique_ptr<PreviewTimer> previewTimer_; // the trailing publish of a throttled preview
    juce::Point<int> pointer_;                   // the press or last drag position, where the gain readout sits
    std::unique_ptr<GlideState> glide_;
    synth::ClipId easeClip_; // a preset's clip: the next sync glides its change as it would an undo's
    std::function<void(const juce::PopupMenu&)> showMenu_;
    std::unique_ptr<HoverState> hover_; // made when first asked for
    double pressT_ = 0.5;               // a curve drag: the fade share and gain the pointer took hold of
    double pressGain_ = 0.5;
    double dragT_ = 0.5; // and the share the dot is drawn at now
    int grabDx_ = 0;     // px from the grabbed fade's end to the pointer at the press
    std::map<const synth::Clip*, std::vector<synth::CrossfadeFades>> crossfades_; // per row, rebuilt each paint
};

} // namespace synth::ui
