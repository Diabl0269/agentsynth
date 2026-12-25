#pragma once

#include "UI/Timeline/RenderSpan.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class FadeAmount;
class TimelineClipLaneArea;
class TimelineRowLayout;

/** A clip drag of MIDI onto an audio track: what the release will do there, the preview of it, and doing it. */
class ClipRenderDrop {
public:
    /** Off: an ordinary move. Render: releasing renders here. Blocked: over an audio row, but nothing can render. */
    enum class State { Off, Render, Blocked };

    explicit ClipRenderDrop(TimelineClipLaneArea& owner);
    ~ClipRenderDrop();

    /** A move drag started on the owner's dragged clips. */
    void press();
    /** The drag is at `pointer`, the owner's coordinates, `deltaBeats` being its snapped travel. */
    void update(juce::Point<int> pointer, double deltaBeats);
    /** The drag ended or was abandoned: a ghost still showing fades where it was, unless a render is on its way to it.
     */
    void end();

    State state() const noexcept { return state_; }
    /** True while the release is this class's: the dragged clips then stay where they are. */
    bool active() const noexcept { return state_ != State::Off; }
    /** The line beside the pointer while Blocked, else nullptr. */
    const char* hint() const noexcept;
    /** Where the rendered clip will land; empty before the drag first renders. */
    juce::Rectangle<int> ghostRect(const TimelineRowLayout& layout) const;
    void paint(juce::Graphics& g, const TimelineRowLayout& layout) const;
    /** The release: asks the host to render when Render, does nothing when Blocked. False when Off. */
    bool release();
    /** True from a release that asked for a render until the host is done with it: the ghost stays up meanwhile. */
    bool isPending() const noexcept { return pending_ != 0; }

private:
    /** What is being dragged: only one MIDI track's clips can render to one place. */
    enum class Source { None, ManyTracks, Unchecked, NoChannel, Ready };

    double dropStartBeat() const noexcept;
    void setState(State state, int targetRow);
    /** A token the host holds while it renders; the last copy going away fades the ghost. */
    std::shared_ptr<void> holdGhost();

    TimelineClipLaneArea& owner_;
    std::unique_ptr<FadeAmount> fade_;
    Source source_ = Source::None;
    State state_ = State::Off;
    RenderSpan span_;
    int targetRow_ = -1;
    double deltaBeats_ = 0.0;
    int lastRender_ = 0;
    int pending_ = 0; // the render the ghost is waiting for, 0 if none
};

} // namespace synth::ui
