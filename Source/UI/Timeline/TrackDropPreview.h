#pragma once

#include "TrackDropPlan.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

// TrackDropPreview (docs/timeline/track-folders.md#dragging): what a drag of track rows shows about where it will
// land. The folder that would take the rows is lit, and the held rows move in to the indent they would have there; on
// a folder's own row they also turn see-through, so the row under them can be read. Every change eases. It is an
// overlay of the header column (it takes no mouse and no focus) that draws the light; the panel places the rows with
// depthShift() and heldAlpha().
//
// Panel flow: begin() on press, aim() as the animator's aim, update() after every step of the drag, then drop() to
// commit what was shown and release(), or abort() on Esc.
namespace synth::ui {

class TrackDropPreview final : public juce::Component {
public:
    /** The part of a folder row (its middle half) where a drop goes into the folder, down the column. */
    struct FolderZone {
        synth::TrackId folder;
        juce::Range<float> y;
    };

    TrackDropPreview();

    /** A frame of an easing change: the owner places the rows again. */
    std::function<void()> onFrame;
    /** Where a folder's row is drawn now, in this overlay's coordinates; empty when it has none. */
    std::function<juce::Rectangle<int>(synth::TrackId)> rowBoundsOf;

    void begin(TrackDrag drag, std::vector<FolderZone> zones);
    /** ReorderDragAnimator::Aim: on a folder row nothing makes room, so the row the pointer is on stays under it. */
    int aim(float pointer, int computed);
    void update(int insertion);
    const TrackDrop& drop() const noexcept { return drop_; }
    const TrackDrag& drag() const noexcept { return drag_; }

    /** The drop is committed: the rows' own places take over, the light goes out. */
    void release();
    /** Nothing is committed: the rows ease back to their own indent, the light goes out. */
    void abort();
    /** Ends everything at once. */
    void clear();

    /** True for a row the pointer holds: the dragged one and all it carries inside it. */
    bool holds(synth::TrackId track) const;
    /** What to add to a held row's depth for the indent it would have where it lands. */
    float depthShift() const noexcept { return now_.shift; }
    /** 0..1: how far the drag has settled on a folder's row, rather than between two rows. */
    float ontoAmount() const noexcept { return now_.onto; }
    float heldAlpha() const noexcept { return 1.0f - 0.75f * now_.onto; }
    /** 0..1: how lit a folder's row is as the place the drop goes into. */
    float litAmount(synth::TrackId folder) const;

    /** Covers `area` of the header column, over the rows; called whenever they are placed. */
    void place(juce::Rectangle<int> area);
    void paint(juce::Graphics& g) override;

    /** Test seam: lands an easing change (no VBlank frames reach an off-screen component). */
    void landForTest() { land(); }

private:
    struct Look {
        float shift = 0.0f;
        float onto = 0.0f;
        std::map<std::int64_t, float> lit;
    };
    void easeTo(Look target);
    void frame(float t);
    void land();
    void changed();

    TrackDrag drag_;
    std::vector<FolderZone> zones_;
    TrackDrop drop_;
    synth::TrackId onto_;
    int seenInsertion_ = -1;
    synth::TrackId seenOnto_;
    Look from_, now_, target_;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver driver_;
};

} // namespace synth::ui
