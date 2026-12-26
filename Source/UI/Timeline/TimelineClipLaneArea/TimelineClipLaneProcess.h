// TimelineClipLaneProcess.h -- Reverse and Normalize as the clip lanes offer them (see docs/timeline/clips.md): the
// two menu items, their rebindable keys, and the waveform that fades from its old shape to the new one.
// A friend of the lane, so it reads the document, selection and shortcuts the way the lane does. The lane never reads
// audio files: the work is handed to the host through onReverse and onNormalize, as Render to audio track is.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineClipLaneArea/WaveformMorph.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

class TimelineClipLaneArea;

class ClipProcess {
public:
    explicit ClipProcess(TimelineClipLaneArea& lane);

    /** Fired by the items, the keys and the palette with the audio clips to act on; the host renders or measures.
     *  Unset means no item is offered and the keys fall through. */
    std::function<void(std::vector<synth::ClipId>)> onReverse;
    std::function<void(std::vector<synth::ClipId>)> onNormalize;

    /** The selected audio clips (not on a frozen track); false, with nothing fired, when there are none. */
    bool reverseSelected();
    bool normalizeSelected();

    /** Reverse and Normalize for the clip menu, on the clicked clip or the selection it belongs to. */
    void addMenuItems(juce::PopupMenu& menu, synth::ClipId clicked);
    bool handleKey(const juce::KeyPress& key);

    /** An audio clip's waveform at its drawn gain, the old shape fading out over it while one morphs. `rect` is where
     *  the clip is drawn, `restingRect` where it rests: a trimmed left edge gliding between them uncovers the audio. */
    void paintWaveform(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect,
                       juce::Rectangle<int> restingRect, juce::Colour onLane);
    /** After a document change: starts the fade of every clip whose waveform changed. */
    void sync();

    float oldAmountForTest(synth::ClipId id) const;
    WaveformMorph& morph() noexcept { return morph_; }

private:
    synth::Clip drawnWindow(const synth::Clip& clip, juce::Rectangle<int> rect, juce::Rectangle<int> restingRect) const;
    std::vector<synth::ClipId> processable(const std::vector<synth::ClipId>& ids) const;
    bool run(bool reverse, const std::vector<synth::ClipId>& ids);

    TimelineClipLaneArea& lane_;
    WaveformMorph morph_;
};

} // namespace synth::ui
