#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

// Eases a cut, glue, erase, mute, reverse or normalize, and its undo: the picture of the pieces as they were
// cross-fades into the new ones, with the time and curve of the lanes' cover over a split clip (Reduce Motion keeps
// this plain fade, shorter; Animations Off lands at once). Remembers the track as last shown, to draw that picture
// from. Message thread only.
class AudioClipEditorCutFade {
public:
    explicit AudioClipEditorCutFade(juce::Component& owner);
    ~AudioClipEditorCutFade();

    /** True when the pieces `ids` of `track` are not the ones remembered, in number, place, mute, audio or gain. */
    bool differs(const synth::Track& track, const std::vector<synth::ClipId>& ids) const;
    void remember(const synth::Track& track, const std::vector<synth::ClipId>& ids);
    const synth::Track& rememberedTrack() const noexcept { return track_; }
    const std::vector<synth::ClipId>& rememberedPieces() const noexcept { return ids_; }
    /** The piece last painted as the current one, so the old picture starts from exactly what was on screen. */
    void notePaintedCurrent(synth::ClipId id) noexcept { paintedCurrent_ = id; }
    synth::ClipId paintedCurrent() const noexcept { return paintedCurrent_; }
    /** The gain `id` was last painted at, a drag's preview included, so committing that drag fades nothing. */
    void notePaintedGain(synth::ClipId id, double gainDb) noexcept;

    void start(juce::Image before); // `before` covers the whole owner
    void stop();
    void paint(juce::Graphics& g);
    bool isRunning() const { return driver_.isRunning(); }
    float alpha() const noexcept { return alpha_; }
    void stepForTest(double ms) { driver_.stepForTest(ms); }
    void completeForTest() { driver_.completeForTest(); }

private:
    juce::Component& owner_;
    synth::Track track_;
    std::vector<synth::ClipId> ids_;
    synth::ClipId paintedCurrent_;
    juce::Image before_;
    float alpha_ = 0.0f;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
};

} // namespace synth::ui
