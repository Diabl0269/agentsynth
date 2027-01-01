#include "TestMode/TestModeStateSource.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "Timeline/ClipPitch.h"
#include "Timeline/TakeComp.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Timeline/SectionLimitHint.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRenderDrop.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneFixes.h"
#include "UI/Timeline/TimelineClipLaneArea/WaveformSampleCache.h"

namespace synth::ui {

namespace {

// A child of the lane that only answers test-mode getState, so the lane's own header stays out of
// TestModeStateSource.h.
class ClipPitchesProbe
    : public juce::Component
    , public synth::testmode::StateSource {
public:
    explicit ClipPitchesProbe(std::function<void(juce::DynamicObject&)> fill)
        : fill_(std::move(fill)) {
        setComponentID("timelineClipPitches");
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void addTestModeState(juce::DynamicObject& into) const override { fill_(into); }

private:
    std::function<void(juce::DynamicObject&)> fill_;
};

// "ref@offset*ratio" of a stretched clip's origin, "-" when it has none.
juce::String originText(const synth::Clip& clip) {
    if (!clip.stretchOrigin)
        return "-";
    return clip.stretchOrigin->assetRef + "@" + juce::String(clip.stretchOrigin->offsetSeconds, 3) + "*" +
           juce::String(clip.stretchOrigin->ratio, 3);
}

const char* waveformSourceName(WaveformSource source) {
    switch (source) {
    case WaveformSource::Peaks:
        return "peaks";
    case WaveformSource::SampleColumns:
        return "samples";
    case WaveformSource::SampleLine:
        return "line";
    case WaveformSource::None:
        break;
    }
    return "none";
}

// "Take 1:0.0-2.0,4.0-8.0;Take 2:": the lit stretches of every take lane, in song beats.
juce::String litTakesText(const synth::TimelineDoc& doc, const synth::TakeTime& time) {
    juce::StringArray lanes;
    for (const auto& track : doc.getTracks())
        for (const auto& lane : track.takeLanes) {
            juce::StringArray lit;
            for (const auto& clip : lane.clips)
                for (const auto& span : synth::litSpansOf(track, lane, clip, time))
                    lit.add(juce::String(span.startBeat, 1) + "-" + juce::String(span.endBeat, 1));
            lanes.add(lane.name + ":" + lit.joinIntoString(","));
        }
    return lanes.joinIntoString(";");
}

} // namespace

// `litTakes`: litTakesText.
// `clipAudio`, "Clip 1:Audio/a.wav,0.000,4.000,Audio/orig.wav@0.000*1.500;...": every audio clip's asset, source start
// in seconds, length in beats and stretch origin ("-" when none), so a scenario can tell which file a clip plays.
// `clipWaveform`, "Clip 1:columns;Clip 2:summary": what each audio clip's waveform is drawn as (none, summary,
// columns). `waveformSource`: what the last waveform paint drew from (peaks, samples, line, none). `sizingReadout`: the
// pill an edge drag draws on the clip ("200%" while stretching), empty when none. `clipLengths`, "Clip 1:4.000;Clip
// 2:2.500": every clip's length in beats, so a scenario can see whether a drag committed. `clipPitches`, "Clip
// 1:60,64;Clip 2:61": every clip's note pitches in track order. Pitches rather than a count, because a scenario
// checking Fit to key needs to see that notes moved, and which way. `clipDrawn`, "Clip 1:80,10,160,50;...": every
// clip's rectangle as drawn right now (x,y,width,height; it trails the clip's place while a snapped drag step or a
// restore glides), and `clipGliding`: whether a clip glide runs. `selectedClips`, "Clip 1;Clip 2": the selected clips
// by name in track order, `keyboardClip`: the name of the keyboard-mode clip, empty when none, and `clipTip`: the tip
// shown at a clip. `copyDrag`: a held clip drag is a copy now, `limitHint` the section-limit text beside the pointer
// (empty when hidden), and `copyGhostFade` how far the copy ghosts are faded in (0 to 1), so a scenario can see Option
// flip a held drag. `renderDrop`: "render" while a release would render onto the audio row, "blocked" when it cannot.
void TimelineClipLaneArea::addTestModeProbe() {
    testModeProbe_ = std::make_unique<ClipPitchesProbe>([this](juce::DynamicObject& into) {
        juce::StringArray clips;
        juce::StringArray lengths;
        juce::StringArray audio;
        juce::StringArray shapes;
        juce::StringArray drawn;
        if (doc_ != nullptr)
            for (const auto& row : everyClipRowOf(*doc_))
                for (const auto& clip : *row.clips) {
                    juce::StringArray pitches;
                    for (const auto& note : clip.notes)
                        pitches.add(juce::String(note.pitch));
                    lengths.add(clip.name + ":" + juce::String(clip.lengthBeats, 3));
                    const auto rect = getDrawnClipRectForTest(clip.id);
                    drawn.add(clip.name + ":" + juce::String(rect.getX()) + "," + juce::String(rect.getY()) + "," +
                              juce::String(rect.getWidth()) + "," + juce::String(rect.getHeight()));
                    clips.add(clip.name + ":" + pitches.joinIntoString(","));
                    if (clip.assetRef.isNotEmpty()) {
                        shapes.add(clip.name + ":" + getWaveformShapeForTest(clip.id));
                        audio.add(clip.name + ":" + clip.assetRef + "," + juce::String(clip.sourceStartSeconds, 3) +
                                  "," + juce::String(clip.lengthBeats, 3) + "," + originText(clip) +
                                  (clip.sourceBpm > 0.0 ? ",bpm=" + juce::String(clip.sourceBpm, 2) : juce::String()));
                    }
                }
        // `clipLabels`: the text each audio clip draws (a comp clip of a soloed take reads "Take 2 (solo)");
        // `clipPlayed`: what each audio track plays, as the snapshot builds it: `name:assetRef,startBeat,lengthBeats`.
        juce::StringArray labels;
        juce::StringArray played;
        if (doc_ != nullptr)
            for (const auto& track : doc_->getTracks()) {
                for (const auto& clip : track.clips)
                    if (clip.assetRef.isNotEmpty())
                        labels.add(synth::clipLabelOf(track, clip));
                if (track.kind == synth::TrackKind::Audio)
                    for (const auto& clip : synth::clipsAsPlayed(track))
                        played.add(track.name + ":" + clip.assetRef + "," + juce::String(clip.startBeat, 3) + "," +
                                   juce::String(clip.lengthBeats, 3));
            }
        into.setProperty("clipLabels", labels.joinIntoString(";"));
        into.setProperty("clipPlayed", played.joinIntoString(";"));
        into.setProperty("litTakes", doc_ != nullptr ? litTakesText(*doc_, {secondsPerBeat(), songTempo().map}) : "");
        // `clipStarts`, "Beat:0.000;Beat:4.000": where every clip starts, in beats; `mutedClips`: the muted ones by
        // name.
        juce::StringArray starts;
        juce::StringArray muted;
        if (doc_ != nullptr)
            for (const auto& row : everyClipRowOf(*doc_))
                for (const auto& clip : *row.clips) {
                    starts.add(clip.name + ":" + juce::String(clip.startBeat, 3));
                    if (clip.muted)
                        muted.add(clip.name);
                }
        into.setProperty("clipStarts", starts.joinIntoString(";"));
        into.setProperty("mutedClips", muted.joinIntoString(";"));
        into.setProperty("clipPitches", clips.joinIntoString(";"));
        into.setProperty("clipLengths", lengths.joinIntoString(";"));
        into.setProperty("clipDrawn", drawn.joinIntoString(";"));
        into.setProperty("clipGliding", clipGlide_->isAnimating());
        into.setProperty("clipAudio", audio.joinIntoString(";"));
        into.setProperty("clipWaveform", shapes.joinIntoString(";"));
        into.setProperty("waveformSource", waveformSourceName(lastWaveformSource_));
        into.setProperty("sizingReadout", sizingReadout());
        into.setProperty("limitHint", limitHint_->getShownText());
        into.setProperty("copyDrag", copyDrag_);
        const auto drop = renderDrop_->state();
        into.setProperty("renderDrop", drop == ClipRenderDrop::State::Render    ? "render"
                                       : drop == ClipRenderDrop::State::Blocked ? "blocked"
                                                                                : "");
        into.setProperty("copyGhostFade", static_cast<double>(getCopyGhostFadeForTest()));
        // `clipMix`, "Clip 1:fadeIn=1.000,fadeOut=0.000,gainDb=-3.0": every audio clip's stored fades (beats) and gain,
        // with ",fadeInCurve=0.40" / ",fadeOutCurve=..." only when a fade is bent;
        // `handleReadout`: the value a held fade or gain handle shows, empty when none.
        juce::StringArray mix;
        // `clipEdgeRamps`, "Clip 1:in=0,out=1": which edges play the automatic ramp (AudioClipEdgeDeclick.h).
        juce::StringArray edges;
        if (doc_ != nullptr)
            for (const auto& row : everyClipRowOf(*doc_))
                for (const auto& clip : *row.clips)
                    if (clip.assetRef.isNotEmpty()) {
                        const auto ramps = const_cast<TimelineClipLaneArea*>(this)->clipEdgeRamps(*row.track, clip);
                        edges.add(clip.name + ":in=" + (ramps.inBeats > 0.0 ? "1" : "0") +
                                  ",out=" + (ramps.outBeats > 0.0 ? "1" : "0"));
                    }
        into.setProperty("clipEdgeRamps", edges.joinIntoString(";"));
        if (doc_ != nullptr)
            for (const auto& row : everyClipRowOf(*doc_))
                for (const auto& clip : *row.clips)
                    if (clip.assetRef.isNotEmpty())
                        mix.add(clip.name + ":fadeIn=" + juce::String(clip.fadeInBeats, 3) + ",fadeOut=" +
                                juce::String(clip.fadeOutBeats, 3) + ",gainDb=" + juce::String(clip.gainDb, 1) +
                                (clip.fadeInCurve != 0.0 ? ",fadeInCurve=" + juce::String(clip.fadeInCurve, 2)
                                                         : juce::String()) +
                                (clip.fadeOutCurve != 0.0 ? ",fadeOutCurve=" + juce::String(clip.fadeOutCurve, 2)
                                                          : juce::String()));
        into.setProperty("clipMix", mix.joinIntoString(";"));
        // `clipPitch`, "Loop:+3 st": every shifted audio clip's pitch as the tag shows it.
        juce::StringArray pitched;
        if (doc_ != nullptr)
            for (const auto& track : doc_->getTracks())
                for (const auto& clip : track.clips)
                    if (clip.assetRef.isNotEmpty() && clip.pitchSemitones != 0.0)
                        pitched.add(clip.name + ":" + synth::clipPitchText(clip.pitchSemitones));
        into.setProperty("clipPitch", pitched.joinIntoString(";"));
        into.setProperty("handleReadout", handles_->readout());
        juce::StringArray selected;
        if (doc_ != nullptr)
            for (const auto& row : everyClipRowOf(*doc_))
                for (const auto& clip : *row.clips)
                    if (selection_.contains(clip.id))
                        selected.add(clip.name);
        into.setProperty("selectedClips", selected.joinIntoString(";"));
        const auto* keyboard = doc_ != nullptr ? doc_->getClip(getKeyboardClip()) : nullptr;
        into.setProperty("clipTip", fixes_->tipText());
        into.setProperty("keyboardClip", keyboard != nullptr ? keyboard->name : juce::String());
    });
    testModeProbe_->setBounds(0, 0, 1, 1);
    addAndMakeVisible(*testModeProbe_);
}

juce::String TimelineClipLaneArea::getWaveformShapeForTest(synth::ClipId id) {
    const auto* clip = doc_ != nullptr ? doc_->getClip(id) : nullptr;
    if (clip == nullptr)
        return "none";
    switch (waveformShapeFor(*clip, getDrawnClipRectForTest(id).getWidth())) {
    case WaveformShape::Summary:
        return "summary";
    case WaveformShape::Columns:
        return "columns";
    case WaveformShape::None:
        break;
    }
    return "none";
}

} // namespace synth::ui
