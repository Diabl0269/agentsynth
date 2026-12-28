// TimelineClipLaneFixes.h -- Fix clip as the clip lanes offer it (docs/timeline/clips.md#fix-clip): the clip menu's
// rows, fixing several clips at once, and the tip shown at a clip (a melody that is ready, or none found). A friend of
// the lane, so it reads the document and selection the way the lane does. The maths is Timeline/ClipFixes.h; the lit
// buttons of one open clip are the piano roll's own (PianoRollFixes.h).
#pragma once

#include "Timeline/ClipFixes.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueBubble.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth::ui {

class TimelineClipLaneArea;

class ClipFixMenu final : private juce::Timer {
public:
    explicit ClipFixMenu(TimelineClipLaneArea& lane);
    ~ClipFixMenu() override;

    /** Fix clip on one clip: the host opens its editor with the lights on. */
    std::function<void(synth::ClipId)> onFixClip;
    /** What fixing several clips did, in a sentence. */
    std::function<void(const juce::String&)> onMessage;
    /** Whether a clip's notes are drum hits, which have no pitch or timing to fix; unset means none are. */
    std::function<bool(synth::ClipId)> isDrumClip;

    /** Fix clip, or the Fix N clips submenu when `clicked` is one of several selected. */
    void addFixItem(juce::PopupMenu& menu, synth::ClipId clicked);
    void addOriginalItem(juce::PopupMenu& menu, synth::ClipId clicked);

    /** Uses `fixes` on every clip that can take them, each in its own key, as one undo step, and says what it did.
     *  Linked clips count each and change once. */
    void fixClips(const std::vector<synth::ClipId>& ids, const synth::clipfix::Fixes& fixes);
    bool backToOriginal(synth::ClipId id);

    /** A tip at the clip, gone after a few seconds; false when the clip is not in view. */
    bool sayAt(synth::ClipId id, const juce::String& text);
    /** A converted clip nobody has opened yet: its editor opens with the lights on when it does. */
    void setWaiting(synth::ClipId id, bool functionsOnly);
    /** Takes the wait of `id` away, when there is one: whether only Functions may light. */
    std::optional<bool> takeWaiting(synth::ClipId id);

    /** Last in the lane's paint: the tip sits on the clip as it is drawn now. */
    void paint(juce::Graphics& g);
    juce::String tipText() const { return tip_.isShown() ? tip_.getText() : juce::String(); }

private:
    struct Waiting {
        synth::ClipId clip;
        bool functionsOnly = false;
    };
    bool canFix(const synth::Clip& clip) const;
    synth::clipfix::Context contextFor(const synth::Clip& clip) const;
    std::optional<juce::Point<float>> anchorOf(synth::ClipId id) const;
    void record(const std::function<void()>& mutate);
    void timerCallback() override; // one shot: the tip fades

    TimelineClipLaneArea& lane_;
    PointValueBubble tip_;
    synth::ClipId tipClip_;
    std::vector<Waiting> waiting_;
};

} // namespace synth::ui
