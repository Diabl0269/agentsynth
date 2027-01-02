// TimelineClipLaneProcess.h -- Reverse, Normalize and Pitch as the clip lanes offer them (see docs/timeline/clips.md):
// the two menu items, their rebindable keys, and the waveform that fades from its old shape to the new one. A friend of
// the lane, so it reads the document, selection and shortcuts the way the lane does. The lane never reads audio files:
// the work is handed to the host through onReverse and onNormalize, as Render to audio track is.
#pragma once

#include "Timeline/PeaksFile.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineClipLaneArea/WaveformMorph.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth::ui {

class TimelineClipLaneArea;
struct WaveformInk;
struct WaveformTime;

// Reverse's and Normalize's rebindable keys, shared with the audio clip editor's selected part.
namespace clipprocess {
inline constexpr const char* kReverseActionId = "timelineClipReverse";
inline constexpr const char* kNormalizeActionId = "timelineClipNormalize";
inline constexpr const char* kNormalizeToActionId = "timelineClipNormalizeTo"; // no default key
inline const juce::KeyPress kReverseFallback('r', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier,
                                             0);
inline const juce::KeyPress kNormalizeFallback('n', juce::ModifierKeys::shiftModifier | juce::ModifierKeys::altModifier,
                                               0);
inline constexpr const char* kPitchUpActionId = "timelineClipPitchUp";
inline constexpr const char* kPitchDownActionId = "timelineClipPitchDown";
inline const juce::KeyPress kPitchUpFallback(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0);
inline const juce::KeyPress kPitchDownFallback(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0);
} // namespace clipprocess

class ClipProcess {
public:
    explicit ClipProcess(TimelineClipLaneArea& lane);

    /** Fired by the items, the keys and the palette with the audio clips to act on; the host renders or measures.
     *  Unset means no item is offered and the keys fall through. */
    std::function<void(std::vector<synth::ClipId>)> onReverse;
    std::function<void(std::vector<synth::ClipId>)> onNormalize;

    /** The same two on parts of clips, for the audio clip editor. `parts` are the clips as cut to the part; `cut` makes
     *  the cuts and returns those pieces in the same order. The host calls it inside its one undo step, or not at all
     *  when it refuses. */
    using PartHandler = std::function<void(const std::vector<synth::Clip>& parts,
                                           const std::function<std::vector<synth::ClipId>()>& cut)>;
    PartHandler onReversePart;
    PartHandler onNormalizePart;

    /** The level Normalize goes to, and where a new one is remembered; the host keeps it with the app settings. */
    std::function<double()> normalizeLevel;
    std::function<void(double)> setNormalizeLevel;
    /** Shows the "Normalize to..." panel at `screenArea` with `levelDb` in its field. A level typed there goes to
     *  `apply` and the keys go back to `surface`. The timeline panel sets it; unset means no panel. */
    std::function<void(double levelDb, juce::Rectangle<int> screenArea, juce::Component& surface,
                       std::function<void(double)> apply)>
        showNormalizePanel;

    /** "Normalize to...": the level panel pointing at `screenArea`. A level typed there is remembered, `apply` runs and
     *  the keys go back to `surface`. */
    void openNormalizeTo(juce::Rectangle<int> screenArea, juce::Component& surface, std::function<void()> apply);
    /** The same for the selected audio clips; false, with nothing opened, when there are none. */
    bool openNormalizeToSelected();

    /** Where the audio of `assetRef` crosses zero nearest `seconds` into it, within 10 ms and inside [from, to];
     *  empty when it does not, or the audio cannot be read. Reads a cached block, never the whole file. */
    std::optional<double> zeroCrossingNear(const juce::String& assetRef, double seconds, double fromSeconds,
                                           double toSeconds);

    /** Forgets the sample rate read for the last asset: the files or their resolver changed. */
    void forgetSampleRate() noexcept {
        rateRef_ = {};
        rate_ = 0.0;
    }

    /** The selected audio clips (not on a frozen track); false, with nothing fired, when there are none. */
    bool reverseSelected();
    bool normalizeSelected();

