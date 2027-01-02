// WaveformMorph.h -- an audio clip whose waveform changes under it (Reverse, Normalize, Relink, and the undo or redo of
// any of them) shows the old waveform fading into the new one in place, never a pop. The lane records what each audio
// clip was last DRAWN from (a gain drag's preview included, so committing a drag changes nothing visible), and when a
// document refresh finds a clip now rests on other audio or at another gain, the old picture fades out over the new
// (FadeAmount: 110 ms, 80 ms under Reduce Motion, none with Animations Off). A gain the undo glide is already easing
// needs no fade: the drawn height moves by itself, and a cross-fade over it would thin the wave. Message thread only.
#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include <cmath>
#include <functional>
#include <map>
#include <set>

namespace synth::ui {

class WaveformMorph {
public:
    explicit WaveformMorph(juce::Component& owner)
        : fade_(owner) {
        fade_.onSettled = [this] { from_.clear(); };
    }

    /** What a clip's waveform was drawn from: its audio, where in it, and the gain the picture was scaled by. */
    struct Look {
        juce::String assetRef;
        double sourceStartSeconds = 0.0;
        double gainDb = 0.0;
        double startBeat = 0.0;      // not part of the look: it tells a trim or a move from other audio
        double pitchSemitones = 0.0; // the clip's pitch tag
        double playRate = 1.0;       // above or below 1 while a stretch was previewed; not part of the look
        bool operator==(const Look& o) const noexcept {
            return assetRef == o.assetRef && sourceStartSeconds == o.sourceStartSeconds &&
                   std::abs(gainDb - o.gainDb) < 1e-9 && pitchSemitones == o.pitchSemitones;
        }
    };

    /** The paint of `clip` drew its waveform at `gainDb` (the drawn gain, which a drag's preview overrides). */
    void notePainted(const synth::Clip& clip, double gainDb, double playRate = 1.0) {
        drawn_[clip.id.value] = {clip.assetRef,  clip.sourceStartSeconds, gainDb,
                                 clip.startBeat, clip.pitchSemitones,     playRate};
    }

    /** After a document change: every audio clip that rests on another look than the one last drawn starts a fade from
     *  that look. A clip never drawn (off screen, new) simply appears. `gainEases` says a clip's drawn gain is on its
     *  way to the stored one by itself. */
    void sync(
        const synth::TimelineDoc& doc,
        const std::function<bool(const synth::Clip&)>& gainEases = [](const synth::Clip&) { return false; }) {
        bool started = false;
        for (const auto& row : everyClipRowOf(doc))
            for (const auto& clip : *row.clips) {
                const auto seen = drawn_.find(clip.id.value);
                if (clip.assetRef.isEmpty() || seen == drawn_.end() || seen->second.assetRef.isEmpty())
                    continue;
                if (gainEases(clip))
                    seen->second.gainDb = clip.gainDb;
                const auto& was = seen->second;
                const bool startMoved = std::abs(was.startBeat - clip.startBeat) > 1e-9;
                if (startMoved && was.sourceStartSeconds != clip.sourceStartSeconds)
                    trimmed_.insert(clip.id.value);
                else if (startMoved)
                    trimmed_.erase(clip.id.value);
                // A start that moved on the same audio is a move or a trim: the picture is not replaced.
                if (startMoved && was.assetRef == clip.assetRef && std::abs(was.gainDb - clip.gainDb) < 1e-9 &&
                    was.pitchSemitones == clip.pitchSemitones)
                    continue;
                if (was == Look{clip.assetRef, clip.sourceStartSeconds, clip.gainDb, 0.0, clip.pitchSemitones})
                    continue;
                from_[clip.id.value] = seen->second;
                started = true;
            }
        if (!started)
            return;
        fade_.snapTo(true);
        fade_.setShown(false);
        if (!fade_.isFading())
            from_.clear(); // landed at once: Animations Off, or no one is looking
    }

    /** True when the last change to `id`'s start also moved where it reads from: its left edge was trimmed (or that
     *  trim undone), so the audio stays put while the edge glides. */
    bool isTrimmed(synth::ClipId id) const { return trimmed_.count(id.value) > 0; }

    /** The look to fade out of for `id`, or null when it is not morphing. */
    const Look* from(synth::ClipId id) const {
        const auto found = from_.find(id.value);
        return found != from_.end() ? &found->second : nullptr;
    }
    /** How visible the old picture is now: 1 at the start of the fade, 0 when it is done. */
    float oldAmount() const noexcept { return fade_.value(); }
    bool isMorphing() const noexcept { return !from_.empty(); }
    /** The call frames come through (the owner repaints from it). */
    FadeAmount& fade() noexcept { return fade_; }

private:
    FadeAmount fade_;
    std::map<std::int64_t, Look> drawn_;
    std::map<std::int64_t, Look> from_;
    std::set<std::int64_t> trimmed_;
};

} // namespace synth::ui
