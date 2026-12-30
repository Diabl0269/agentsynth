#pragma once

// SoundPreview: hearing a change to the open clip before it is made, while one of the piano roll's panels is open
// (Groove, Quantise amount). The change is heard from the published timeline only; the document never has it
// (docs/architecture/timeline.md#trying-an-edit-out). With the song stopped it also runs the clip's loop.
// Message thread only.

#include <functional>
#include <juce_events/juce_events.h>
#include <memory>

namespace synth {
class TimelineDoc;
}

namespace synth::ui {

struct ClipLoopHooks;
class ClipLoopPreview;

class SoundPreview final : private juce::Timer {
public:
    using Edit = std::function<void(synth::TimelineDoc&)>;
    /** The least time between two changes heard while a slider is dragged. */
    static constexpr int kThrottleMs = 60;

    /** `hooks` and `loop` must outlive this. */
    SoundPreview(ClipLoopHooks& hooks, ClipLoopPreview& loop, std::function<bool()> isSongPlaying);
    /** Lets the change go without publishing: the owner is being torn down. */
    ~SoundPreview() override;

    /** A panel opened with this change to offer. Ends the one before. */
    void begin(Edit edit, bool on);
    /** The change offered now; heard at once, or a moment later while they come fast. */
    void change(Edit edit);
    /** Off plays the clip as it is at once. */
    void setOn(bool on);
    /** The panel is done: the clip as it is, and the loop stops if this started it. Safe to repeat. */
    void end();

    bool isOpen() const noexcept { return open_; }
    /** Whether a change is what the engine plays now. */
    bool isHeard() const noexcept { return heard_ != nullptr; }

private:
    void play();
    void letGo();
    void startLoop();
    void stopLoop();
    void timerCallback() override;

    ClipLoopHooks& hooks_;
    ClipLoopPreview& loop_;
    std::function<bool()> isSongPlaying_;
    Edit edit_;
    std::shared_ptr<const Edit> heard_; // the engine holds it weakly: gone here, gone there
    bool open_ = false;
    bool on_ = false;
    bool waiting_ = false; // edit_ is newer than what is heard
    bool startedLoop_ = false;
};

} // namespace synth::ui