    /** Pitch up or down by `deltaSemitones` on every selected audio clip (each keeps its own offset from the others),
     *  or back to 0 with `resetPitchSelected`; one undo step. False, with nothing changed, when no clip can take it. */
    bool nudgePitchSelected(double deltaSemitones);
    bool resetPitchSelected();
    /** The same on named clips (the menu's and the editor's own). */
    bool nudgePitch(const std::vector<synth::ClipId>& ids, double deltaSemitones);
    bool setPitch(const std::vector<synth::ClipId>& ids, double semitones);

    /** The "+3 st" tag of a shifted audio clip drawn in `rect`; it fades in, out and between values with the waveform
     *  morph. */
    void paintPitchTag(juce::Graphics& g, const synth::Clip& clip, juce::Rectangle<int> rect);

    /** Reverse and Normalize for the clip menu, on the clicked clip or the selection it belongs to. */
    void addMenuItems(juce::PopupMenu& menu, synth::ClipId clicked);
    bool handleKey(const juce::KeyPress& key);

    /** An audio clip's waveform at its drawn gain, the old shape fading out over it while one morphs. `rect` is where
     *  the clip is drawn, `restingRect` where it rests: a trimmed left edge gliding between them uncovers the audio. */
    void paintWaveform(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track, juce::Rectangle<int> rect,
                       juce::Rectangle<int> restingRect, juce::Colour onLane);
    /** The clip's outline as it was drawn, for the mark that recolours it. */
    struct Outline {
        juce::Rectangle<float> body;
        float corner = 0.0f, lineWidth = 1.0f;
    };
    /** Its outline's top and bottom in red where it plays above full scale, crossing over with the waveform. Painted
     *  after the fades, so their shade does not dim it. */
    void paintLoudEdge(juce::Graphics& g, const synth::Clip& clip, const synth::Track& track, juce::Rectangle<int> rect,
                       juce::Rectangle<int> restingRect, juce::Colour onLane, const Outline& outline);
    /** The same for one picture of a clip as it plays (ClipFadeGainHandles::asPlayed). */
    void paintLoudEdgeOf(juce::Graphics& g, const synth::Clip& look, juce::Rectangle<int> rect, juce::Colour onLane,
                         const Outline& outline, double playRate = 1.0, float alpha = 1.0f);
    /** What a clip, drawn as `rect`, plays above full scale, drawn again over its wave in the over-level tint. */
    void paintOverLevelTint(juce::Graphics& g, const synth::Clip& look, juce::Rectangle<int> rect, juce::Colour onLane,
                            const synth::PeaksFile::Data& data, const WaveformTime& time, double sampleRate,
                            const WaveformInk& ink);
    /** Where along `clip` each part of its file is drawn; `sampleRate` becomes the transport's when it has one. */
    WaveformTime waveformTime(const synth::Clip& clip, double playRate, double& sampleRate) const;
    /** After a document change: starts the fade of every clip whose waveform changed. */
    void sync();

    float oldAmountForTest(synth::ClipId id) const;
    WaveformMorph& morph() noexcept { return morph_; }

private:
    /** `playRate` comes out as file seconds per second of song, not 1 while a stretch is previewed. */
    synth::Clip drawnWindow(const synth::Clip& clip, juce::Rectangle<int> rect, juce::Rectangle<int> restingRect,
                            double& playRate) const;
    /** The look `drawn` is fading out of, or none; its rate goes to `oldRate`. */
    std::optional<synth::Clip> lookFadingOut(const synth::Clip& drawn, double playRate, double& oldRate) const;
    /** The peaks of the pixel columns [first, first + count) of a clip `width` wide. */
    std::vector<std::pair<float, float>> peakColumns(const synth::Clip& look, const synth::PeaksFile::Data& data,
                                                     const WaveformTime& time, double sampleRate, int width, int first,
                                                     int count) const;
    std::vector<synth::ClipId> processable(const std::vector<synth::ClipId>& ids) const;
    bool run(bool reverse, const std::vector<synth::ClipId>& ids);
    bool openNormalizeToFor(const std::vector<synth::ClipId>& ids);
    bool applyPitch(const std::vector<synth::ClipId>& ids, double value, bool absolute);
    void addPitchMenuItems(juce::PopupMenu& menu, const std::vector<synth::ClipId>& ids);

    TimelineClipLaneArea& lane_;
    WaveformMorph morph_;
    juce::String rateRef_; // the asset whose sample rate was last asked for: asking reads its header
    double rate_ = 0.0;
};

} // namespace synth::ui
