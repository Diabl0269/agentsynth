#pragma once

#include "Timeline/MidiTakeLog.h"
#include "UI/Layout/FadeOutPicture.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::ui {

class TimelineClipLaneArea;
class PianoRollComponent;

/**
 * @brief The notes a MIDI take has captured so far, drawn over the clip lane (and the open piano roll) while it
 * records.
 *
 * Message thread only. A child of the lane that never takes the mouse. The owner installs a feed that drains the
 * recorder and returns its live clips; refresh() runs on every playhead display frame and repaints only what changed.
 */
class LiveMidiTakeLayer : public juce::Component {
public:
    using Feed = std::function<std::vector<synth::TakeClip>()>;

    explicit LiveMidiTakeLayer(TimelineClipLaneArea& lane);
    ~LiveMidiTakeLayer() override;

    void setFeed(Feed feed) { feed_ = std::move(feed); }
    // The roll the take is also drawn on when its clip's track is one the take records into; null detaches.
    void attachPianoRoll(PianoRollComponent* roll);

    // Pulls the feed (when installed) and shows what it returns.
    void refresh();
    // Shows `takes` (absolute beats, one clip per target), repainting the changed areas only.
    void show(std::vector<synth::TakeClip> takes);
    // Every preview note goes at once.
    void clear() { show({}); }
    // The take stops: pictures the lane with the preview on it, runs `commit` (which adds the clips), clears the
    // preview and fades the picture out over the landed clips, so the take turns into them and nothing pops.
    void land(const std::function<void()>& commit);
    bool isLandingForTest() const { return landing_.isPlaying(); }

    const std::vector<synth::TakeClip>& getTakes() const noexcept { return takes_; }
    int getRepaintCountForTest() const noexcept { return repaints_; }
    int getRollNoteCountForTest() const noexcept;
    juce::Rectangle<int> getLastDirtyForTest() const noexcept { return lastDirty_; }

    void paint(juce::Graphics& g) override;

protected:
    // Every repaint this layer asks for goes through here, so a test can count them and read the area.
    virtual void requestRepaint(juce::Rectangle<int> area);

private:
    struct Shape {
        juce::Rectangle<int> body;
        std::vector<juce::Rectangle<int>> notes;
        std::vector<float> lineY; // each note line's y, exactly as a committed clip draws it
    };
    std::vector<Shape> shapesFor(const std::vector<synth::TakeClip>& takes) const;
    void paintTake(juce::Graphics& g, const synth::TakeClip& take, const Shape& shape) const;
    void followLaneBounds();

    TimelineClipLaneArea& lane_;
    Feed feed_;
    std::vector<synth::TakeClip> takes_;
    std::vector<Shape> shapes_;
    int repaints_ = 0;
    juce::Rectangle<int> lastDirty_;
    class RollLayer;
    std::unique_ptr<RollLayer> roll_;
    std::unique_ptr<juce::Component> stateProbe_;
    FadeOutPicture landing_; // the lane as it was when the take stopped, fading out over the clips
};

} // namespace synth::ui
