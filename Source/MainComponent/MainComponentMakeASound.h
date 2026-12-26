#pragma once

// "Make a sound" (docs/timeline/take-comping.md#make-a-sound): flattens what an audio track plays (or one clip) to a
// file, opens a panel of ways to turn it into a sound where Listen previews each, and Create builds a track below the
// source (a Sampler, or plain audio) as one undo step. A friend of MainComponent, so each function takes the component
// as its first parameter. Message thread only.

#include "MainComponent/MakeASoundSampler.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class MainComponent;

namespace synth::maincomponent {
struct AudioTake;
}

namespace synth::ui {
class MakeASoundPanel;
}

struct MainComponentMakeASound {
    /** What gets flattened: the beats of `track` that play. */
    struct Span {
        enum class Source { Clip, Comp, Track }; // what the panel says the sound is made from

        synth::TrackId track;
        double startBeat = 0.0;
        double endBeat = 0.0;
        Source source = Source::Track;
    };

    /** `track`'s comp when it has one, else every clip on it that is not muted; none when it has nothing. */
    static std::optional<Span> spanOfTrack(MainComponent& mc, synth::TrackId track);
    /** `clip`'s stretch of its track; the whole comp when it is one of a comp's clips. */
    static std::optional<Span> spanOfClip(MainComponent& mc, synth::ClipId clip);

    /** Starts the flatten and opens the panel growing out of `screenArea` (the clip, the header), or closes the one
     *  already up. A press on `trigger` closes it; Escape puts the keyboard on `returnFocus`, else on `trigger`. False,
     *  with a status-bar message, when it cannot start. */
    static bool open(MainComponent& mc, const Span& span, juce::Rectangle<int> screenArea, juce::Component* trigger,
                     juce::Component* returnFocus = nullptr);
    static void close(MainComponent& mc);

    /** Hears `kind` through the Sounds preview: an instrument on three notes, slices in order, a clip as it is. */
    static void listen(MainComponent& mc, synth::makeasound::Kind kind);
    /** Builds the track under the source from the flattened file as ONE undo step and closes the panel; false when it
     *  could not. */
    static bool create(MainComponent& mc, synth::makeasound::Kind kind);
    /** The step itself: a Sampler track holding `wav` as `kind`, right under `span`'s track. */
    static bool buildTrack(MainComponent& mc, const Span& span, const juce::File& wav, synth::makeasound::Kind kind);
    /** Cut into slices' step: a Sampler track under `span`'s with a slice of `wav` per key and a clip replaying them.
     */
    static bool buildSlicesTrack(MainComponent& mc, const Span& span, const juce::File& wav);
    /** New audio clip's step: an audio track under `span`'s with `file` as one clip at the span's start. */
    static bool buildClipTrack(MainComponent& mc, const Span& span, const synth::maincomponent::AudioTake& file);

    // ---- Test seams ----
    static synth::ui::MakeASoundPanel* panelForTest(MainComponent& mc);
    static juce::File flattenedFileForTest(MainComponent& mc);
    static int listenCountForTest(MainComponent& mc);
    /** Test seam: hands the panel to `keep` instead of opening a window (a popover needs a desktop); null restores. */
    static void keepPanelForTest(std::function<void(std::unique_ptr<juce::Component>, juce::Rectangle<int>)> keep);
};
