#pragma once

// "Render to audio track" (docs/timeline/render-to-audio.md): renders a range, or the selected clips' spans, of MIDI
// and Audio tracks that reach a mixer channel to new Audio tracks. A friend of MainComponent, so each function takes
// the component as its first parameter. Message thread only.

#include "UI/Timeline/RenderSpan.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <vector>

namespace synth::maincomponent {
struct AudioTake;
}

namespace synth {
struct StemResult;
class TimelineDoc;
} // namespace synth

class MainComponent;

struct MainComponentRenderToAudio {
    /** Says why an action was refused: a warning toast over the timeline (the status bar is easy to miss). Every
     *  refusal of a freeze, an unfreeze, a render or an edit of a frozen track goes through here; success lines stay
     *  on the status bar. */
    static void refuse(MainComponent& mc, const juce::String& message);

    /** The tracks among `tracks` this can render: MIDI or Audio tracks whose sound reaches a mixer channel. */
    static std::vector<synth::TrackId> renderableTracks(MainComponent& mc, const std::vector<synth::TrackId>& tracks);

    /** Starts the render of `spans` and returns true, or refuses with a warning toast and returns false (a take
     *  or an export is running, or no span has a mixer channel). The tracks are added when the render completes, so
     *  callers watch isExportAvailable() for the end. */
    static bool request(MainComponent& mc, const std::vector<synth::ui::RenderSpan>& spans, bool freeze = false);

    // ---- Flatten (docs/timeline/take-comping.md#make-a-sound): the same render as a freeze, kept as a loose file ----
    /** Called once when a flatten ends: whether it worked and, if so, the file in the project. Message thread. */
    using FlattenDone = std::function<void(bool ok, const synth::maincomponent::AudioTake& file)>;
    /** Why `track` cannot be flattened right now, or an empty string: a plain sentence for the toast. */
    static juce::String flattenProblem(MainComponent& mc, synth::TrackId track);
    /** Renders what `track` plays over [startBeat, endBeat) before its fader (comp crossfades, gains, fades and its
     *  chain), with no tail and no progress window, into one file placed like a take. Nothing else in the project
     *  changes. False (with a warning toast) when it cannot start; `done` then never runs. */
    static bool flatten(MainComponent& mc, synth::TrackId track, double startBeat, double endBeat, FlattenDone done);

    // ---- Freeze (docs/timeline/freeze.md): the same render, taken before the channel strip and kept on the track ----
    /** Why `track` cannot freeze right now, or an empty string when it can: a plain sentence for the toast. */
    static juce::String freezeProblem(MainComponent& mc, synth::TrackId track);
    /** Starts rendering `track`'s whole span for a freeze, or refuses with `freezeProblem` in a warning toast. */
    static bool freezeTrack(MainComponent& mc, synth::TrackId track);
    /** Unfreezes `track` as one undo step; the rendered file stays in the project. False when it was not frozen. */
    static bool unfreezeTrack(MainComponent& mc, synth::TrackId track);

    /** A scratch folder no other process or render shares, created before it is returned. The Linux CI runs test
     *  shards in parallel against one temp directory, and a name that was only checked as free let two renders pick the
     *  same folder, so one deleted the other's half-written file. */
    static juce::File makeScratchFolder();

    // ---- The steps of a render, members only so they share the friendship ----
    struct Item;
    struct Plan;
    using Safe = juce::Component::SafePointer<MainComponent>;
    using Window = juce::Component::SafePointer<juce::DialogWindow>;
    static bool startRender(MainComponent& mc, const std::vector<synth::ui::RenderSpan>& spans, bool freeze,
                            FlattenDone flatten);
    static std::vector<Item> resolveItems(MainComponent& mc, const std::vector<synth::ui::RenderSpan>& spans,
                                          bool allowChannelless = false);
    static bool placeRenderedFiles(MainComponent& mc, Plan& plan, const synth::StemResult& result);
    static int addRenderedTracks(MainComponent& mc, const Plan& plan);
    static bool addRenderedTrack(MainComponent& mc, const Item& item);
    static bool canTakeDrop(const synth::TimelineDoc& doc, synth::TrackId track);
    static bool addRenderedClip(synth::TimelineDoc& doc, const Item& item, synth::TrackId track, double startBeat);
    static void commitRender(Safe safe, std::shared_ptr<Plan> plan);
    static void commitFreeze(Safe safe, std::shared_ptr<Plan> plan);
    static void finishRender(Safe safe, Window window, std::shared_ptr<Plan> plan, const synth::StemResult& result);
    static Window openProgressWindow(MainComponent& mc, const juce::String& title);

    /** Test seam: false skips the modal progress window, which a display-less runner cannot open. */
    static void setProgressDialogEnabledForTest(bool enabled);
    /** Test seam: what the progress window's Cancel button does. */
    static void cancelForTest(MainComponent& mc);
    static bool isIdleForTest(const MainComponent& mc);
};
