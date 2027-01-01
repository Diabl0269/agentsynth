// DrawnLevelMatchesPlaybackTests.cpp -- the level the too-loud mark is worked out from is the level the engine plays:
// clip gain, bent fades and a crossfade with the next clip, sampled through a real render. A part of the gain left out
// of the picture (a fade ignored, a crossfade missed) fails here.
#include "../AudioClipPlaybackRig.h"
#include "UI/Timeline/ClipSelectionModel.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipFadeGainHandles.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLoudMark.h"
#include "UI/Timeline/TimelineClipLaneArea/TimelineClipLaneArea.h"
#include "UI/Timeline/TimelineViewState.h"

using namespace audio_clip_rig;

TEST(DrawnLevelMatchesPlayback, GainFadesCurvesAndACrossfadeAreAllInTheLevelTheMarkReads) {
    constexpr float kSteady = 0.1f;
    for (const double curve : {-0.7, 0.0, 0.8}) {
        Fixture f;
        ASSERT_TRUE(f.build(0.0, 4.0, 0));
        ASSERT_TRUE(
            writeWav(f.assetFile(), 6 * kBeatSamples, 2, kSampleRate, [](juce::int64, int) { return kSteady; }));
        ASSERT_TRUE(f.doc.setClipGainDb(f.clipId, 9.0));
        ASSERT_TRUE(f.doc.setClipFades(f.clipId, 1.5, 0.25));
        ASSERT_TRUE(f.doc.setClipFadeCurves(f.clipId, curve, 1.0));
        // A silent neighbour over beats 3 to 4: it raises this clip's fade out and adds nothing to what is heard.
        const auto next = f.doc.addClip(f.trackId, 3.0, 4.0, "Next");
        ASSERT_TRUE(f.doc.setClipAsset(next, "Audio/nothing-here.wav", 0.0));
        f.publishAndPump();
        ASSERT_TRUE(f.driver->getTransport().play());
        const auto out = f.render(4 * kBeatSamples / kBlockSize);

        synth::ui::TimelineViewState view;
        view.pixelsPerBeat = 200.0;
        synth::ui::ClipSelectionModel selection;
        synth::ui::TimelineClipLaneArea lane{view, selection};
        lane.setTimelineDoc(&f.doc);
        lane.setSize(1600, 300);
        const auto& clip = *f.doc.getClip(f.clipId);
        const auto drawn =
            lane.getHandlesForTest().asPlayed(clip, clip, f.doc.getTracks().front(), lane.getClipRect(f.clipId));
        const auto level = synth::ui::ClipLevelAlong::of(drawn);
        for (const double beat : {0.1, 0.5, 1.0, 1.4, 2.0, 2.9, 3.2, 3.5, 3.8})
            EXPECT_NEAR(level.at(beat / 4.0), (double)out.getReadPointer(0)[sampleAt(beat)] / (double)kSteady, 0.03)
                << "curve " << curve << ", beat " << beat;
    }
}
