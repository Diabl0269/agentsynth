#pragma once

#include "AudioClipEditorSpan.h"
#include "AudioClipEditorStrip.h"
#include "UI/Timeline/RangeSelectionModel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

// The part of the audio selected in the audio clip editor: its drag, its look and the strip that grows out of it. It
// changes nothing in the document; docs/timeline/clips.md "Selecting a part".
namespace synth::ui {

class AudioClipEditorSelection {
public:
    struct Host {
        std::function<AudioClipSpan()> span;
        std::function<double(double beat)> beatToX;
        std::function<juce::Rectangle<int>()> body; // on screen, where the pieces are drawn
        std::function<void()> changed;              // the selected part is another one, or none
    };

    AudioClipEditorSelection(juce::Component& owner, Host host, std::vector<AudioClipEditorStrip::Action> actions);
    ~AudioClipEditorSelection();

    /** The selected part, clamped to the span; empty while there is none or it has no width. */
    std::optional<AudioClipSpan> part() const;
    bool contains(double beat) const;
    /** The end that moves: what a key step carries. Without a selection, empty. */
    std::optional<double> movingEdge() const;

    // ---- The drag (beats already snapped) ----
    void press(double beat, bool extend);
    void dragTo(double beat);
    void release();
    /** Back to what was selected before the press; the rest of that drag does nothing. False without a drag. */
    bool cancelDrag();
    bool isDragging() const noexcept { return dragging_; }

    /** Selects from `anchor` to `extent`, or only moves the extent of the selection there is. */
    void extendFrom(double anchor, double extent);
    void clear();
    /** Drops everything at once, for an editor that opens or closes. */
    void reset();
    /** After a scroll, a zoom, a resize or an edit: the strip follows the selected part and re-reads what it can do. */
    void relayout();

    void paint(juce::Graphics& g);
    AudioClipEditorStrip& strip() noexcept { return strip_; }
    const AudioClipEditorStrip& strip() const noexcept { return strip_; }

    float leavingWashAlphaForTest() const noexcept { return leavingAlpha_; }
    void completeMotionForTest();

private:
    double clamped(double beat) const;
    juce::Rectangle<int> rectOf(const AudioClipSpan& part) const;
    void set(const RangeSelectionModel& next);
    void fadeOut(const AudioClipSpan& part);
    void repaintPart(const std::optional<AudioClipSpan>& part);

    juce::Component& owner_;
    Host host_;
    RangeSelectionModel range_;
    RangeSelectionModel beforePress_;
    bool dragging_ = false;
    std::optional<AudioClipSpan> leaving_; // the part whose wash is fading away
    float leavingAlpha_ = 0.0f;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    AudioClipEditorStrip strip_;
};

} // namespace synth::ui
